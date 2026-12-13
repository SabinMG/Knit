#pragma once

#include <cstdint>
#include <memory>

#include "knit/DrawList.hpp"

namespace knit::opengl {

/// A GL function pointer as returned by SDL_GL_GetProcAddress / glfwGetProcAddress.
using ProcAddress = void (*)();
/// Looks up a GL function by name. SDL_GL_GetProcAddress and glfwGetProcAddress fit directly.
using Loader = ProcAddress (*)(const char* name);

struct InitInfo {
    /// Required. The backend loads the few GL functions it needs through this; it never links
    /// libGL or a loader library, so any windowing layer works.
    Loader loader = nullptr;
};

/// Draws knit::DrawData with OpenGL 3.3 core or OpenGL ES 3.0 (detected from GL_VERSION).
///
/// Usage, with the application's GL context current on this thread:
///
///     knit::opengl::Renderer renderer({.loader = SDL_GL_GetProcAddress});
///     ...each frame, after clearing / drawing the scene into the bound framebuffer:
///     renderer.render(ctx.endFrame());
///     SDL_GL_SwapWindow(window);
///
/// render() draws into the currently bound draw framebuffer, sized DrawData::displaySize, and
/// restores the GL state it changes (program, VAO, buffers, textures, blend, scissor, viewport...).
/// The UI is blended in sRGB space: GL_FRAMEBUFFER_SRGB is disabled while it draws.
///
/// Construct, use and destroy the renderer with the same context current.
class Renderer {
public:
    explicit Renderer(const InitInfo& info);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    /// Uploads the font atlas when FontAtlas::version() changed, then draws every list.
    void render(const DrawData& data);

    /// Uploads an RGBA8 image (bytes R,G,B,A) into a texture owned by the renderer.
    TextureId createTexture(const void* rgba, int width, int height);
    /// Makes an application GL texture (GL_TEXTURE_2D) drawable, e.g. a scene render target.
    /// The renderer does not take ownership.
    TextureId registerTexture(unsigned int glTexture);
    /// Forgets a texture; deletes it if createTexture() made it.
    void destroyTexture(TextureId id);

    /// True when running on OpenGL ES.
    [[nodiscard]] bool isGles() const noexcept;
    /// Draw calls issued by the last render().
    [[nodiscard]] std::uint32_t lastDrawCalls() const noexcept;

    struct Impl;

private:
    std::unique_ptr<Impl> m;
};

} // namespace knit::opengl
