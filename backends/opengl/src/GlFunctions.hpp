#pragma once
// The small slice of OpenGL 3.3 core / OpenGL ES 3.0 the backend uses, declared here so the
// backend needs no GL headers or loader library. Values are from the Khronos registry.

#include <cstddef>

#if defined(_WIN32) && !defined(_WIN64)
#define KNIT_GLAPI __stdcall
#else
#define KNIT_GLAPI
#endif

namespace knit::opengl::gl {

using GLenum = unsigned int;
using GLuint = unsigned int;
using GLint = int;
using GLsizei = int;
using GLboolean = unsigned char;
using GLchar = char;
using GLfloat = float;
using GLubyte = unsigned char;
using GLsizeiptr = std::ptrdiff_t;

// clang-format off
constexpr GLenum FALSE_ = 0, TRUE_ = 1, ZERO = 0, ONE = 1;
constexpr GLenum TRIANGLES = 0x0004;
constexpr GLenum UNSIGNED_BYTE = 0x1401, UNSIGNED_INT = 0x1405, FLOAT = 0x1406;
constexpr GLenum VERSION = 0x1F02;
constexpr GLenum BLEND = 0x0BE2, CULL_FACE = 0x0B44, DEPTH_TEST = 0x0B71, STENCIL_TEST = 0x0B90;
constexpr GLenum SCISSOR_TEST = 0x0C11, FRAMEBUFFER_SRGB = 0x8DB9;
constexpr GLenum FUNC_ADD = 0x8006, SRC_ALPHA = 0x0302, ONE_MINUS_SRC_ALPHA = 0x0303;
constexpr GLenum VERTEX_SHADER = 0x8B31, FRAGMENT_SHADER = 0x8B30;
constexpr GLenum COMPILE_STATUS = 0x8B81, LINK_STATUS = 0x8B82, INFO_LOG_LENGTH = 0x8B84;
constexpr GLenum ARRAY_BUFFER = 0x8892, ELEMENT_ARRAY_BUFFER = 0x8893, STREAM_DRAW = 0x88E0;
constexpr GLenum PIXEL_UNPACK_BUFFER = 0x88EC;
constexpr GLenum TEXTURE_2D = 0x0DE1, TEXTURE0 = 0x84C0;
constexpr GLenum TEXTURE_MIN_FILTER = 0x2801, TEXTURE_MAG_FILTER = 0x2800;
constexpr GLenum TEXTURE_WRAP_S = 0x2802, TEXTURE_WRAP_T = 0x2803;
constexpr GLenum LINEAR = 0x2601, CLAMP_TO_EDGE = 0x812F;
constexpr GLenum RGBA = 0x1908, RGBA8 = 0x8058;
constexpr GLenum UNPACK_ROW_LENGTH = 0x0CF2, UNPACK_SKIP_ROWS = 0x0CF3, UNPACK_SKIP_PIXELS = 0x0CF4, UNPACK_ALIGNMENT = 0x0CF5;
// State queries (for save/restore)
constexpr GLenum CURRENT_PROGRAM = 0x8B8D, VERTEX_ARRAY_BINDING = 0x85B5, ARRAY_BUFFER_BINDING = 0x8894;
constexpr GLenum TEXTURE_BINDING_2D = 0x8069, ACTIVE_TEXTURE = 0x84E0, SAMPLER_BINDING = 0x8919;
constexpr GLenum PIXEL_UNPACK_BUFFER_BINDING = 0x88EF;
constexpr GLenum VIEWPORT = 0x0BA2, SCISSOR_BOX = 0x0C10;
constexpr GLenum BLEND_SRC_RGB = 0x80C9, BLEND_DST_RGB = 0x80C8, BLEND_SRC_ALPHA = 0x80CB, BLEND_DST_ALPHA = 0x80CA;
constexpr GLenum BLEND_EQUATION_RGB = 0x8009, BLEND_EQUATION_ALPHA = 0x883D;
// clang-format on

/// X-macro: every function the backend loads. (name, return type, parameters)
#define KNIT_GL_FUNCTIONS(X)                                                                                         \
    X(GetString, const GLubyte*, (GLenum name))                                                                      \
    X(GetIntegerv, void, (GLenum pname, GLint * data))                                                               \
    X(Enable, void, (GLenum cap))                                                                                    \
    X(Disable, void, (GLenum cap))                                                                                   \
    X(IsEnabled, GLboolean, (GLenum cap))                                                                            \
    X(BlendEquationSeparate, void, (GLenum modeRGB, GLenum modeAlpha))                                               \
    X(BlendFuncSeparate, void, (GLenum srcRGB, GLenum dstRGB, GLenum srcAlpha, GLenum dstAlpha))                     \
    X(Viewport, void, (GLint x, GLint y, GLsizei w, GLsizei h))                                                      \
    X(Scissor, void, (GLint x, GLint y, GLsizei w, GLsizei h))                                                       \
    X(CreateShader, GLuint, (GLenum type))                                                                           \
    X(ShaderSource, void, (GLuint shader, GLsizei count, const GLchar* const* strings, const GLint* lengths))        \
    X(CompileShader, void, (GLuint shader))                                                                          \
    X(GetShaderiv, void, (GLuint shader, GLenum pname, GLint * params))                                              \
    X(GetShaderInfoLog, void, (GLuint shader, GLsizei size, GLsizei * length, GLchar * log))                         \
    X(DeleteShader, void, (GLuint shader))                                                                           \
    X(CreateProgram, GLuint, ())                                                                                     \
    X(AttachShader, void, (GLuint program, GLuint shader))                                                           \
    X(DetachShader, void, (GLuint program, GLuint shader))                                                           \
    X(BindAttribLocation, void, (GLuint program, GLuint index, const GLchar* name))                                  \
    X(LinkProgram, void, (GLuint program))                                                                           \
    X(GetProgramiv, void, (GLuint program, GLenum pname, GLint * params))                                            \
    X(GetProgramInfoLog, void, (GLuint program, GLsizei size, GLsizei * length, GLchar * log))                       \
    X(DeleteProgram, void, (GLuint program))                                                                         \
    X(UseProgram, void, (GLuint program))                                                                            \
    X(GetUniformLocation, GLint, (GLuint program, const GLchar* name))                                               \
    X(Uniform1i, void, (GLint location, GLint v0))                                                                   \
    X(Uniform4f, void, (GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3))                             \
    X(GenVertexArrays, void, (GLsizei n, GLuint * arrays))                                                           \
    X(DeleteVertexArrays, void, (GLsizei n, const GLuint* arrays))                                                   \
    X(BindVertexArray, void, (GLuint array))                                                                         \
    X(GenBuffers, void, (GLsizei n, GLuint * buffers))                                                               \
    X(DeleteBuffers, void, (GLsizei n, const GLuint* buffers))                                                       \
    X(BindBuffer, void, (GLenum target, GLuint buffer))                                                              \
    X(BufferData, void, (GLenum target, GLsizeiptr size, const void* data, GLenum usage))                            \
    X(EnableVertexAttribArray, void, (GLuint index))                                                                 \
    X(VertexAttribPointer, void, (GLuint index, GLint size, GLenum type, GLboolean norm, GLsizei stride, const void* p)) \
    X(GenTextures, void, (GLsizei n, GLuint * textures))                                                             \
    X(DeleteTextures, void, (GLsizei n, const GLuint* textures))                                                     \
    X(BindTexture, void, (GLenum target, GLuint texture))                                                            \
    X(ActiveTexture, void, (GLenum texture))                                                                         \
    X(BindSampler, void, (GLuint unit, GLuint sampler))                                                              \
    X(TexParameteri, void, (GLenum target, GLenum pname, GLint param))                                               \
    X(TexImage2D, void, (GLenum target, GLint level, GLint ifmt, GLsizei w, GLsizei h, GLint border, GLenum fmt, GLenum type, const void* p)) \
    X(TexSubImage2D, void, (GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum fmt, GLenum type, const void* p)) \
    X(PixelStorei, void, (GLenum pname, GLint param))                                                                \
    X(DrawElements, void, (GLenum mode, GLsizei count, GLenum type, const void* indices))

/// The loaded function table. Members are named like the GL functions without the gl prefix.
struct Functions {
#define KNIT_GL_MEMBER(name, ret, params) ret(KNIT_GLAPI* name) params = nullptr;
    KNIT_GL_FUNCTIONS(KNIT_GL_MEMBER)
#undef KNIT_GL_MEMBER
};

} // namespace knit::opengl::gl
