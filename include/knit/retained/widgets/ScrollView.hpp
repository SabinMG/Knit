#pragma once

#include <string_view>

#include "knit/retained/Widget.hpp"

namespace knit::retained {

/// Shows content taller than itself and scrolls it vertically: mouse wheel, or drag/click the
/// scroll bar. Children go into contentContainer() (markup does this by itself):
///     auto& list = root.add<ScrollView>().addClass("grow");
///     list.contentContainer().add<Label>("Item");
///
///     <ScrollView class="grow"> <Label text="Item" /> ... </ScrollView>
///
/// Parts: `.knit-scroll-view__viewport` (clips) > `.knit-scroll-view__content` (the children,
/// at their natural height), and `.knit-scroll-view__scrollbar` over the right edge. The bar's
/// thumb is drawn in its `color`; it is hidden and lets clicks through while nothing overflows.
/// Scrolling moves the content without relayout or repainting it.
class ScrollView : public WidgetT<ScrollView, Widget> {
public:
    ScrollView();

    [[nodiscard]] std::string_view typeName() const override { return "ScrollView"; }
    [[nodiscard]] Widget& contentContainer() override { return *m_content; }

    /// How far the content is scrolled up, in logical pixels: 0 … maxScrollOffset().
    [[nodiscard]] float scrollOffset() const noexcept { return m_offset; }
    /// Content height beyond the viewport (0 when everything fits). Valid after layout.
    [[nodiscard]] float maxScrollOffset() const;
    /// Scrolls (clamped to the range, rounded to whole device pixels).
    ScrollView& setScrollOffset(float offset);
    /// Scrolls the least amount that shows `descendant` (if it is inside this view).
    void scrollIntoView(const Widget& descendant);
    /// Logical pixels per wheel notch (default 40).
    ScrollView& setWheelStep(float pixels) { m_wheelStep = pixels; return *this; }

protected:
    void defaultAction(Event& e) override;
    void postLayout() override;
    /// Called whenever the offset changes (wheel, bar, code, or clamping after layout). For
    /// subclasses that show content depending on what is in view (VirtualList).
    virtual void scrollChanged() {}

    Widget* m_viewport = nullptr;
    Widget* m_content = nullptr;
    Widget* m_bar = nullptr;
    float m_offset = 0.0f;
    float m_wheelStep = 40.0f;

private:
    friend class ScrollBar;
};

} // namespace knit::retained
