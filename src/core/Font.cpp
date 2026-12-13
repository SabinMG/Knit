#include "knit/Font.hpp"

#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>

#include "knit/detail/Utf8.hpp"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wold-style-cast"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wcast-qual"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#endif
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace knit {

namespace {
constexpr int kInitialSize = 512;
constexpr int kMaxSize = 4096;
constexpr int kPadding = 1;
constexpr std::uint32_t kWhite = 0xFFFFFFFFu;

/// White RGB with coverage in alpha. Byte order R,G,B,A in memory on little-endian hosts.
constexpr std::uint32_t coverage(std::uint8_t a) { return 0x00FFFFFFu | (static_cast<std::uint32_t>(a) << 24); }
} // namespace

struct Font::Face {
    std::vector<std::uint8_t> data;
    stbtt_fontinfo info{};
};

// ---- Font -------------------------------------------------------------------------------------

Font::Font(FontAtlas& atlas, std::shared_ptr<Face> face, float logicalSize)
    : m_atlas(&atlas), m_face(std::move(face)), m_logicalSize(logicalSize) {
    rebuildMetrics();
}

Font::~Font() = default;

void Font::rebuildMetrics() {
    m_glyphs.clear();
    m_pixelSize = std::max(1.0f, std::round(m_logicalSize * m_atlas->scale()));
    // Size is the em size, as in CSS: "15 px Inter" here matches 15 px in a browser.
    m_scale = stbtt_ScaleForMappingEmToPixels(&m_face->info, m_pixelSize);
    int ascent = 0, descent = 0, lineGap = 0;
    stbtt_GetFontVMetrics(&m_face->info, &ascent, &descent, &lineGap);
    m_ascent = std::round(static_cast<float>(ascent) * m_scale);
    m_descent = std::round(static_cast<float>(-descent) * m_scale);
    m_lineHeight = m_ascent + m_descent + std::round(static_cast<float>(lineGap) * m_scale);
    for (Merged& mg : m_merged)
        mg.scale = stbtt_ScaleForMappingEmToPixels(&mg.face->info, m_pixelSize * mg.options.sizeScale);
}

const Glyph& Font::glyph(char32_t codepoint) {
    if (auto it = m_glyphs.find(codepoint); it != m_glyphs.end()) return it->second;

    const stbtt_fontinfo* info = &m_face->info;
    int index = stbtt_FindGlyphIndex(info, static_cast<int>(codepoint));
    if (index == 0)
        for (const Merged& mg : m_merged) {
            if (codepoint < mg.options.first || codepoint > mg.options.last) continue;
            if (const int i = stbtt_FindGlyphIndex(&mg.face->info, static_cast<int>(codepoint)); i != 0) {
                const Vec2 offset{std::round(mg.options.offset.x * m_atlas->scale()), std::round(mg.options.offset.y * m_atlas->scale())};
                return m_glyphs.emplace(codepoint, rasterise(&mg.face->info, i, mg.scale, offset)).first->second;
            }
        }
    if (index == 0 && codepoint != U'?') {
        // Cache the fallback under this code point so the lookup happens once.
        const char32_t fallback = stbtt_FindGlyphIndex(info, 0xFFFD) != 0 ? char32_t{0xFFFD} : char32_t{U'?'};
        if (fallback != codepoint) {
            const Glyph copy = glyph(fallback);
            return m_glyphs.emplace(codepoint, copy).first->second;
        }
    }

    return m_glyphs.emplace(codepoint, rasterise(info, index, m_scale, {})).first->second;
}

Glyph Font::rasterise(const void* fontInfo, int index, float scale, Vec2 offset) {
    const auto* info = static_cast<const stbtt_fontinfo*>(fontInfo);
    Glyph g;
    int advance = 0, lsb = 0;
    stbtt_GetGlyphHMetrics(info, index, &advance, &lsb);
    g.advance = static_cast<float>(advance) * scale;

    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetGlyphBitmapBox(info, index, scale, scale, &x0, &y0, &x1, &y1);
    const int w = x1 - x0, h = y1 - y0;
    if (w > 0 && h > 0) {
        int ax = 0, ay = 0;
        if (m_atlas->allocate(w, h, ax, ay)) {
            std::vector<unsigned char> bitmap(static_cast<std::size_t>(w * h));
            stbtt_MakeGlyphBitmap(info, bitmap.data(), w, h, w, scale, scale, index);
            auto& pixels = m_atlas->m_pixels;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    pixels[static_cast<std::size_t>((ay + y) * m_atlas->m_width + ax + x)] =
                        coverage(bitmap[static_cast<std::size_t>(y * w + x)]);
            ++m_atlas->m_version;
            g.visible = true;
            g.quad = Rect{{static_cast<float>(x0), static_cast<float>(y0)}, {static_cast<float>(x1), static_cast<float>(y1)}}.translate(offset);
            g.uv = {{static_cast<float>(ax), static_cast<float>(ay)}, {static_cast<float>(ax + w), static_cast<float>(ay + h)}};
        }
    }
    return g;
}

float Font::kerning(char32_t left, char32_t right) const {
    return static_cast<float>(stbtt_GetCodepointKernAdvance(&m_face->info, static_cast<int>(left), static_cast<int>(right))) * m_scale;
}

float Font::measure(std::string_view text) {
    float width = 0.0f;
    char32_t prev = 0;
    for (std::size_t i = 0; i < text.size();) {
        const char32_t cp = utf8::decode(text, i);
        if (prev) width += kerning(prev, cp);
        width += glyph(cp).advance;
        prev = cp;
    }
    return std::ceil(width);
}

std::size_t Font::hitTest(std::string_view text, float x) {
    float pen = 0.0f;
    char32_t prev = 0;
    for (std::size_t i = 0; i < text.size();) {
        const std::size_t start = i;
        const char32_t cp = utf8::decode(text, i);
        float advance = glyph(cp).advance + (prev ? kerning(prev, cp) : 0.0f);
        if (x < pen + advance * 0.5f) return start;
        pen += advance;
        prev = cp;
    }
    return text.size();
}

// ---- FontAtlas ------------------------------------------------------------------------------

FontAtlas::FontAtlas() {
    m_width = kInitialSize;
    m_height = kInitialSize;
    clear();
}

FontAtlas::~FontAtlas() = default;

bool FontAtlas::readFile(const std::filesystem::path& path, std::vector<std::uint8_t>& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    out.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return true;
}

std::shared_ptr<Font::Face> FontAtlas::loadFace(std::span<const std::uint8_t> ttf) {
    if (ttf.empty()) {
        m_lastError = "empty font data";
        return nullptr;
    }
    auto face = std::make_shared<Font::Face>();
    face->data.assign(ttf.begin(), ttf.end());
    const int offset = stbtt_GetFontOffsetForIndex(face->data.data(), 0);
    if (offset < 0 || !stbtt_InitFont(&face->info, face->data.data(), offset)) {
        m_lastError = "not a valid TrueType/OpenType font";
        return nullptr;
    }
    return face;
}

Font* FontAtlas::addFontFromFile(const std::filesystem::path& path, float logicalSizePx) {
    std::vector<std::uint8_t> bytes;
    if (!readFile(path, bytes)) {
        m_lastError = "cannot open font file: " + path.string();
        return nullptr;
    }
    return addFontFromMemory(bytes, logicalSizePx);
}

Font* FontAtlas::addFontFromMemory(std::span<const std::uint8_t> ttf, float logicalSizePx) {
    if (logicalSizePx <= 0.0f) {
        m_lastError = "invalid font size";
        return nullptr;
    }
    auto face = loadFace(ttf);
    if (!face) return nullptr;
    m_fonts.push_back(std::unique_ptr<Font>(new Font(*this, std::move(face), logicalSizePx)));
    m_lastError.clear();
    return m_fonts.back().get();
}

bool FontAtlas::mergeFontFromFile(Font& target, const std::filesystem::path& path, const MergeOptions& options) {
    std::vector<std::uint8_t> bytes;
    if (!readFile(path, bytes)) {
        m_lastError = "cannot open font file: " + path.string();
        return false;
    }
    return mergeFontFromMemory(target, bytes, options);
}

bool FontAtlas::mergeFontFromMemory(Font& target, std::span<const std::uint8_t> ttf, const MergeOptions& options) {
    if (target.m_atlas != this) {
        m_lastError = "the target font belongs to another atlas";
        return false;
    }
    if (options.sizeScale <= 0.0f || options.first > options.last) {
        m_lastError = "invalid merge options";
        return false;
    }
    auto face = loadFace(ttf);
    if (!face) return false;
    target.m_merged.push_back({std::move(face), options, 0.0f});
    target.rebuildMetrics(); // computes the merged scale; drops cached fallback glyphs
    m_lastError.clear();
    return true;
}

void FontAtlas::setScale(float scale) {
    if (scale <= 0.0f || scale == m_scale) return;
    m_scale = scale;
    m_height = kInitialSize;
    clear();
    for (auto& font : m_fonts) font->rebuildMetrics();
}

void FontAtlas::clear() {
    m_pixels.assign(static_cast<std::size_t>(m_width * m_height), 0u);
    // 3×3 white block at the origin; whiteTexel() samples its centre.
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x) m_pixels[static_cast<std::size_t>(y * m_width + x)] = kWhite;
    m_shelfX = 3 + kPadding;
    m_shelfY = 0;
    m_shelfH = 3;
    ++m_version;
}

void FontAtlas::grow() {
    // Growing only in height keeps texel coordinates valid; DrawList stores texel uvs and
    // normalises them in finish(), so glyphs added mid-frame are still correct.
    m_height *= 2;
    m_pixels.resize(static_cast<std::size_t>(m_width * m_height), 0u);
    ++m_version;
}

bool FontAtlas::allocate(int w, int h, int& outX, int& outY) {
    if (w + kPadding > m_width) return false;
    if (m_shelfX + w + kPadding > m_width) { // next shelf
        m_shelfY += m_shelfH + kPadding;
        m_shelfX = 0;
        m_shelfH = 0;
    }
    while (m_shelfY + h + kPadding > m_height) {
        if (m_height >= kMaxSize) {
            // Full: start over. Glyphs re-rasterise on demand; this frame may show stale text.
            m_height = kInitialSize;
            clear();
            for (auto& font : m_fonts) font->m_glyphs.clear();
            return allocate(w, h, outX, outY);
        }
        grow();
    }
    outX = m_shelfX;
    outY = m_shelfY;
    m_shelfX += w + kPadding;
    m_shelfH = std::max(m_shelfH, h);
    return true;
}

} // namespace knit
