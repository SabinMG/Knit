#include "knit/DrawList.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "knit/detail/Utf8.hpp"
#include "knit/Font.hpp"

namespace knit {

namespace {
constexpr float kAA = 1.0f; ///< anti-aliasing fringe width in pixels

Vec2 normalize(Vec2 v) {
    const float len2 = v.x * v.x + v.y * v.y;
    if (len2 <= 0.0f) return {0, 0};
    const float inv = 1.0f / std::sqrt(len2);
    return {v.x * inv, v.y * inv};
}

/// Averaged miter normal from two unit edge normals, length-corrected and clamped.
Vec2 miter(Vec2 n0, Vec2 n1) {
    Vec2 n = (n0 + n1) * 0.5f;
    const float len2 = n.x * n.x + n.y * n.y;
    if (len2 < 1e-6f) return n0;
    const float scale = std::min(1.0f / len2, 4.0f); // miter limit (2× width)
    return n * scale;
}

const Vec2 kWhite = FontAtlas::whiteTexel();
} // namespace

// ---- Commands & clipping -----------------------------------------------------------------------

void DrawList::reset(Rect clip) {
    m_vertices.clear();
    m_indices.clear();
    m_commands.clear();
    m_clipStack.clear();
    m_clipStack.push_back(clip);
    m_alphaScale = 1.0f;
    m_alphaFrom = 0;
    m_commands.push_back({kAtlasTexture, clip, 0, 0});
}

std::uint32_t DrawList::deferredRect() {
    auto [v, idx, base] = reserve(4, 6);
    for (int i = 0; i < 4; ++i) v[i] = {{0, 0}, kWhite, Color{0, 0, 0, 0}};
    const std::uint32_t q[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; ++i) idx[i] = base + q[i];
    return base;
}

void DrawList::setDeferredRect(std::uint32_t handle, Rect r, Color c) {
    if (handle + 4 > m_vertices.size()) return;
    Vertex* v = m_vertices.data() + handle;
    const Vec2 pos[4] = {r.min, {r.max.x, r.min.y}, r.max, {r.min.x, r.max.y}};
    for (int i = 0; i < 4; ++i) {
        v[i].pos = pos[i];
        v[i].color = c;
    }
}

void DrawList::setAlphaScale(float scale) {
    // Apply the outgoing scale to what was drawn under it, then start a new range.
    if (m_alphaScale != 1.0f)
        for (std::size_t i = m_alphaFrom; i < m_vertices.size(); ++i)
            m_vertices[i].color.a = static_cast<std::uint8_t>(std::lround(static_cast<float>(m_vertices[i].color.a) * m_alphaScale));
    m_alphaScale = std::clamp(scale, 0.0f, 1.0f);
    m_alphaFrom = static_cast<std::uint32_t>(m_vertices.size());
}

void DrawList::newCommand() {
    const TextureId texture = m_commands.empty() ? kAtlasTexture : m_commands.back().texture;
    m_commands.push_back({texture, m_clipStack.back(), static_cast<std::uint32_t>(m_indices.size()), 0});
}

void DrawList::setTexture(TextureId texture) {
    DrawCmd& cmd = m_commands.back();
    if (cmd.texture == texture) return;
    if (cmd.indexCount == 0) {
        cmd.texture = texture;
        return;
    }
    newCommand();
    m_commands.back().texture = texture;
}

void DrawList::pushClip(Rect rect, bool intersectWithCurrent) {
    const Rect r = intersectWithCurrent ? rect.intersect(m_clipStack.back()) : rect;
    m_clipStack.push_back(r);
    DrawCmd& cmd = m_commands.back();
    if (cmd.clip == r) return;
    if (cmd.indexCount == 0) cmd.clip = r;
    else newCommand();
}

void DrawList::popClip() {
    if (m_clipStack.size() <= 1) return;
    m_clipStack.pop_back();
    const Rect r = m_clipStack.back();
    DrawCmd& cmd = m_commands.back();
    if (cmd.clip == r) return;
    if (cmd.indexCount == 0) cmd.clip = r;
    else newCommand();
}

DrawList::Reservation DrawList::reserve(std::uint32_t vertexCount, std::uint32_t indexCount, TextureId texture) {
    setTexture(texture);
    const auto base = static_cast<std::uint32_t>(m_vertices.size());
    const auto firstIndex = m_indices.size();
    m_vertices.resize(m_vertices.size() + vertexCount);
    m_indices.resize(m_indices.size() + indexCount);
    m_commands.back().indexCount += indexCount;
    return {m_vertices.data() + base, m_indices.data() + firstIndex, base};
}

// ---- Paths ---------------------------------------------------------------------------------------

int DrawList::arcSegments(float radius) const {
    // Segments per quarter circle: keeps the chord error under ~0.3 px.
    return std::clamp(static_cast<int>(std::ceil(radius * 0.5f)) + 1, 2, 24);
}

void DrawList::pathArc(Vec2 center, float radius, float a0, float a1, int segments) {
    for (int i = 0; i <= segments; ++i) {
        const float a = a0 + (a1 - a0) * static_cast<float>(i) / static_cast<float>(segments);
        m_path.push_back({center.x + std::cos(a) * radius, center.y + std::sin(a) * radius});
    }
}

void DrawList::pathRect(Rect r, float rounding, std::uint8_t corners) {
    m_path.clear();
    rounding = std::min(rounding, std::min(r.width(), r.height()) * 0.5f);
    if (rounding < 0.5f || corners == CornerNone) {
        m_path.insert(m_path.end(), {r.min, {r.max.x, r.min.y}, r.max, {r.min.x, r.max.y}});
        return;
    }
    constexpr float pi = std::numbers::pi_v<float>;
    const int seg = arcSegments(rounding);
    auto corner = [&](bool round, Vec2 sharp, Vec2 center, float a0) {
        if (round) pathArc(center, rounding, a0, a0 + pi * 0.5f, seg);
        else m_path.push_back(sharp);
    };
    corner(corners & CornerTopLeft, r.min, {r.min.x + rounding, r.min.y + rounding}, pi);
    corner(corners & CornerTopRight, {r.max.x, r.min.y}, {r.max.x - rounding, r.min.y + rounding}, pi * 1.5f);
    corner(corners & CornerBottomRight, r.max, {r.max.x - rounding, r.max.y - rounding}, 0.0f);
    corner(corners & CornerBottomLeft, {r.min.x, r.max.y}, {r.min.x + rounding, r.max.y - rounding}, pi * 0.5f);
    // When the rounding is half the width or height (pills, circles) one arc ends where the next
    // begins: drop the repeated points, whose zero-length edges would give the fill and stroke
    // degenerate normals (visible as seams in translucent shapes).
    auto same = [](Vec2 a, Vec2 b) { return std::abs(a.x - b.x) < 1e-3f && std::abs(a.y - b.y) < 1e-3f; };
    m_path.erase(std::unique(m_path.begin(), m_path.end(), same), m_path.end());
    while (m_path.size() > 1 && same(m_path.front(), m_path.back())) m_path.pop_back();
}

// ---- Filled shapes ---------------------------------------------------------------------------------

void DrawList::rectFilled(Rect r, Color c, float rounding, std::uint8_t corners) {
    if (r.empty() || c.a == 0) return;
    if (rounding < 0.5f || corners == CornerNone) {
        rectGradient(r, c, c);
        return;
    }
    pathRect(r, rounding, corners);
    convexFill(m_path, c); // convexFill/polyline only touch m_normals, so m_path can be the input
}

void DrawList::rectGradient(Rect r, Color top, Color bottom) {
    if (r.empty()) return;
    auto [v, idx, base] = reserve(4, 6);
    v[0] = {r.min, kWhite, top};
    v[1] = {{r.max.x, r.min.y}, kWhite, top};
    v[2] = {r.max, kWhite, bottom};
    v[3] = {{r.min.x, r.max.y}, kWhite, bottom};
    const std::uint32_t q[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; ++i) idx[i] = base + q[i];
}

void DrawList::circleFilled(Vec2 center, float radius, Color c) {
    if (radius <= 0.0f || c.a == 0) return;
    m_path.clear();
    const int seg = arcSegments(radius) * 4;
    pathArc(center, radius, 0.0f, 2.0f * std::numbers::pi_v<float> * (1.0f - 1.0f / static_cast<float>(seg)), seg - 1);
    convexFill(m_path, c);
}

void DrawList::triangleFilled(Vec2 a, Vec2 b, Vec2 c, Color color) {
    const Vec2 pts[3] = {a, b, c};
    convexFill(pts, color);
}

void DrawList::convexFill(std::span<const Vec2> pts, Color c) {
    const std::size_t n = pts.size();
    if (n < 3 || c.a == 0) return;

    float area = 0.0f;
    for (std::size_t i = 0; i < n; ++i) {
        const Vec2 a = pts[i], b = pts[(i + 1) % n];
        area += a.x * b.y - b.x * a.y;
    }
    const float outward = area >= 0.0f ? 1.0f : -1.0f;

    m_normals.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const Vec2 d = normalize(pts[(i + 1) % n] - pts[i]);
        m_normals[i] = Vec2{d.y, -d.x} * outward; // normal of edge i → i+1
    }

    // 2 vertices per point (inner opaque, outer transparent); fan for the inside, quads for the fringe.
    const auto nv = static_cast<std::uint32_t>(n * 2);
    const auto ni = static_cast<std::uint32_t>((n - 2) * 3 + n * 6);
    auto [v, idx, base] = reserve(nv, ni);
    const Color transparent = c.withAlpha(0);
    for (std::size_t i = 0; i < n; ++i) {
        const Vec2 nm = miter(m_normals[(i + n - 1) % n], m_normals[i]) * (kAA * 0.5f);
        v[i * 2] = {pts[i] - nm, kWhite, c};
        v[i * 2 + 1] = {pts[i] + nm, kWhite, transparent};
    }
    std::uint32_t k = 0;
    for (std::uint32_t i = 2; i < n; ++i) {
        idx[k++] = base;
        idx[k++] = base + (i - 1) * 2;
        idx[k++] = base + i * 2;
    }
    for (std::uint32_t i = 0; i < n; ++i) {
        const std::uint32_t j = (i + 1) % static_cast<std::uint32_t>(n);
        const std::uint32_t in0 = base + i * 2, out0 = in0 + 1, in1 = base + j * 2, out1 = in1 + 1;
        idx[k++] = in0; idx[k++] = out0; idx[k++] = out1;
        idx[k++] = in0; idx[k++] = out1; idx[k++] = in1;
    }
}

// ---- Strokes -------------------------------------------------------------------------------------

void DrawList::rect(Rect r, Color c, float rounding, float thickness, std::uint8_t corners) {
    if (r.empty() || c.a == 0 || thickness <= 0.0f) return;
    const float h = thickness * 0.5f;
    pathRect(r.expand(-h), std::max(0.0f, rounding - h), corners);
    polyline(m_path, c, thickness, true);
}

void DrawList::circle(Vec2 center, float radius, Color c, float thickness) {
    if (radius <= 0.0f || c.a == 0) return;
    m_path.clear();
    const int seg = arcSegments(radius) * 4;
    pathArc(center, radius, 0.0f, 2.0f * std::numbers::pi_v<float> * (1.0f - 1.0f / static_cast<float>(seg)), seg - 1);
    polyline(m_path, c, thickness, true);
}

void DrawList::line(Vec2 a, Vec2 b, Color c, float thickness) {
    const Vec2 pts[2] = {a, b};
    polyline(pts, c, thickness, false);
}

void DrawList::polyline(std::span<const Vec2> pts, Color c, float thickness, bool closed) {
    const std::size_t n = pts.size();
    if (n < 2 || c.a == 0) return;
    const std::size_t edges = closed ? n : n - 1;

    m_normals.resize(n);
    for (std::size_t i = 0; i < edges; ++i) {
        const Vec2 d = normalize(pts[(i + 1) % n] - pts[i]);
        m_normals[i] = {d.y, -d.x};
    }
    if (!closed) m_normals[n - 1] = m_normals[n - 2];

    // Thin lines fade their alpha instead of getting thinner than a pixel.
    Color core = c;
    if (thickness < 1.0f) core = c.fade(thickness);
    const float coreHalf = std::max(0.0f, thickness * 0.5f - kAA * 0.5f);
    const float outerHalf = coreHalf + kAA;
    const Color transparent = c.withAlpha(0);

    // 4 vertices per point: outer+, core+, core-, outer-.
    const auto nv = static_cast<std::uint32_t>(n * 4);
    const auto ni = static_cast<std::uint32_t>(edges * 18);
    auto [v, idx, base] = reserve(nv, ni);
    for (std::size_t i = 0; i < n; ++i) {
        Vec2 nm;
        if (!closed && i == 0) nm = m_normals[0];
        else if (!closed && i == n - 1) nm = m_normals[n - 2];
        else nm = miter(m_normals[(i + n - 1) % n], m_normals[i]);
        v[i * 4 + 0] = {pts[i] + nm * outerHalf, kWhite, transparent};
        v[i * 4 + 1] = {pts[i] + nm * coreHalf, kWhite, core};
        v[i * 4 + 2] = {pts[i] - nm * coreHalf, kWhite, core};
        v[i * 4 + 3] = {pts[i] - nm * outerHalf, kWhite, transparent};
    }
    std::uint32_t k = 0;
    for (std::uint32_t i = 0; i < edges; ++i) {
        const std::uint32_t j = (i + 1) % static_cast<std::uint32_t>(n);
        const std::uint32_t a = base + i * 4, b = base + j * 4;
        for (std::uint32_t s = 0; s < 3; ++s) { // three strips: fringe+, core, fringe-
            idx[k++] = a + s; idx[k++] = a + s + 1; idx[k++] = b + s + 1;
            idx[k++] = a + s; idx[k++] = b + s + 1; idx[k++] = b + s;
        }
    }
}

// ---- Text & images ---------------------------------------------------------------------------------

float DrawList::text(Font& font, Vec2 pos, Color c, std::string_view s) {
    float pen = std::round(pos.x);
    const float start = pen;
    const float baseline = std::round(pos.y) + font.ascent();
    const Rect clipRect = m_clipStack.back();
    const bool visibleLine = c.a != 0 && pos.y < clipRect.max.y && pos.y + font.lineHeight() > clipRect.min.y;
    char32_t prev = 0;
    for (std::size_t i = 0; i < s.size();) {
        const char32_t cp = utf8::decode(s, i);
        if (prev) pen += font.kerning(prev, cp);
        prev = cp;
        const Glyph& g = font.glyph(cp);
        if (visibleLine && g.visible && pen + g.quad.min.x < clipRect.max.x && pen + g.quad.max.x > clipRect.min.x) {
            const float x0 = std::round(pen) + g.quad.min.x, y0 = baseline + g.quad.min.y;
            const float x1 = std::round(pen) + g.quad.max.x, y1 = baseline + g.quad.max.y;
            auto [v, idx, base] = reserve(4, 6);
            v[0] = {{x0, y0}, g.uv.min, c};
            v[1] = {{x1, y0}, {g.uv.max.x, g.uv.min.y}, c};
            v[2] = {{x1, y1}, g.uv.max, c};
            v[3] = {{x0, y1}, {g.uv.min.x, g.uv.max.y}, c};
            const std::uint32_t q[6] = {0, 1, 2, 0, 2, 3};
            for (int t = 0; t < 6; ++t) idx[t] = base + q[t];
        }
        pen += g.advance;
    }
    return pen - start;
}

void DrawList::textInRect(Font& font, Rect r, Color c, std::string_view s, Align align) {
    if (s.empty()) return;
    const float y = r.min.y + std::floor((r.height() - font.lineHeight()) * 0.5f);
    float width = font.measure(s);
    if (width > r.width()) {
        constexpr std::string_view ellipsis = "\xE2\x80\xA6"; // …
        const float ellipsisW = font.measure(ellipsis);
        std::size_t end = s.size();
        while (end > 0) {
            end = utf8::prev(s, end);
            if (font.measure(s.substr(0, end)) + ellipsisW <= r.width()) break;
        }
        const float x = text(font, {r.min.x, y}, c, s.substr(0, end));
        if (ellipsisW <= r.width()) text(font, {r.min.x + x, y}, c, ellipsis);
        return;
    }
    float x = r.min.x;
    if (align == Align::Center) x = r.min.x + std::floor((r.width() - width) * 0.5f);
    else if (align == Align::Right) x = r.max.x - width;
    text(font, {x, y}, c, s);
}

void DrawList::image(Rect r, TextureId texture, Vec2 uv0, Vec2 uv1, Color tint) {
    if (r.empty()) return;
    // Application textures take normalised uvs; atlas uvs are texels (normalised in finish()).
    auto [v, idx, base] = reserve(4, 6, texture);
    v[0] = {r.min, uv0, tint};
    v[1] = {{r.max.x, r.min.y}, {uv1.x, uv0.y}, tint};
    v[2] = {r.max, uv1, tint};
    v[3] = {{r.min.x, r.max.y}, {uv0.x, uv1.y}, tint};
    const std::uint32_t q[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; ++i) idx[i] = base + q[i];
}

// ---- Output --------------------------------------------------------------------------------------------

void DrawList::finish(const FontAtlas& atlas) {
    setAlphaScale(1.0f); // flush a pending fade
    const float invW = 1.0f / static_cast<float>(atlas.width());
    const float invH = 1.0f / static_cast<float>(atlas.height());
    // Each vertex belongs to exactly one command; find vertex ranges through the indices.
    std::size_t out = 0;
    for (std::size_t c = 0; c < m_commands.size(); ++c) {
        const DrawCmd cmd = m_commands[c];
        if (cmd.indexCount == 0) continue;
        if (cmd.texture == kAtlasTexture) {
            std::uint32_t lo = UINT32_MAX, hi = 0;
            for (std::uint32_t i = cmd.indexOffset; i < cmd.indexOffset + cmd.indexCount; ++i) {
                lo = std::min(lo, m_indices[i]);
                hi = std::max(hi, m_indices[i]);
            }
            for (std::uint32_t vtx = lo; vtx <= hi; ++vtx) {
                m_vertices[vtx].uv.x *= invW;
                m_vertices[vtx].uv.y *= invH;
            }
        }
        m_commands[out++] = cmd;
    }
    m_commands.resize(out);
}

std::size_t DrawData::totalVertices() const {
    std::size_t n = 0;
    for (const DrawList* list : lists) n += list->vertices().size();
    return n;
}

std::size_t DrawData::totalIndices() const {
    std::size_t n = 0;
    for (const DrawList* list : lists) n += list->indices().size();
    return n;
}

} // namespace knit
