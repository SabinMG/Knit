#pragma once

#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "knit/retained/widgets/ScrollView.hpp"

namespace knit::retained {

/// A scrolling list (or grid) of any number of items where only the items in view, plus a few
/// rows of margin, exist as widgets. Items have one fixed size; the list knows only how many
/// there are. Two callbacks make and fill item widgets; widgets that scroll out of view are
/// reused for the ones that scroll in:
///     auto& list = root.add<VirtualList>().setItemHeight(24);
///     list.setItems([] { return std::make_unique<Label>(); },
///                   [&](Widget& w, std::size_t i) { static_cast<Label&>(w).setText(names[i]); });
///     list.setItemCount(names.size());     // call again (or refresh()) when the data changes
///
/// With an item width it is a grid: as many columns as fit, filled row by row. Items are
/// absolutely positioned inside `.knit-scroll-view__content` (its padding is kept) and get the
/// class `.knit-virtual-list__item`. Keep per-item state (selection...) in your data and apply
/// it in the bind callback: a widget shows different items over time. To find which item an
/// event came from, use indexOf(widget).
class VirtualList : public WidgetT<VirtualList, ScrollView> {
public:
    using MakeItem = std::function<std::unique_ptr<Widget>()>;
    using BindItem = std::function<void(Widget& item, std::size_t index)>;

    VirtualList();

    [[nodiscard]] std::string_view typeName() const override { return "VirtualList"; }

    /// How item widgets are made, and filled for an index. Item widgets made before are
    /// removed (a list can switch between kinds of items, e.g. grid tiles and list rows).
    VirtualList& setItems(MakeItem make, BindItem bind);
    /// Number of items. Every shown item is bound again (indices may mean other data now).
    VirtualList& setItemCount(std::size_t count);
    [[nodiscard]] std::size_t itemCount() const noexcept { return m_count; }

    /// Item height in logical pixels (default 24).
    VirtualList& setItemHeight(float height);
    [[nodiscard]] float itemHeight() const noexcept { return m_itemHeight; }
    /// 0 (default): items are as wide as the list, one per row. Otherwise a grid of cells this wide.
    VirtualList& setItemWidth(float width);
    [[nodiscard]] float itemWidth() const noexcept { return m_itemWidth; }
    /// Space between rows and between columns (default 0).
    VirtualList& setGap(float gap);
    /// Rows made beyond each edge of the view, so fast scrolling doesn't show gaps (default 2).
    VirtualList& setOverscan(int rows);
    /// Columns in the last layout (1 for a list).
    [[nodiscard]] std::size_t columns() const noexcept { return m_columns; }

    /// Binds every shown item again (the data changed, the count didn't).
    void refresh();
    /// Binds one item again, if it is shown.
    void refreshItem(std::size_t index);
    /// Scrolls the least amount that shows the item (after the next layout if needed).
    void scrollToIndex(std::size_t index);

    /// The widget showing `index`, or nullptr when that item isn't made (out of view).
    [[nodiscard]] Widget* itemWidget(std::size_t index) const;
    /// The item a widget belongs to (the item widget itself or anything inside it).
    [[nodiscard]] std::optional<std::size_t> indexOf(const Widget& widget) const;
    /// The items that exist as widgets: [first, last).
    [[nodiscard]] std::pair<std::size_t, std::size_t> realizedRange() const noexcept { return {m_first, m_last}; }
    /// Calls `fn` for every item that exists as a widget.
    void forEachItem(const std::function<void(Widget&, std::size_t)>& fn) const;
    /// Item widgets made so far (shown and spare); for tests and diagnostics.
    [[nodiscard]] std::size_t widgetCount() const noexcept { return m_slots.size(); }

protected:
    void postLayout() override;
    void scrollChanged() override;

private:
    struct Slot {
        Widget* widget = nullptr;
        std::size_t index = 0;
        bool used = false;   ///< showing an item (else spare and hidden)
        Rect placed;         ///< the geometry last written to its style
    };

    /// Makes, reuses, hides, binds and places item widgets for what is in view.
    void realize(bool rebindAll);
    [[nodiscard]] Rect cellRect(std::size_t index) const;
    [[nodiscard]] float rowStep() const noexcept { return m_itemHeight + m_gap; }

    MakeItem m_make;
    BindItem m_bind;
    std::size_t m_count = 0;
    float m_itemHeight = 24.0f;
    float m_itemWidth = 0.0f;
    float m_gap = 0.0f;
    int m_overscan = 2;

    std::deque<Slot> m_slots; ///< a deque: adding a slot never moves the others
    std::size_t m_first = 0, m_last = 0;
    std::size_t m_columns = 1;
    float m_cellWidth = 0.0f;
    float m_padLeft = 0.0f, m_padTop = 0.0f;
    float m_contentHeight = -1.0f; ///< the height last written to the content's style
    std::optional<std::size_t> m_scrollTo;
    bool m_realizing = false;
};

} // namespace knit::retained
