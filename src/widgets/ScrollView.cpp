#include "knit/retained/widgets/ScrollView.hpp"

#include <algorithm>
#include <cmath>

#include "knit/retained/Document.hpp"
#include "knit/retained/Paint.hpp"

namespace knit::retained {

/// The scroll bar: draws its thumb from the view's state, and drags it.
class ScrollBar : public WidgetT<ScrollBar, Widget> {
public:
    explicit ScrollBar(ScrollView& view) : m_view(view) {}
    [[nodiscard]] std::string_view typeName() const override { return "ScrollBar"; }

    /// The thumb, in document coordinates (empty when nothing overflows).
    [[nodiscard]] Rect thumb() const {
        const float max = m_view.maxScrollOffset();
        if (max <= 0.0f) return {};
        const Rect track = contentRect().translate(globalRect().min);
        const float viewH = m_view.m_viewport->contentRect().height();
        const float trackH = track.height();
        const float thumbH = std::clamp(trackH * viewH / (viewH + max), std::min(20.0f, trackH), trackH);
        const float y = track.min.y + (trackH - thumbH) * (m_view.m_offset / max);
        return {{track.min.x, y}, {track.max.x, y + thumbH}};
    }

    [[nodiscard]] bool hitTest(Vec2) const override { return m_view.maxScrollOffset() > 0.0f; }

    void paintContent(PaintContext& ctx) override {
        const Rect t = thumb();
        if (t.width() <= 0.0f || t.height() <= 0.0f) return;
        const ComputedStyle& s = computedStyle();
        const Rect px{t.min * ctx.scale, t.max * ctx.scale};
        ctx.list.rectFilled(px, s.color, std::min(px.width(), px.height()) * 0.5f);
    }

protected:
    void defaultAction(Event& e) override {
        Document* doc = document();
        if (!doc) return;
        switch (e.type) {
        case EventType::PointerDown: {
            const auto& p = static_cast<const PointerEvent&>(e);
            if (p.button != MouseButton::Left) return;
            const Rect t = thumb();
            if (t.height() <= 0.0f) return;
            if (p.position.y < t.min.y || p.position.y > t.max.y) // on the track: jump there
                dragTo(p.position.y - t.height() * 0.5f, t);
            m_grab = p.position.y - thumb().min.y;
            doc->capturePointer(*this);
            e.stopPropagation();
            break;
        }
        case EventType::PointerMove:
            if (doc->pointerCapture() == this) dragTo(static_cast<const PointerEvent&>(e).position.y - m_grab, thumb());
            break;
        case EventType::PointerUp:
            if (doc->pointerCapture() == this) doc->releasePointer();
            break;
        default: break;
        }
    }

private:
    /// Moves the thumb's top edge to `top` (document y).
    void dragTo(float top, const Rect& t) {
        const Rect track = contentRect().translate(globalRect().min);
        const float range = track.height() - t.height();
        if (range <= 0.0f) return;
        m_view.setScrollOffset((top - track.min.y) / range * m_view.maxScrollOffset());
    }

    ScrollView& m_view;
    float m_grab = 0.0f;
};

ScrollView::ScrollView() {
    m_viewport = &add<Widget>().addClass("knit-scroll-view__viewport");
    m_content = &m_viewport->add<Widget>().addClass("knit-scroll-view__content");
    m_bar = &add<ScrollBar>(*this).addClass("knit-scroll-view__scrollbar");
}

float ScrollView::maxScrollOffset() const {
    return std::max(0.0f, m_content->layout().max.y - m_viewport->contentRect().max.y);
}

ScrollView& ScrollView::setScrollOffset(float offset) {
    offset = std::clamp(offset, 0.0f, maxScrollOffset());
    if (const Document* doc = document()) offset = std::round(offset * doc->scale()) / doc->scale(); // crisp text
    if (offset == m_offset) return *this;
    m_offset = offset;
    m_viewport->setChildrenOffset({0.0f, m_offset});
    m_bar->markRepaint();
    scrollChanged();
    return *this;
}

void ScrollView::scrollIntoView(const Widget& descendant) {
    // Positions from the layout boxes (parent-relative), not globalRect(): this also runs from
    // postLayout() hooks, where the global rects of new descendants aren't updated yet.
    float top = 0.0f;
    const Widget* w = &descendant;
    while (w && w != m_content) {
        top += w->layout().min.y;
        const Widget* parent = w->parent();
        if (parent && parent != m_content) top -= parent->childrenOffset().y; // nested scrolling
        w = parent;
    }
    if (!w) return; // not inside this view
    top += m_content->layout().min.y; // in the viewport's box, unscrolled
    const float bottom = top + descendant.layout().height();
    const Rect view = m_viewport->contentRect();
    if (top < view.min.y + m_offset) setScrollOffset(top - view.min.y);
    else if (bottom > view.max.y + m_offset) setScrollOffset(std::min(bottom - view.max.y, top - view.min.y));
}

void ScrollView::defaultAction(Event& e) {
    if (e.type != EventType::Wheel) return;
    const auto& w = static_cast<const WheelEvent&>(e);
    const float before = m_offset;
    setScrollOffset(m_offset - w.delta.y * m_wheelStep);
    if (m_offset != before) e.stopPropagation(); // used up: outer views don't scroll too
}

void ScrollView::postLayout() {
    // Content or viewport size changed: keep the offset in range, redraw the thumb.
    const float before = m_offset;
    m_offset = std::clamp(m_offset, 0.0f, maxScrollOffset());
    if (m_offset != before || m_viewport->childrenOffset().y != m_offset) m_viewport->setChildrenOffset({0.0f, m_offset});
    m_bar->markRepaint();
    if (m_offset != before) scrollChanged();
}

} // namespace knit::retained
