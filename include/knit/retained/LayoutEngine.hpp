#pragma once

#include <memory>

#include "knit/Math.hpp"
#include "knit/retained/Widget.hpp"

namespace knit::retained {

struct UpdateStats;

/// Per-element state a layout engine keeps (caches, or a Yoga node). Owned by the element, so
/// it is destroyed with it; engines derive from this and fetch it with LayoutEngine::data<T>().
struct LayoutData {
    virtual ~LayoutData() = default;
    /// Called when the element's layout is marked dirty (style, text or children changed):
    /// drop cached measurements (a Yoga adapter would call YGNodeMarkDirty here).
    virtual void invalidate() {}
};

/// The layout layer: turns computed styles into a layout rect for every element.
///
/// Knit ships FlexLayoutEngine (its own flexbox subset) as the default. Another engine,
/// e.g. an adapter over Yoga, plugs in with Document::setLayoutEngine() and nothing else in the
/// library changes. An engine:
///   - reads the tree (Widget::child/childCount), Widget::computedStyle(), and for elements
///     with hasMeasure() calls Widget::measureContent() (MeasureMode matches Yoga's);
///   - writes each element's border box relative to its parent with setLayout();
///   - may skip elements that are not layoutDirty() and calls markLayoutClean() on the ones it
///     has laid out (the document resets the flags it set);
///   - keeps per-element state in data<T>(), not in side tables.
/// Changes to the tree, styles and content all arrive as layoutDirty flags (on the element and
/// its ancestors) plus LayoutData::invalidate(), so an engine needs no other notifications.
class LayoutEngine {
public:
    virtual ~LayoutEngine() = default;

    /// Lays out `root` to fill `viewport` exactly.
    virtual void layout(Widget& root, Vec2 viewport, UpdateStats& stats) = 0;

protected:
    static void setLayout(Widget& e, const Rect& rect) { e.m_layout = rect; }
    static void markLayoutClean(Widget& e) { e.m_layoutDirty = false; }
    /// The element's engine state of type T, created on first use.
    template <class T>
    static T& data(Widget& e) {
        if (!e.m_layoutData) e.m_layoutData = std::make_unique<T>();
        return static_cast<T&>(*e.m_layoutData);
    }
};

/// The built-in engine: a single-line subset of CSS Flexbox
/// (see src/FlexLayout.cpp for what is and isn't supported).
[[nodiscard]] std::unique_ptr<LayoutEngine> makeFlexLayoutEngine();

} // namespace knit::retained
