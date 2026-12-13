// Paint: turns the laid-out tree into one DrawList.
//
// Each widget's own geometry (background, border, paintContent) is recorded once and cached on
// the widget (PaintCache). paint() walks the tree and copies the cached geometry into the list,
// moved by however far the widget moved since it was recorded (so scrolling and reflowing
// siblings re-record nothing); only widgets that changed (markRepaint, new size, opacity, scale,
// fonts) are recorded again. When nothing changed at all, the finished list is returned as is.

#include <algorithm>

#include "knit/Font.hpp"
#include "knit/retained/Document.hpp"
#include "knit/retained/Paint.hpp"

#include "PaintCache.hpp"

namespace knit::retained {

namespace {

Rect scaled(const Rect& r, float s) { return {r.min * s, r.max * s}; }

/// Rounding for DrawList, which takes one radius plus a corner mask: the largest radius,
/// applied to every corner that has one.
void rounding(const ComputedStyle& s, float scale, float& radius, std::uint8_t& corners) {
    radius = std::max({s.borderTopLeftRadius, s.borderTopRightRadius, s.borderBottomRightRadius, s.borderBottomLeftRadius}) * scale;
    corners = CornerNone;
    if (s.borderTopLeftRadius > 0) corners |= CornerTopLeft;
    if (s.borderTopRightRadius > 0) corners |= CornerTopRight;
    if (s.borderBottomRightRadius > 0) corners |= CornerBottomRight;
    if (s.borderBottomLeftRadius > 0) corners |= CornerBottomLeft;
}

} // namespace

Font* PaintContext::font(const ComputedStyle& s) const { return document.fontFor(s.fontSize, s.fontWeight, s.fontStyle); }

const DrawData& Document::paint() {
    FontAtlas* atlas = m_atlas;
    if (!atlas) {
        if (!m_ownAtlas) m_ownAtlas = std::make_unique<FontAtlas>();
        atlas = m_ownAtlas.get();
    }
    m_stats.widgetsRepainted = 0;
    m_stats.widgetsReused = 0;
    m_stats.widgetsCulled = 0;
    // Nothing changed: the finished list is still valid. An atlas change (new glyphs, growth)
    // needs the list composed again (uvs are normalised by atlas size), but no re-recording.
    if (!m_needsRepaint && atlas->version() == m_paintedAtlasVersion && atlas == m_drawData.atlas) return m_drawData;
    m_needsRepaint = false;

    const Vec2 display = m_size * m_scale;
    m_drawList.reset(Rect::xywh(0, 0, display.x, display.y));
    paintWidget(m_root, 1.0f);
    m_drawList.setAlphaScale(1.0f);
    m_drawList.finish(*atlas);
    m_paintedAtlasVersion = atlas->version(); // after finish: painting may have added glyphs

    m_drawData.lists.assign(1, &m_drawList);
    m_drawData.displaySize = display;
    m_drawData.atlas = atlas;
    return m_drawData;
}

void Document::recordOwnGeometry(Widget& e, const ComputedStyle& s, const Rect& box, float alpha) {
    // Recorded into a scratch list with an unbounded clip, then kept per widget.
    constexpr float kHuge = 1.0e7f;
    const Rect unclipped{{-kHuge, -kHuge}, {kHuge, kHuge}};
    m_scratch.reset(unclipped);
    m_scratch.setAlphaScale(alpha);

    float radius = 0.0f;
    std::uint8_t corners = CornerNone;
    rounding(s, m_scale, radius, corners);
    if (s.backgroundColor.a > 0) m_scratch.rectFilled(box, s.backgroundColor, radius, corners);

    const float bl = s.borderLeftWidth * m_scale, bt = s.borderTopWidth * m_scale;
    const float br = s.borderRightWidth * m_scale, bb = s.borderBottomWidth * m_scale;
    if (s.borderColor.a > 0 && (bl > 0 || bt > 0 || br > 0 || bb > 0)) {
        if (bl == bt && bt == br && br == bb) {
            m_scratch.rect(box, s.borderColor, radius, bl, corners);
        } else { // uneven sides: square strips
            if (bt > 0) m_scratch.rectFilled({box.min, {box.max.x, box.min.y + bt}}, s.borderColor);
            if (bb > 0) m_scratch.rectFilled({{box.min.x, box.max.y - bb}, box.max}, s.borderColor);
            if (bl > 0) m_scratch.rectFilled({{box.min.x, box.min.y + bt}, {box.min.x + bl, box.max.y - bb}}, s.borderColor);
            if (br > 0) m_scratch.rectFilled({{box.max.x - br, box.min.y + bt}, {box.max.x, box.max.y - bb}}, s.borderColor);
        }
    }
    const Rect content = scaled(e.contentRect().translate(e.globalRect().min), m_scale);
    PaintContext ctx{m_scratch, *this, m_scale, box, content};
    e.paintContent(ctx);
    m_scratch.setAlphaScale(1.0f); // flush the fade into the vertices

    if (!e.m_paintCache) e.m_paintCache = std::make_unique<PaintCache>();
    PaintCache& c = *e.m_paintCache;
    const auto v = m_scratch.vertices();
    const auto idx = m_scratch.indices();
    c.vertices.assign(v.begin(), v.end());
    c.indices.assign(idx.begin(), idx.end());
    c.segments.clear();
    for (const DrawCmd& cmd : m_scratch.commands()) {
        if (cmd.indexCount == 0) continue;
        const bool clipped = !(cmd.clip == unclipped);
        c.segments.push_back({cmd.texture, clipped, clipped ? cmd.clip : Rect{}, cmd.indexOffset, cmd.indexCount});
    }
    c.origin = box.min;
    c.size = box.size();
    c.content = content.translate(Vec2{} - box.min);
    c.alpha = alpha;
    c.epoch = m_paintEpoch;
}

void Document::appendCached(const PaintCache& c, Vec2 offset) {
    for (const PaintCache::Segment& seg : c.segments) {
        if (seg.clipped) m_drawList.pushClip(seg.clip.translate(offset));
        // Vertices used by this segment: indices are absolute into c.vertices.
        std::uint32_t lo = UINT32_MAX, hi = 0;
        for (std::uint32_t i = seg.indexOffset; i < seg.indexOffset + seg.indexCount; ++i) {
            lo = std::min(lo, c.indices[i]);
            hi = std::max(hi, c.indices[i]);
        }
        const std::uint32_t vertexCount = hi - lo + 1;
        const DrawList::Reservation r = m_drawList.reserve(vertexCount, seg.indexCount, seg.texture);
        for (std::uint32_t k = 0; k < vertexCount; ++k) {
            Vertex vtx = c.vertices[lo + k];
            vtx.pos = vtx.pos + offset;
            r.vertices[k] = vtx;
        }
        for (std::uint32_t i = 0; i < seg.indexCount; ++i) r.indices[i] = c.indices[seg.indexOffset + i] - lo + r.baseVertex;
        if (seg.clipped) m_drawList.popClip();
    }
}

void Document::paintWidget(Widget& e, float parentAlpha) {
    const ComputedStyle& s = e.computedStyle();
    if (s.display == Display::None) return;
    const float alpha = parentAlpha * std::clamp(s.opacity, 0.0f, 1.0f);
    if (alpha <= 0.0f) return;

    const Rect box = scaled(e.globalRect(), m_scale);
    // Culling: a widget entirely outside the current clip (an ancestor's overflow: hidden, or
    // the display) adds nothing visible, so it isn't recorded or copied. Its paint flag stays
    // set, so it is recorded when it scrolls into view. The margin covers anti-aliasing fringes.
    // Children can extend past their parent's box, so they are still visited, unless this
    // widget clips them to its own box.
    const float cullMargin = 2.0f * m_scale;
    if (!box.expand(cullMargin).overlaps(m_drawList.clip())) {
        ++m_stats.widgetsCulled;
        if (s.overflow == Overflow::Hidden) return;
        for (std::size_t i = 0; i < e.childCount(); ++i) paintWidget(e.child(i), alpha);
        return;
    }
    if (s.visibility == Visibility::Visible) {
        PaintCache* c = e.m_paintCache.get();
        const Rect content = scaled(e.contentRect().translate(e.globalRect().min), m_scale).translate(Vec2{} - box.min);
        const bool reusable = c && !e.m_paintDirty && c->epoch == m_paintEpoch && c->alpha == alpha &&
                              c->size == box.size() && c->content == content;
        if (reusable) {
            ++m_stats.widgetsReused;
        } else {
            recordOwnGeometry(e, s, box, alpha);
            c = e.m_paintCache.get();
            ++m_stats.widgetsRepainted;
        }
        appendCached(*c, box.min - c->origin);
    }
    e.m_paintDirty = false;

    if (e.childCount() == 0) return;
    const bool clip = s.overflow == Overflow::Hidden;
    if (clip) {
        // Children are clipped to the padding box (inside the border).
        const Rect padding{{box.min.x + s.borderLeftWidth * m_scale, box.min.y + s.borderTopWidth * m_scale},
                           {box.max.x - s.borderRightWidth * m_scale, box.max.y - s.borderBottomWidth * m_scale}};
        m_drawList.pushClip(padding);
    }
    for (std::size_t i = 0; i < e.childCount(); ++i) paintWidget(e.child(i), alpha);
    if (clip) m_drawList.popClip();
}

} // namespace knit::retained
