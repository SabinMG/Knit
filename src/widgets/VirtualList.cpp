#include "knit/retained/widgets/VirtualList.hpp"

#include <algorithm>
#include <cmath>

namespace knit::retained {

VirtualList::VirtualList() { addClass("knit-virtual-list"); }

VirtualList& VirtualList::setItems(MakeItem make, BindItem bind) {
    // Widgets of the old factory may be of another kind: remove them, new ones are made.
    for (Slot& s : m_slots) m_content->remove(*s.widget);
    m_slots.clear();
    m_make = std::move(make);
    m_bind = std::move(bind);
    realize(true);
    return *this;
}

VirtualList& VirtualList::setItemCount(std::size_t count) {
    m_count = count;
    if (m_scrollTo && *m_scrollTo >= count) m_scrollTo.reset();
    realize(true);
    return *this;
}

VirtualList& VirtualList::setItemHeight(float height) {
    height = std::max(1.0f, height);
    if (height != m_itemHeight) {
        m_itemHeight = height;
        realize(false);
    }
    return *this;
}

VirtualList& VirtualList::setItemWidth(float width) {
    width = std::max(0.0f, width);
    if (width != m_itemWidth) {
        m_itemWidth = width;
        realize(false);
    }
    return *this;
}

VirtualList& VirtualList::setGap(float gap) {
    gap = std::max(0.0f, gap);
    if (gap != m_gap) {
        m_gap = gap;
        realize(false);
    }
    return *this;
}

VirtualList& VirtualList::setOverscan(int rows) {
    m_overscan = std::max(0, rows);
    realize(false);
    return *this;
}

void VirtualList::refresh() { realize(true); }

void VirtualList::refreshItem(std::size_t index) {
    if (!m_bind) return;
    for (const Slot& s : m_slots)
        if (s.used && s.index == index) m_bind(*s.widget, index);
}

void VirtualList::scrollToIndex(std::size_t index) {
    if (index >= m_count) return;
    m_scrollTo = index;
    markLayoutDirty(); // applied in postLayout, when the content height is known
}

Widget* VirtualList::itemWidget(std::size_t index) const {
    for (const Slot& s : m_slots)
        if (s.used && s.index == index) return s.widget;
    return nullptr;
}

std::optional<std::size_t> VirtualList::indexOf(const Widget& widget) const {
    const Widget* w = &widget;
    while (w && w->parent() != m_content) w = w->parent();
    if (!w) return std::nullopt;
    for (const Slot& s : m_slots)
        if (s.widget == w) return s.used ? std::optional<std::size_t>(s.index) : std::nullopt;
    return std::nullopt;
}

void VirtualList::forEachItem(const std::function<void(Widget&, std::size_t)>& fn) const {
    for (const Slot& s : m_slots)
        if (s.used) fn(*s.widget, s.index);
}

Rect VirtualList::cellRect(std::size_t index) const {
    const std::size_t row = index / m_columns, col = index % m_columns;
    const float x = m_padLeft + static_cast<float>(col) * (m_cellWidth + m_gap);
    const float y = m_padTop + static_cast<float>(row) * rowStep();
    return Rect::xywh(x, y, m_cellWidth, m_itemHeight);
}

void VirtualList::postLayout() {
    ScrollView::postLayout(); // clamps the offset (may call scrollChanged → realize)
    realize(false);
    if (m_scrollTo && m_count > 0) {
        // Show the item: the content height was written in an earlier pass, so the range is right.
        const Rect r = cellRect(*m_scrollTo);
        const Rect view = m_viewport->contentRect(); // in the viewport's box
        const float top = m_content->layout().min.y + r.min.y, bottom = top + r.height();
        if (m_content->layout().height() >= m_contentHeight - 0.5f) { // laid out at its new height
            m_scrollTo.reset();
            if (top < view.min.y + m_offset) setScrollOffset(top - view.min.y);
            else if (bottom > view.max.y + m_offset) setScrollOffset(std::min(bottom - view.max.y, top - view.min.y));
        } else {
            markLayoutDirty(); // try again next pass
        }
    }
}

void VirtualList::scrollChanged() { realize(false); }

void VirtualList::realize(bool rebindAll) {
    if (m_realizing) return; // setScrollOffset from inside (clamping) must not re-enter
    m_realizing = true;

    // Geometry from the last layout: the content's padding box and the viewport's height.
    const Rect content = m_content->contentRect(); // relative to the content's border box
    const float boxWidth = std::max(0.0f, content.width());
    const float padBottom = std::max(0.0f, m_content->layout().height() - content.max.y);
    m_padLeft = content.min.x;
    m_padTop = content.min.y;
    m_columns = m_itemWidth > 0.0f ? std::max<std::size_t>(1, static_cast<std::size_t>(std::floor((boxWidth + m_gap) / (m_itemWidth + m_gap)))) : 1;
    m_cellWidth = m_itemWidth > 0.0f ? m_itemWidth : boxWidth;

    // The content is as tall as every row would be, so the scroll bar is right.
    const std::size_t rows = (m_count + m_columns - 1) / m_columns;
    const float rowsHeight = rows > 0 ? static_cast<float>(rows) * m_itemHeight + static_cast<float>(rows - 1) * m_gap : 0.0f;
    const float height = m_padTop + rowsHeight + padBottom;
    if (std::abs(height - m_contentHeight) > 0.01f) {
        m_contentHeight = height;
        m_content->style().height = px(height);
    }

    // Rows in view (and the overscan margin).
    float viewHeight = m_viewport->contentRect().height();
    if (viewHeight <= 0.0f) viewHeight = layout().height();
    const float step = rowStep();
    const auto firstRow = static_cast<std::ptrdiff_t>(std::floor((m_offset - m_padTop) / step)) - m_overscan;
    const auto lastRow = static_cast<std::ptrdiff_t>(std::ceil((m_offset + viewHeight - m_padTop) / step)) + m_overscan;
    const auto clampRow = [&](std::ptrdiff_t r) { return static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(r, 0, static_cast<std::ptrdiff_t>(rows))); };
    const std::size_t first = m_make ? std::min(m_count, clampRow(firstRow) * m_columns) : 0;
    const std::size_t last = m_make ? std::min(m_count, clampRow(lastRow) * m_columns) : 0;
    m_first = first;
    m_last = std::max(first, last);

    // Free the widgets of items that left the range; keep the others where they are.
    std::vector<Slot*> byIndex(m_last - m_first, nullptr);
    std::vector<Slot*> spare;
    for (Slot& s : m_slots) {
        if (s.used && s.index >= m_first && s.index < m_last && !byIndex[s.index - m_first]) {
            byIndex[s.index - m_first] = &s;
            if (rebindAll && m_bind) m_bind(*s.widget, s.index);
            continue;
        }
        if (s.used) {
            s.used = false;
            s.widget->style().display = Display::None;
        }
        spare.push_back(&s);
    }
    // Make or reuse widgets for the items that came in, then place every shown item.
    for (std::size_t i = m_first; i < m_last; ++i) {
        Slot* s = byIndex[i - m_first];
        if (!s) {
            if (!spare.empty()) {
                s = spare.back();
                spare.pop_back();
            } else {
                std::unique_ptr<Widget> w = m_make();
                if (!w) break;
                w->addClass("knit-virtual-list__item");
                Widget& added = m_content->append(std::move(w));
                Style& st = added.style();
                st.position = Position::Absolute;
                m_slots.push_back({&added, 0, false, {}});
                s = &m_slots.back();
            }
            if (!s->used) s->widget->style().display = Display::Flex;
            s->used = true;
            s->index = i;
            byIndex[i - m_first] = s;
            if (m_bind) m_bind(*s->widget, i);
        }
        const Rect r = cellRect(i);
        if (!(r.min == s->placed.min) || !(r.max == s->placed.max)) {
            s->placed = r;
            Style& st = s->widget->style();
            st.left = px(r.min.x);
            st.top = px(r.min.y);
            st.width = px(r.width());
            st.height = px(r.height());
        }
    }
    m_realizing = false;
}

} // namespace knit::retained
