#include "knit/opengl/Renderer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>
#include <unordered_map>

#include "GlFunctions.hpp"
#include "knit/Font.hpp"

namespace knit::opengl {

using namespace gl;

namespace {

// Shaders: the version line is chosen at runtime (desktop 3.3 core or ES 3.0).
// Output = colour × texture(uv) × coverage (see knit::Vertex). Coverage is 1 for plain vertices;
// for shapes it comes from the rounded box's signed distance at the shape position.
constexpr const char* kVertexBody = R"(
uniform vec4 uTransform; // xy: scale, zw: translate (pixels -> clip space, y flipped)
in vec2 aPos;
in vec2 aUv;
in vec4 aColor;
in vec2 aShapePos;
in vec2 aHalfSize;
in vec4 aRadii;
in float aBorder;
out vec2 vUv;
out vec4 vColor;
out vec2 vShapePos;
out vec2 vHalfSize;
out vec4 vRadii;
out float vBorder;
void main() {
    vUv = aUv;
    vColor = aColor;
    vShapePos = aShapePos;
    vHalfSize = aHalfSize;
    vRadii = aRadii;
    vBorder = aBorder;
    gl_Position = vec4(aPos * uTransform.xy + uTransform.zw, 0.0, 1.0);
}
)";

constexpr const char* kFragmentBody = R"(
uniform sampler2D uTexture;
in vec2 vUv;
in vec4 vColor;
in vec2 vShapePos;
in vec2 vHalfSize;
in vec4 vRadii;
in float vBorder;
out vec4 outColor;
// Signed distance from p to a box of half-size b with corner radius r (negative inside).
float roundBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}
float coverage() {
    if (vHalfSize.x <= 0.0) return 1.0;
    vec2 p = vShapePos;
    // This quadrant's corner (y down): radii are top-left, top-right, bottom-right, bottom-left.
    float r = p.x < 0.0 ? (p.y < 0.0 ? vRadii.x : vRadii.w) : (p.y < 0.0 ? vRadii.y : vRadii.z);
    float c = clamp(0.5 - roundBox(p, vHalfSize, r), 0.0, 1.0);
    if (vBorder > 0.0) {
        vec2 inner = vHalfSize - vBorder;
        if (inner.x > 0.0 && inner.y > 0.0)
            c *= clamp(0.5 + roundBox(p, inner, max(r - vBorder, 0.0)), 0.0, 1.0);
    }
    return c;
}
void main() {
    vec4 c = vColor * texture(uTexture, vUv);
    outColor = vec4(c.rgb, c.a * coverage());
}
)";

// highp: uvs index atlases up to 4096 texels, which mediump cannot address exactly.
constexpr const char* kDesktopHeader = "#version 330 core\n";
constexpr const char* kEsHeader = "#version 300 es\nprecision highp float;\n";

constexpr GLuint kPos = 0, kUv = 1, kColor = 2, kShapePos = 3, kHalfSize = 4, kRadii = 5, kBorder = 6; // attribute locations

struct Texture {
    GLuint name = 0;
    bool owned = false;
};

/// The GL state render() touches, captured before and restored after.
struct SavedState {
    GLint program = 0, vao = 0, arrayBuffer = 0, texture = 0, activeTexture = 0, sampler = 0, unpackBuffer = 0;
    GLint viewport[4]{}, scissorBox[4]{};
    GLint blendSrcRgb = 0, blendDstRgb = 0, blendSrcAlpha = 0, blendDstAlpha = 0, blendEqRgb = 0, blendEqAlpha = 0;
    GLint unpackAlignment = 4, unpackRowLength = 0, unpackSkipRows = 0, unpackSkipPixels = 0;
    GLboolean blend = 0, cull = 0, depth = 0, stencil = 0, scissor = 0, srgb = 0;
};

} // namespace

struct Renderer::Impl {
    Functions gl;
    bool gles = false;
    GLuint program = 0;
    GLint uTransform = -1;
    GLuint vao = 0, vbo = 0, ibo = 0;
    GLuint atlas = 0;
    int atlasW = 0, atlasH = 0;
    std::uint64_t atlasVersion = 0;
    std::unordered_map<TextureId, Texture> textures;
    TextureId nextId = 1; // 0 is the font atlas
    std::uint32_t drawCalls = 0;

    void load(Loader loader) {
        std::string missing;
#define KNIT_GL_LOAD(name, ret, params)                                                    \
    gl.name = reinterpret_cast<ret(KNIT_GLAPI*) params>(loader("gl" #name));               \
    if (!gl.name) missing += " gl" #name;
        KNIT_GL_FUNCTIONS(KNIT_GL_LOAD)
#undef KNIT_GL_LOAD
        if (!missing.empty()) throw std::runtime_error("knit::opengl: missing GL functions:" + missing);
    }

    GLuint compile(GLenum type, const char* body) {
        const char* sources[2] = {gles ? kEsHeader : kDesktopHeader, body};
        const GLuint shader = gl.CreateShader(type);
        gl.ShaderSource(shader, 2, sources, nullptr);
        gl.CompileShader(shader);
        GLint ok = 0;
        gl.GetShaderiv(shader, COMPILE_STATUS, &ok);
        if (!ok) {
            GLint length = 0;
            gl.GetShaderiv(shader, INFO_LOG_LENGTH, &length);
            std::string log(static_cast<std::size_t>(std::max(length, 1)), '\0');
            gl.GetShaderInfoLog(shader, length, nullptr, log.data());
            gl.DeleteShader(shader);
            throw std::runtime_error("knit::opengl: shader compile failed: " + log);
        }
        return shader;
    }

    void createProgram() {
        const GLuint vs = compile(VERTEX_SHADER, kVertexBody);
        GLuint fs = 0;
        try {
            fs = compile(FRAGMENT_SHADER, kFragmentBody);
        } catch (...) {
            gl.DeleteShader(vs);
            throw;
        }
        program = gl.CreateProgram();
        gl.AttachShader(program, vs);
        gl.AttachShader(program, fs);
        gl.BindAttribLocation(program, kPos, "aPos");
        gl.BindAttribLocation(program, kUv, "aUv");
        gl.BindAttribLocation(program, kColor, "aColor");
        gl.BindAttribLocation(program, kShapePos, "aShapePos");
        gl.BindAttribLocation(program, kHalfSize, "aHalfSize");
        gl.BindAttribLocation(program, kRadii, "aRadii");
        gl.BindAttribLocation(program, kBorder, "aBorder");
        gl.LinkProgram(program);
        gl.DetachShader(program, vs);
        gl.DetachShader(program, fs);
        gl.DeleteShader(vs);
        gl.DeleteShader(fs);
        GLint ok = 0;
        gl.GetProgramiv(program, LINK_STATUS, &ok);
        if (!ok) {
            GLint length = 0;
            gl.GetProgramiv(program, INFO_LOG_LENGTH, &length);
            std::string log(static_cast<std::size_t>(std::max(length, 1)), '\0');
            gl.GetProgramInfoLog(program, length, nullptr, log.data());
            gl.DeleteProgram(program);
            program = 0;
            throw std::runtime_error("knit::opengl: program link failed: " + log);
        }
        uTransform = gl.GetUniformLocation(program, "uTransform");
        GLint previous = 0;
        gl.GetIntegerv(CURRENT_PROGRAM, &previous);
        gl.UseProgram(program);
        gl.Uniform1i(gl.GetUniformLocation(program, "uTexture"), 0);
        gl.UseProgram(static_cast<GLuint>(previous));
    }

    void createBuffers() {
        GLint previousVao = 0, previousBuffer = 0;
        gl.GetIntegerv(VERTEX_ARRAY_BINDING, &previousVao);
        gl.GetIntegerv(ARRAY_BUFFER_BINDING, &previousBuffer);
        gl.GenVertexArrays(1, &vao);
        gl.GenBuffers(1, &vbo);
        gl.GenBuffers(1, &ibo);
        gl.BindVertexArray(vao);
        gl.BindBuffer(ARRAY_BUFFER, vbo);
        gl.BindBuffer(ELEMENT_ARRAY_BUFFER, ibo); // recorded in the VAO
        const auto stride = static_cast<GLsizei>(sizeof(Vertex));
        gl.EnableVertexAttribArray(kPos);
        gl.EnableVertexAttribArray(kUv);
        gl.EnableVertexAttribArray(kColor);
        gl.EnableVertexAttribArray(kShapePos);
        gl.EnableVertexAttribArray(kHalfSize);
        gl.EnableVertexAttribArray(kRadii);
        gl.EnableVertexAttribArray(kBorder);
        gl.VertexAttribPointer(kPos, 2, FLOAT, FALSE_, stride, reinterpret_cast<const void*>(offsetof(Vertex, pos)));
        gl.VertexAttribPointer(kUv, 2, FLOAT, FALSE_, stride, reinterpret_cast<const void*>(offsetof(Vertex, uv)));
        gl.VertexAttribPointer(kColor, 4, UNSIGNED_BYTE, TRUE_, stride, reinterpret_cast<const void*>(offsetof(Vertex, color)));
        gl.VertexAttribPointer(kShapePos, 2, FLOAT, FALSE_, stride, reinterpret_cast<const void*>(offsetof(Vertex, shapePos)));
        gl.VertexAttribPointer(kHalfSize, 2, FLOAT, FALSE_, stride, reinterpret_cast<const void*>(offsetof(Vertex, shapeHalfSize)));
        gl.VertexAttribPointer(kRadii, 4, FLOAT, FALSE_, stride, reinterpret_cast<const void*>(offsetof(Vertex, cornerRadii)));
        gl.VertexAttribPointer(kBorder, 1, FLOAT, FALSE_, stride, reinterpret_cast<const void*>(offsetof(Vertex, border)));
        gl.BindVertexArray(static_cast<GLuint>(previousVao));
        gl.BindBuffer(ARRAY_BUFFER, static_cast<GLuint>(previousBuffer));
    }

    /// Makes a linear, clamped texture and binds it to unit 0's GL_TEXTURE_2D.
    GLuint newTexture() {
        GLuint name = 0;
        gl.GenTextures(1, &name);
        gl.BindTexture(TEXTURE_2D, name);
        gl.TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, static_cast<GLint>(LINEAR));
        gl.TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, static_cast<GLint>(LINEAR));
        gl.TexParameteri(TEXTURE_2D, TEXTURE_WRAP_S, static_cast<GLint>(CLAMP_TO_EDGE));
        gl.TexParameteri(TEXTURE_2D, TEXTURE_WRAP_T, static_cast<GLint>(CLAMP_TO_EDGE));
        return name;
    }

    /// Tightly packed RGBA8 rows from client memory.
    void setUnpackState() {
        gl.BindBuffer(PIXEL_UNPACK_BUFFER, 0);
        gl.PixelStorei(UNPACK_ALIGNMENT, 4);
        gl.PixelStorei(UNPACK_ROW_LENGTH, 0);
        gl.PixelStorei(UNPACK_SKIP_ROWS, 0);
        gl.PixelStorei(UNPACK_SKIP_PIXELS, 0);
    }

    void uploadAtlas(const FontAtlas& a) {
        if (a.version() == atlasVersion && atlas) return;
        const int w = a.width(), h = a.height();
        setUnpackState();
        if (!atlas || w != atlasW || h != atlasH) {
            if (atlas) gl.DeleteTextures(1, &atlas);
            atlas = newTexture();
            gl.TexImage2D(TEXTURE_2D, 0, static_cast<GLint>(RGBA8), w, h, 0, RGBA, UNSIGNED_BYTE, a.pixels().data());
            atlasW = w;
            atlasH = h;
        } else {
            gl.BindTexture(TEXTURE_2D, atlas);
            gl.TexSubImage2D(TEXTURE_2D, 0, 0, 0, w, h, RGBA, UNSIGNED_BYTE, a.pixels().data());
        }
        atlasVersion = a.version();
    }

    SavedState save() const {
        SavedState s;
        gl.GetIntegerv(CURRENT_PROGRAM, &s.program);
        gl.GetIntegerv(VERTEX_ARRAY_BINDING, &s.vao);
        gl.GetIntegerv(ARRAY_BUFFER_BINDING, &s.arrayBuffer);
        gl.GetIntegerv(ACTIVE_TEXTURE, &s.activeTexture);
        gl.ActiveTexture(TEXTURE0);
        gl.GetIntegerv(TEXTURE_BINDING_2D, &s.texture);
        gl.GetIntegerv(SAMPLER_BINDING, &s.sampler);
        gl.GetIntegerv(PIXEL_UNPACK_BUFFER_BINDING, &s.unpackBuffer);
        gl.GetIntegerv(VIEWPORT, s.viewport);
        gl.GetIntegerv(SCISSOR_BOX, s.scissorBox);
        gl.GetIntegerv(BLEND_SRC_RGB, &s.blendSrcRgb);
        gl.GetIntegerv(BLEND_DST_RGB, &s.blendDstRgb);
        gl.GetIntegerv(BLEND_SRC_ALPHA, &s.blendSrcAlpha);
        gl.GetIntegerv(BLEND_DST_ALPHA, &s.blendDstAlpha);
        gl.GetIntegerv(BLEND_EQUATION_RGB, &s.blendEqRgb);
        gl.GetIntegerv(BLEND_EQUATION_ALPHA, &s.blendEqAlpha);
        gl.GetIntegerv(UNPACK_ALIGNMENT, &s.unpackAlignment);
        gl.GetIntegerv(UNPACK_ROW_LENGTH, &s.unpackRowLength);
        gl.GetIntegerv(UNPACK_SKIP_ROWS, &s.unpackSkipRows);
        gl.GetIntegerv(UNPACK_SKIP_PIXELS, &s.unpackSkipPixels);
        s.blend = gl.IsEnabled(BLEND);
        s.cull = gl.IsEnabled(CULL_FACE);
        s.depth = gl.IsEnabled(DEPTH_TEST);
        s.stencil = gl.IsEnabled(STENCIL_TEST);
        s.scissor = gl.IsEnabled(SCISSOR_TEST);
        if (!gles) s.srgb = gl.IsEnabled(FRAMEBUFFER_SRGB);
        return s;
    }

    void enable(GLenum cap, GLboolean on) const {
        if (on) gl.Enable(cap);
        else gl.Disable(cap);
    }

    void restore(const SavedState& s) const {
        gl.UseProgram(static_cast<GLuint>(s.program));
        gl.BindVertexArray(static_cast<GLuint>(s.vao));
        gl.BindBuffer(ARRAY_BUFFER, static_cast<GLuint>(s.arrayBuffer));
        gl.BindBuffer(PIXEL_UNPACK_BUFFER, static_cast<GLuint>(s.unpackBuffer));
        gl.BindTexture(TEXTURE_2D, static_cast<GLuint>(s.texture)); // unit 0 is still active
        gl.BindSampler(0, static_cast<GLuint>(s.sampler));
        gl.ActiveTexture(static_cast<GLenum>(s.activeTexture));
        gl.Viewport(s.viewport[0], s.viewport[1], s.viewport[2], s.viewport[3]);
        gl.Scissor(s.scissorBox[0], s.scissorBox[1], s.scissorBox[2], s.scissorBox[3]);
        gl.BlendEquationSeparate(static_cast<GLenum>(s.blendEqRgb), static_cast<GLenum>(s.blendEqAlpha));
        gl.BlendFuncSeparate(static_cast<GLenum>(s.blendSrcRgb), static_cast<GLenum>(s.blendDstRgb), static_cast<GLenum>(s.blendSrcAlpha),
                             static_cast<GLenum>(s.blendDstAlpha));
        gl.PixelStorei(UNPACK_ALIGNMENT, s.unpackAlignment);
        gl.PixelStorei(UNPACK_ROW_LENGTH, s.unpackRowLength);
        gl.PixelStorei(UNPACK_SKIP_ROWS, s.unpackSkipRows);
        gl.PixelStorei(UNPACK_SKIP_PIXELS, s.unpackSkipPixels);
        enable(BLEND, s.blend);
        enable(CULL_FACE, s.cull);
        enable(DEPTH_TEST, s.depth);
        enable(STENCIL_TEST, s.stencil);
        enable(SCISSOR_TEST, s.scissor);
        if (!gles) enable(FRAMEBUFFER_SRGB, s.srgb);
    }
};

// ---- Renderer ---------------------------------------------------------------------------------------

Renderer::Renderer(const InitInfo& info) : m(std::make_unique<Impl>()) {
    if (!info.loader) throw std::invalid_argument("knit::opengl::Renderer: InitInfo::loader is required");
    m->load(info.loader);
    const auto* version = reinterpret_cast<const char*>(m->gl.GetString(VERSION));
    if (!version) throw std::runtime_error("knit::opengl: no current GL context");
    m->gles = std::strstr(version, "OpenGL ES") != nullptr;
    m->createProgram();
    m->createBuffers();
}

Renderer::~Renderer() {
    Impl& s = *m;
    for (auto& [id, t] : s.textures)
        if (t.owned) s.gl.DeleteTextures(1, &t.name);
    if (s.atlas) s.gl.DeleteTextures(1, &s.atlas);
    if (s.vbo) s.gl.DeleteBuffers(1, &s.vbo);
    if (s.ibo) s.gl.DeleteBuffers(1, &s.ibo);
    if (s.vao) s.gl.DeleteVertexArrays(1, &s.vao);
    if (s.program) s.gl.DeleteProgram(s.program);
}

void Renderer::render(const DrawData& data) {
    Impl& s = *m;
    s.drawCalls = 0;
    const float w = data.displaySize.x, h = data.displaySize.y;
    if (w <= 0.0f || h <= 0.0f) return;
    const Functions& gl = s.gl;
    const SavedState saved = s.save(); // also selects texture unit 0

    gl.BindSampler(0, 0); // an app sampler object would override our filtering
    if (data.atlas) s.uploadAtlas(*data.atlas);

    const auto fbW = static_cast<GLsizei>(std::lround(w)), fbH = static_cast<GLsizei>(std::lround(h));
    gl.Viewport(0, 0, fbW, fbH);
    gl.Enable(BLEND);
    gl.BlendEquationSeparate(FUNC_ADD, FUNC_ADD);
    gl.BlendFuncSeparate(SRC_ALPHA, ONE_MINUS_SRC_ALPHA, ONE, ONE_MINUS_SRC_ALPHA); // straight alpha
    gl.Disable(CULL_FACE);
    gl.Disable(DEPTH_TEST);
    gl.Disable(STENCIL_TEST);
    gl.Enable(SCISSOR_TEST);
    if (!s.gles) gl.Disable(FRAMEBUFFER_SRGB);

    gl.UseProgram(s.program);
    gl.Uniform4f(s.uTransform, 2.0f / w, -2.0f / h, -1.0f, 1.0f);
    gl.BindVertexArray(s.vao);
    gl.BindBuffer(ARRAY_BUFFER, s.vbo);

    const Rect screen{{0, 0}, {w, h}};
    GLuint bound = 0;
    for (const DrawList* list : data.lists) {
        if (list->indices().empty()) continue;
        // One upload per list (orphaning the buffer): indices stay list-relative, so no
        // glDrawElementsBaseVertex is needed and GLES 3.0 works too.
        gl.BufferData(ARRAY_BUFFER, static_cast<GLsizeiptr>(list->vertices().size_bytes()), list->vertices().data(), STREAM_DRAW);
        gl.BufferData(ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(list->indices().size_bytes()), list->indices().data(), STREAM_DRAW);
        for (const DrawCmd& dc : list->commands()) {
            const Rect clip = dc.clip.intersect(screen);
            if (clip.empty() || dc.indexCount == 0) continue;
            GLuint tex = 0;
            if (dc.texture == kAtlasTexture) tex = s.atlas;
            else if (auto it = s.textures.find(dc.texture); it != s.textures.end()) tex = it->second.name;
            if (!tex) continue; // unknown texture: skip
            if (tex != bound) {
                gl.BindTexture(TEXTURE_2D, tex);
                bound = tex;
            }
            // GL's scissor origin is bottom-left.
            const auto x0 = static_cast<GLint>(std::floor(clip.min.x)), y0 = static_cast<GLint>(std::floor(clip.min.y));
            const auto x1 = static_cast<GLint>(std::ceil(clip.max.x)), y1 = static_cast<GLint>(std::ceil(clip.max.y));
            gl.Scissor(x0, fbH - y1, x1 - x0, y1 - y0);
            gl.DrawElements(TRIANGLES, static_cast<GLsizei>(dc.indexCount), UNSIGNED_INT,
                            reinterpret_cast<const void*>(static_cast<std::uintptr_t>(dc.indexOffset) * sizeof(std::uint32_t)));
            ++s.drawCalls;
        }
    }
    s.restore(saved);
}

TextureId Renderer::createTexture(const void* rgba, int width, int height) {
    Impl& s = *m;
    if (!rgba || width <= 0 || height <= 0) throw std::invalid_argument("knit::opengl::createTexture: empty image");
    const SavedState saved = s.save();
    s.setUnpackState();
    const GLuint name = s.newTexture();
    s.gl.TexImage2D(TEXTURE_2D, 0, static_cast<GLint>(RGBA8), width, height, 0, RGBA, UNSIGNED_BYTE, rgba);
    s.restore(saved);
    const TextureId id = s.nextId++;
    s.textures.emplace(id, Texture{name, true});
    return id;
}

TextureId Renderer::registerTexture(unsigned int glTexture) {
    const TextureId id = m->nextId++;
    m->textures.emplace(id, Texture{glTexture, false});
    return id;
}

void Renderer::destroyTexture(TextureId id) {
    auto it = m->textures.find(id);
    if (it == m->textures.end()) return;
    if (it->second.owned) m->gl.DeleteTextures(1, &it->second.name);
    m->textures.erase(it);
}

bool Renderer::isGles() const noexcept { return m->gles; }
std::uint32_t Renderer::lastDrawCalls() const noexcept { return m->drawCalls; }

} // namespace knit::opengl
