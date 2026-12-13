#include "knit/retained/widgets/SplitView.hpp"

#include <algorithm>
#include <numeric>

#include "knit/retained/Document.hpp"
#include "knit/retained/Events.hpp"

namespace knit::retained {

SplitView::SplitView(Axis axis) {
    addClass("knit-split-view");
    setAxis(axis);
}

SplitView& SplitView::setAxis(Axis axis) {
    m_axis = axis;
    style().flexDirection = axis == Axis::Row ? FlexDirection::Row : FlexDirection::Column;
    setCursor(axis == Axis::Row ? Cursor::ResizeH : Cursor::ResizeV);
    removeClass(axis == Axis::Row ? "knit-split-view--column" : "knit-split-view--row");
    addClass(axis == Axis::Row ? "knit-split-view--row" : "knit-split-view--column");
    m_applied = false; // the min-size property depends on the axis
    applyWeights();
    return *this;
}

SplitView& SplitView::setWeights(std::vector<float> weights) {
    for (float& w : weights) w = std::max(w, 0.0f);
    m_weights = std::move(weights);
    m_applied = false;
    applyWeights();
    return *this;
}

SplitView& SplitView::onResize(std::function<void(const std::vector<float>&)> fn) {
    m_onResize = std::move(fn);
    return *this;
}

void SplitView::applyWeights() {
    const std::size_t n = childCount();
    if (n == 0) return;
    const float fill = m_weights.empty() ? 1.0f
                                         : std::accumulate(m_weights.begin(), m_weights.end(), 0.0f) / static_cast<float>(m_weights.size());
    m_weights.resize(n, fill);
    float sum = std::accumulate(m_weights.begin(), m_weights.end(), 0.0f);
    if (sum <= 0.0f) {
        std::fill(m_weights.begin(), m_weights.end(), 1.0f);
        sum = static_cast<float>(n);
    }
    for (std::size_t i = 0; i < n; ++i) {
        m_weights[i] /= sum;
        Widget& c = child(i);
        Style& s = c.style();
        // Each child starts at its share of the inner size and the gaps are taken from all in
        // proportion (shrinking is weighted by basis), so sizes follow the weights exactly.
        // Unlike growing from a zero basis, this doesn't depend on how an engine combines
        // min sizes with growing (Yoga clamps the basis to the min size first; CSS doesn't).
        s.flexGrow = 0.0f;
        s.flexShrink = 1.0f;
        s.flexBasis = pct(m_weights[i] * 100.0f);
        // Along the axis a child never gets less than the minimum, from layout or a drag.
        (m_axis == Axis::Row ? s.minWidth : s.minHeight) = px(m_minPaneSize);
        (m_axis == Axis::Row ? s.minHeight : s.minWidth) = px(0.0f);
        // Only the gaps show the resize cursor; a nested split view keeps its own.
        if (dynamic_cast<SplitView*>(&c) == nullptr) c.setCursor(Cursor::Arrow);
    }
    m_applied = true;
}

void SplitView::postLayout() {
    // Children added after setWeights (markup sets attributes before adding children).
    if (!m_applied || m_weights.size() != childCount()) applyWeights();
}

int SplitView::gapAt(Vec2 point) const {
    const float p = along(point);
    for (std::size_t i = 0; i + 1 < childCount(); ++i) {
        const Rect& a = child(i).globalRect();
        const Rect& b = child(i + 1).globalRect();
        const float end = m_axis == Axis::Row ? a.max.x : a.max.y;
        const float next = m_axis == Axis::Row ? b.min.x : b.min.y;
        if (p >= end - 1.0f && p <= next + 1.0f) return static_cast<int>(i);
    }
    return -1;
}

void SplitView::defaultAction(Event& e) {
    Document* doc = document();
    if (!doc) return;
    switch (e.type) {
    case EventType::PointerDown: {
        const auto& p = static_cast<const PointerEvent&>(e);
        if (e.target != this || p.button != MouseButton::Left) return; // children cover all but the gaps
        m_dragGap = gapAt(p.position);
        if (m_dragGap < 0) return;
        m_dragStart = along(p.position);
        const Widget& a = child(static_cast<std::size_t>(m_dragGap));
        const Widget& b = child(static_cast<std::size_t>(m_dragGap) + 1);
        m_dragFirst = sizeOf(a);
        m_dragSecond = sizeOf(b);
        // Flex layout shares out the space left after padding and borders: weights split that.
        m_fixedFirst = m_dragFirst - (m_axis == Axis::Row ? a.contentRect().width() : a.contentRect().height());
        m_fixedSecond = m_dragSecond - (m_axis == Axis::Row ? b.contentRect().width() : b.contentRect().height());
        doc->capturePointer(*this);
        e.stopPropagation();
        break;
    }
    case EventType::PointerMove: {
        if (m_dragGap < 0 || doc->pointerCapture() != this) return;
        const float total = m_dragFirst + m_dragSecond;
        const float minSize = std::min(m_minPaneSize, total * 0.5f);
        const float first = std::clamp(m_dragFirst + along(static_cast<const PointerEvent&>(e).position) - m_dragStart,
                                       minSize, total - minSize);
        const auto i = static_cast<std::size_t>(m_dragGap);
        const float pair = m_weights[i] + m_weights[i + 1]; // the two children share their weight
        const float freeFirst = std::max(first - m_fixedFirst, 0.0f);
        const float freeSecond = std::max(total - first - m_fixedSecond, 0.0f);
        m_weights[i] = freeFirst + freeSecond > 0.0f ? pair * freeFirst / (freeFirst + freeSecond) : pair * 0.5f;
        m_weights[i + 1] = pair - m_weights[i];
        applyWeights();
        break;
    }
    case EventType::PointerUp:
        if (m_dragGap >= 0 && doc->pointerCapture() == this) {
            doc->releasePointer();
            m_dragGap = -1;
            if (m_onResize) m_onResize(m_weights);
        }
        break;
    default: break;
    }
}

} // namespace knit::retained
