#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "knit/Math.hpp"

namespace knit {

class FontAtlas;

/// How a font merged into another one is used (see FontAtlas::mergeFontFromFile).
struct MergeOptions {
    char32_t first = 0;          ///< code point range taken from the merged font
    char32_t last = 0x10FFFF;
    float sizeScale = 1.0f;      ///< glyph size relative to the target font
    Vec2 offset{};               ///< logical pixels; nudges glyphs (icons) onto the text baseline
};

/// A rasterised glyph. Offsets are relative to the pen position on the baseline.
struct Glyph {
    float advance = 0.0f;
    Rect quad;   ///< pixel offsets from the pen (x right, y down from the baseline)
    Rect uv;     ///< atlas texel coordinates (normalised when the frame is finished)
    bool visible = false;
};

/// One typeface at one size. Created and owned by a FontAtlas; glyphs are rasterised on demand.
/// Sizes reported here are physical pixels (logical size × atlas scale).
class Font {
public:
    [[nodiscard]] float size() const noexcept { return m_pixelSize; }
    [[nodiscard]] float logicalSize() const noexcept { return m_logicalSize; }
    [[nodiscard]] float ascent() const noexcept { return m_ascent; }
    [[nodiscard]] float descent() const noexcept { return m_descent; }
    [[nodiscard]] float lineHeight() const noexcept { return m_lineHeight; }

    /// The glyph for a code point, rasterising it into the atlas on first use.
    /// Code points the font lacks come from merged fonts (in the order they were merged), then
    /// fall back to U+FFFD, then '?'.
    const Glyph& glyph(char32_t codepoint);
    /// Kerning adjustment in pixels between two code points.
    [[nodiscard]] float kerning(char32_t left, char32_t right) const;
    /// Width of one line of UTF-8 text (no wrapping).
    [[nodiscard]] float measure(std::string_view utf8);
    /// Byte offset in `utf8` whose left edge is closest to `x` (caret placement).
    [[nodiscard]] std::size_t hitTest(std::string_view utf8, float x);

    ~Font();
    Font(const Font&) = delete;
    Font& operator=(const Font&) = delete;

private:
    friend class FontAtlas;
    struct Face;
    Font(FontAtlas& atlas, std::shared_ptr<Face> face, float logicalSize);
    void rebuildMetrics();
    Glyph rasterise(const void* info, int index, float scale, Vec2 offset); ///< info: stbtt_fontinfo

    struct Merged {
        std::shared_ptr<Face> face;
        MergeOptions options;
        float scale = 0.0f; ///< stb_truetype scale for this face at the target size
    };
    std::vector<Merged> m_merged;

    FontAtlas* m_atlas = nullptr;
    std::shared_ptr<Face> m_face;
    float m_logicalSize = 0.0f;
    float m_pixelSize = 0.0f;
    float m_scale = 0.0f; ///< stb_truetype scale for m_pixelSize
    float m_ascent = 0.0f;
    float m_descent = 0.0f;
    float m_lineHeight = 0.0f;
    std::unordered_map<char32_t, Glyph> m_glyphs;
};

/// Owns fonts and the single RGBA8 texture their glyphs live in.
///
/// Pixels are white with coverage in alpha, so text, icons and plain shapes all render as
/// `vertex colour × texture` and batch into one draw call. A solid white block at the top-left
/// serves untextured shapes. The host uploads `pixels()` whenever `version()` changes.
class FontAtlas {
public:
    FontAtlas();
    ~FontAtlas();
    FontAtlas(const FontAtlas&) = delete;
    FontAtlas& operator=(const FontAtlas&) = delete;

    /// Loads a TrueType/OpenType font. Returns nullptr (and sets lastError()) on failure.
    Font* addFontFromFile(const std::filesystem::path& path, float logicalSizePx);
    /// The bytes are copied. Returns nullptr on failure.
    Font* addFontFromMemory(std::span<const std::uint8_t> ttf, float logicalSizePx);
    /// Merges another font into `target`: code points `target` lacks are taken from it (within
    /// the options' range). Use it for icon fonts (whose icons live in the Private Use Area),
    /// symbols, or scripts the main font does not cover. Returns false (see lastError()) on failure.
    ///     Font* ui = atlas.addFontFromFile("Inter-Regular.ttf", 15);
    ///     atlas.mergeFontFromFile(*ui, "icons.ttf", {.first = 0xE000, .last = 0xF8FF, .offset = {0, 1}});
    ///     knit::button(ctx, "\uE001 Save");
    bool mergeFontFromFile(Font& target, const std::filesystem::path& path, const MergeOptions& options = {});
    bool mergeFontFromMemory(Font& target, std::span<const std::uint8_t> ttf, const MergeOptions& options = {});
    [[nodiscard]] const std::string& lastError() const noexcept { return m_lastError; }

    /// DPI scale. Changing it re-rasterises every font at the new pixel size.
    void setScale(float scale);
    [[nodiscard]] float scale() const noexcept { return m_scale; }

    [[nodiscard]] int width() const noexcept { return m_width; }
    [[nodiscard]] int height() const noexcept { return m_height; }
    /// RGBA8, row-major, width × height.
    [[nodiscard]] const std::vector<std::uint32_t>& pixels() const noexcept { return m_pixels; }
    /// Increments whenever pixels or size change.
    [[nodiscard]] std::uint64_t version() const noexcept { return m_version; }
    /// Texel-space centre of the white block (for untextured shapes).
    [[nodiscard]] static constexpr Vec2 whiteTexel() noexcept { return {1.5f, 1.5f}; }

private:
    friend class Font;
    /// Reserves a w×h area (plus padding). Returns false when the atlas is at its size limit.
    bool allocate(int w, int h, int& outX, int& outY);
    void clear();
    void grow();
    std::shared_ptr<Font::Face> loadFace(std::span<const std::uint8_t> ttf);
    static bool readFile(const std::filesystem::path& path, std::vector<std::uint8_t>& out);

    std::vector<std::unique_ptr<Font>> m_fonts;
    std::vector<std::uint32_t> m_pixels;
    int m_width = 0;
    int m_height = 0;
    int m_shelfX = 0, m_shelfY = 0, m_shelfH = 0;
    float m_scale = 1.0f;
    std::uint64_t m_version = 1;
    std::string m_lastError;
};

} // namespace knit
