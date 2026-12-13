#pragma once

#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

#include "knit/retained/Widget.hpp"

namespace knit::retained {

/// Lays its children side by side (row) or stacked (column) with relative sizes; dragging the
/// gap between two children resizes them. Nest split views for editor-style layouts:
///     auto& split = root.add<SplitView>(SplitView::Axis::Row).setWeights({3, 1});
///     split.add<Widget>();   // gets 3/4
///     split.add<Widget>();   // gets 1/4
///
///     <SplitView axis="row" weights="3 1">
///         <Widget class="main"/>
///         <SplitView axis="column" ratio="0.4"> <Widget/> <Widget/> </SplitView>
///     </SplitView>
///
/// The gap is the CSS gap (`column-gap` in a row, `row-gap` in a column; the built-in theme
/// uses 4px): pressing there starts a resize, and the cursor shows it. Children are sized by
/// their weights (flex-grow, zero basis), never below minPaneSize(). Classes:
/// `.knit-split-view--row` / `.knit-split-view--column`.
class SplitView : public WidgetT<SplitView, Widget> {
public:
    enum class Axis : std::uint8_t { Row, Column };

    explicit SplitView(Axis axis = Axis::Row);
    [[nodiscard]] std::string_view typeName() const override { return "SplitView"; }

    SplitView& setAxis(Axis axis);
    [[nodiscard]] Axis axis() const noexcept { return m_axis; }

    /// Relative sizes, one per child (missing ones get the average; normalised to sum 1).
    /// Children added later get theirs at the next layout, so sizes settle one frame later.
    SplitView& setWeights(std::vector<float> weights);
    /// The normalised weights (sum 1), one per child once laid out.
    [[nodiscard]] const std::vector<float>& weights() const noexcept { return m_weights; }
    /// Two children: the first gets `ratio` of the space.
    SplitView& setRatio(float ratio) { return setWeights({ratio, 1.0f - ratio}); }

    /// Smallest size along the axis a child gets, from layout or a resize (logical pixels,
    /// default 40). Set as each child's min-width / min-height.
    SplitView& setMinPaneSize(float size) {
        m_minPaneSize = size;
        m_applied = false;
        applyWeights();
        return *this;
    }
    [[nodiscard]] float minPaneSize() const noexcept { return m_minPaneSize; }

    /// Called when the user finishes a resize, with the new weights (to save a layout).
    SplitView& onResize(std::function<void(const std::vector<float>&)> fn);
    /// The gap a document point is in (between child i and i + 1), or -1.
    [[nodiscard]] int gapAt(Vec2 point) const;

protected:
    void defaultAction(Event& e) override;
    void postLayout() override;

private:
    void applyWeights();
    [[nodiscard]] float along(Vec2 v) const noexcept { return m_axis == Axis::Row ? v.x : v.y; }
    [[nodiscard]] float sizeOf(const Widget& w) const noexcept {
        return m_axis == Axis::Row ? w.globalRect().width() : w.globalRect().height();
    }

    Axis m_axis = Axis::Row;
    std::vector<float> m_weights;
    float m_minPaneSize = 40.0f;
    bool m_applied = false; ///< m_weights are on the children's styles
    int m_dragGap = -1;
    float m_dragStart = 0.0f;                      ///< pointer position along the axis at press
    float m_dragFirst = 0.0f, m_dragSecond = 0.0f; ///< sizes of the two children at press
    float m_fixedFirst = 0.0f, m_fixedSecond = 0.0f; ///< their padding + border along the axis
    std::function<void(const std::vector<float>&)> m_onResize;
};

} // namespace knit::retained
