#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "knit/Math.hpp"

namespace knit {

class Font;
class FontAtlas;

/// Identifies a texture to the host renderer. 0 is the font atlas; any other value is an
/// application texture the host knows how to bind (e.g. an SDL_Texture* or a GL name cast).
using TextureId = std::uint64_t;
inline constexpr TextureId kAtlasTexture = 0;

/// The one vertex format: draw with `colour × texture(uv)` and straight alpha blending.
/// No shader tricks are needed, so any renderer (SDL_Renderer, GL, Vulkan, D3D) can draw it.
struct Vertex {
    Vec2 pos;   ///< pixels
    Vec2 uv;    ///< normalised texture coordinates
    Color color;
};
static_assert(sizeof(Vertex) == 20);

/// A range of indices drawn with one texture and one scissor rectangle.
struct DrawCmd {
    TextureId texture = kAtlasTexture;
    Rect clip;
    std::uint32_t indexOffset = 0;
    std::uint32_t indexCount = 0;
};

enum class Align : std::uint8_t { Left, Center, Right };

/// Which corners of a rectangle get rounded.
enum Corner : std::uint8_t {
    CornerNone = 0,
    CornerTopLeft = 1, CornerTopRight = 2, CornerBottomRight = 4, CornerBottomLeft = 8,
    CornerTop = CornerTopLeft | CornerTopRight,
    CornerBottom = CornerBottomLeft | CornerBottomRight,
    CornerAll = 15,
};

/// Records shapes, text and images into vertex/index buffers plus draw commands.
/// Pixels, origin top-left, y down. Anti-aliasing comes from 1 px alpha fringes built on the
/// CPU. Buffers keep their capacity across frames, so steady-state frames do not allocate.
class DrawList {
public:
    /// Starts recording. `clip` is the initial scissor (usually the whole display).
    void reset(Rect clip);

    void pushClip(Rect rect, bool intersectWithCurrent = true);
    void popClip();
    [[nodiscard]] Rect clip() const noexcept { return m_clipStack.back(); }
    /// A solid rectangle whose rect and colour are set later with setDeferredRect(): for
    /// backgrounds whose size is known only after the content is drawn (table rows).
    [[nodiscard]] std::uint32_t deferredRect();
    void setDeferredRect(std::uint32_t handle, Rect r, Color c);
    /// Multiplies the alpha of everything drawn from now on (until the next call) by `scale`.
    /// The context uses it to fade disabled widgets.
    void setAlphaScale(float scale);

    // --- Filled shapes ---------------------------------------------------------------------------
    void rectFilled(Rect r, Color c, float rounding = 0.0f, std::uint8_t corners = CornerAll);
    /// Vertical gradient (top → bottom), square corners.
    void rectGradient(Rect r, Color top, Color bottom);
    void circleFilled(Vec2 center, float radius, Color c);
    void triangleFilled(Vec2 a, Vec2 b, Vec2 c, Color color);
    /// Convex polygon, any winding.
    void convexFill(std::span<const Vec2> points, Color c);

    // --- Strokes -------------------------------------------------------------------------------
    /// Outline drawn inside `r`.
    void rect(Rect r, Color c, float rounding = 0.0f, float thickness = 1.0f, std::uint8_t corners = CornerAll);
    void circle(Vec2 center, float radius, Color c, float thickness = 1.0f);
    void line(Vec2 a, Vec2 b, Color c, float thickness = 1.0f);
    void polyline(std::span<const Vec2> points, Color c, float thickness = 1.0f, bool closed = false);

    // --- Text & images ---------------------------------------------------------------------------
    /// One line of UTF-8 text with the top of its line box at `pos.y`. Returns the pen advance.
    float text(Font& font, Vec2 pos, Color c, std::string_view utf8);
    /// One line inside `r`: vertically centred, aligned, cut with "…" when too wide.
    void textInRect(Font& font, Rect r, Color c, std::string_view utf8, Align align = Align::Left);
    /// uvs are normalised for application textures, texels for kAtlasTexture.
    void image(Rect r, TextureId texture, Vec2 uv0 = {0, 0}, Vec2 uv1 = {1, 1}, Color tint = {255, 255, 255, 255});

    // --- Raw access (custom geometry) ------------------------------------------------------------
    /// Appends `vertexCount` vertices and `indexCount` indices for `texture`. Write absolute
    /// indices (`baseVertex + i`). Atlas uvs are texels: use FontAtlas::whiteTexel() for solid
    /// colour. The pointers are valid until the next call that adds geometry.
    struct Reservation {
        Vertex* vertices;
        std::uint32_t* indices;
        std::uint32_t baseVertex;
    };
    Reservation reserve(std::uint32_t vertexCount, std::uint32_t indexCount, TextureId texture = kAtlasTexture);

    // --- Output -----------------------------------------------------------------------------------
    [[nodiscard]] std::span<const Vertex> vertices() const noexcept { return m_vertices; }
    [[nodiscard]] std::span<const std::uint32_t> indices() const noexcept { return m_indices; }
    /// Never contains a command with indexCount == 0 once finish() has run.
    [[nodiscard]] std::span<const DrawCmd> commands() const noexcept { return m_commands; }
    [[nodiscard]] bool emptyGeometry() const noexcept { return m_indices.empty(); }

    /// Converts atlas texel coordinates to normalised ones and drops empty commands.
    /// Called by Context::endFrame(); call it yourself only for a DrawList used standalone.
    void finish(const FontAtlas& atlas);

private:
    void setTexture(TextureId texture);
    void newCommand();
    void pathRect(Rect r, float rounding, std::uint8_t corners);
    void pathArc(Vec2 center, float radius, float a0, float a1, int segments);
    [[nodiscard]] int arcSegments(float radius) const;

    std::vector<Vertex> m_vertices;
    std::vector<std::uint32_t> m_indices;
    std::vector<DrawCmd> m_commands;
    std::vector<Rect> m_clipStack;
    float m_alphaScale = 1.0f;
    std::uint32_t m_alphaFrom = 0; ///< first vertex written under m_alphaScale
    std::vector<Vec2> m_path;    ///< scratch: current outline
    std::vector<Vec2> m_normals; ///< scratch: per-point normals
};

/// Everything a host renderer needs for one frame: draw the lists in order.
struct DrawData {
    std::vector<const DrawList*> lists;
    Vec2 displaySize;
    const FontAtlas* atlas = nullptr;
    [[nodiscard]] std::size_t totalVertices() const;
    [[nodiscard]] std::size_t totalIndices() const;
};

} // namespace knit
