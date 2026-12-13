// Knit::yoga: the LayoutEngine adapter over Yoga.
//
// Every widget laid out gets a Yoga node (in its LayoutData, so it is freed with the widget).
// A layout pass has three steps:
//   1. sync: for widgets marked layout-dirty, copy the computed style into the node and match
//      the node's children to the widget's. A clean widget has a clean subtree (dirty flags
//      reach the ancestors), so it is skipped whole. Yoga's style setters ignore unchanged
//      values, so only real changes dirty Yoga's caches.
//   2. YGNodeCalculateLayout on the root, at the viewport size.
//   3. read: copy every node's layout back with setLayout().
// Widgets with intrinsic content (hasMeasure) become Yoga leaves with a measure function that
// calls Widget::measureContent; Yoga's MeasureMode and Knit's mean the same.

#include "knit/retained/YogaLayout.hpp"

#include <cmath>
#include <limits>

#include <yoga/Yoga.h>

#include "knit/retained/Document.hpp"
#include "knit/retained/Widget.hpp"

namespace knit::retained {

namespace {

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();

/// The Yoga config, shared by the engine and every node made with it, so nodes that outlive
/// the engine (until the document drops them) never point at a freed config.
struct Shared {
    YGConfigRef config = YGConfigNew();
    UpdateStats* stats = nullptr; ///< set during layout(), for the measure callback
    Shared() = default;
    Shared(const Shared&) = delete;
    Shared& operator=(const Shared&) = delete;
    ~Shared() { YGConfigFree(config); }
};

struct YogaData final : LayoutData {
    std::shared_ptr<Shared> shared;
    YGNodeRef node = nullptr;
    Widget* widget = nullptr;

    YogaData() = default;
    YogaData(const YogaData&) = delete;
    YogaData& operator=(const YogaData&) = delete;
    ~YogaData() override {
        if (!node) return;
        // Removing it from its parent marks the parent dirty (YGNodeFree alone would unlink it
        // but leave the parent's cached layout in place).
        if (YGNodeRef owner = YGNodeGetOwner(node)) YGNodeRemoveChild(owner, node);
        YGNodeFree(node); // also detaches its children
    }
    void invalidate() override {
        // Content changed (text, image): Yoga's cached measurements are stale. Yoga only allows
        // this on measured leaves; other nodes are dirtied by their style setters and children.
        if (node && YGNodeHasMeasureFunc(node)) YGNodeMarkDirty(node);
    }
};

MeasureMode toKnit(YGMeasureMode m) {
    switch (m) {
    case YGMeasureModeExactly: return MeasureMode::Exactly;
    case YGMeasureModeAtMost: return MeasureMode::AtMost;
    default: return MeasureMode::Undefined;
    }
}

YGSize measure(YGNodeConstRef node, float width, YGMeasureMode widthMode, float height, YGMeasureMode heightMode) {
    auto* d = static_cast<YogaData*>(YGNodeGetContext(node));
    if (d->shared->stats) ++d->shared->stats->measures;
    // Yoga passes content-box sizes, as measureContent expects; NaN when undefined.
    const Vec2 size = d->widget->measureContent(widthMode == YGMeasureModeUndefined ? kNaN : width, toKnit(widthMode),
                                                heightMode == YGMeasureModeUndefined ? kNaN : height, toKnit(heightMode));
    return {size.x, size.y};
}

YGFlexDirection toYoga(FlexDirection d) {
    switch (d) {
    case FlexDirection::Row: return YGFlexDirectionRow;
    case FlexDirection::RowReverse: return YGFlexDirectionRowReverse;
    case FlexDirection::ColumnReverse: return YGFlexDirectionColumnReverse;
    default: return YGFlexDirectionColumn;
    }
}

YGJustify toYoga(Justify j) {
    switch (j) {
    case Justify::FlexEnd: return YGJustifyFlexEnd;
    case Justify::Center: return YGJustifyCenter;
    case Justify::SpaceBetween: return YGJustifySpaceBetween;
    case Justify::SpaceAround: return YGJustifySpaceAround;
    case Justify::SpaceEvenly: return YGJustifySpaceEvenly;
    default: return YGJustifyFlexStart;
    }
}

YGAlign toYoga(Align a) {
    switch (a) {
    case Align::FlexStart: return YGAlignFlexStart;
    case Align::FlexEnd: return YGAlignFlexEnd;
    case Align::Center: return YGAlignCenter;
    case Align::Stretch: return YGAlignStretch;
    default: return YGAlignAuto;
    }
}

// Each Length-valued property, mapped to Yoga's point / percent / auto setters. `none` (max
// sizes) and `auto` where Yoga has no auto (min sizes, padding) both mean "unset".
template <class Point, class Percent, class Auto>
void setLength(const Length& l, Point point, Percent percent, Auto autoValue) {
    switch (l.unit) {
    case Length::Unit::Px: point(l.value); break;
    case Length::Unit::Percent: percent(l.value); break;
    default: autoValue(); break;
    }
}

void applyStyle(YGNodeRef n, const ComputedStyle& s) {
    setLength(s.width, [n](float v) { YGNodeStyleSetWidth(n, v); }, [n](float v) { YGNodeStyleSetWidthPercent(n, v); },
              [n] { YGNodeStyleSetWidthAuto(n); });
    setLength(s.height, [n](float v) { YGNodeStyleSetHeight(n, v); }, [n](float v) { YGNodeStyleSetHeightPercent(n, v); },
              [n] { YGNodeStyleSetHeightAuto(n); });
    setLength(s.minWidth, [n](float v) { YGNodeStyleSetMinWidth(n, v); }, [n](float v) { YGNodeStyleSetMinWidthPercent(n, v); },
              [n] { YGNodeStyleSetMinWidth(n, YGUndefined); });
    setLength(s.minHeight, [n](float v) { YGNodeStyleSetMinHeight(n, v); }, [n](float v) { YGNodeStyleSetMinHeightPercent(n, v); },
              [n] { YGNodeStyleSetMinHeight(n, YGUndefined); });
    setLength(s.maxWidth, [n](float v) { YGNodeStyleSetMaxWidth(n, v); }, [n](float v) { YGNodeStyleSetMaxWidthPercent(n, v); },
              [n] { YGNodeStyleSetMaxWidth(n, YGUndefined); });
    setLength(s.maxHeight, [n](float v) { YGNodeStyleSetMaxHeight(n, v); }, [n](float v) { YGNodeStyleSetMaxHeightPercent(n, v); },
              [n] { YGNodeStyleSetMaxHeight(n, YGUndefined); });
    setLength(s.flexBasis, [n](float v) { YGNodeStyleSetFlexBasis(n, v); }, [n](float v) { YGNodeStyleSetFlexBasisPercent(n, v); },
              [n] { YGNodeStyleSetFlexBasisAuto(n); });

    YGNodeStyleSetFlexDirection(n, toYoga(s.flexDirection));
    YGNodeStyleSetJustifyContent(n, toYoga(s.justifyContent));
    YGNodeStyleSetAlignItems(n, toYoga(s.alignItems));
    YGNodeStyleSetAlignSelf(n, toYoga(s.alignSelf));
    YGNodeStyleSetFlexGrow(n, s.flexGrow);
    YGNodeStyleSetFlexShrink(n, s.flexShrink);
    YGNodeStyleSetGap(n, YGGutterRow, s.rowGap);
    YGNodeStyleSetGap(n, YGGutterColumn, s.columnGap);
    YGNodeStyleSetPositionType(n, s.position == Position::Absolute ? YGPositionTypeAbsolute : YGPositionTypeRelative);
    YGNodeStyleSetDisplay(n, s.display == Display::None ? YGDisplayNone : YGDisplayFlex);
    YGNodeStyleSetBoxSizing(n, YGBoxSizingBorderBox);

    struct EdgeLengths {
        YGEdge edge;
        const Length& position;
        const Length& margin;
        const Length& padding;
        float border;
    };
    const EdgeLengths edges[] = {
        {YGEdgeLeft, s.left, s.marginLeft, s.paddingLeft, s.borderLeftWidth},
        {YGEdgeTop, s.top, s.marginTop, s.paddingTop, s.borderTopWidth},
        {YGEdgeRight, s.right, s.marginRight, s.paddingRight, s.borderRightWidth},
        {YGEdgeBottom, s.bottom, s.marginBottom, s.paddingBottom, s.borderBottomWidth},
    };
    const bool absolute = s.position == Position::Absolute;
    for (const EdgeLengths& e : edges) {
        const YGEdge edge = e.edge;
        // Insets place absolute boxes. Relative offsets are applied after layout instead (see
        // relativeOffset): Yoga reads them from the flex-start edge, so in reversed directions
        // `top` would move a box down rather than up.
        if (absolute)
            setLength(e.position, [n, edge](float v) { YGNodeStyleSetPosition(n, edge, v); },
                      [n, edge](float v) { YGNodeStyleSetPositionPercent(n, edge, v); }, [n, edge] { YGNodeStyleSetPositionAuto(n, edge); });
        else
            YGNodeStyleSetPositionAuto(n, edge);
        setLength(e.margin, [n, edge](float v) { YGNodeStyleSetMargin(n, edge, v); },
                  [n, edge](float v) { YGNodeStyleSetMarginPercent(n, edge, v); }, [n, edge] { YGNodeStyleSetMarginAuto(n, edge); });
        setLength(e.padding, [n, edge](float v) { YGNodeStyleSetPadding(n, edge, v); },
                  [n, edge](float v) { YGNodeStyleSetPaddingPercent(n, edge, v); }, [n, edge] { YGNodeStyleSetPadding(n, edge, 0.0f); });
        YGNodeStyleSetBorder(n, edge, e.border);
    }
}

/// A relative box's offset, as CSS has it: left/top win over right/bottom, percentages are
/// of the parent's content box.
Vec2 relativeOffset(const ComputedStyle& s, Vec2 parentInner) {
    if (s.position != Position::Relative) return {};
    const float l = s.left.resolve(parentInner.x), r = s.right.resolve(parentInner.x);
    const float t = s.top.resolve(parentInner.y), b = s.bottom.resolve(parentInner.y);
    return {!std::isnan(l) ? l : !std::isnan(r) ? -r : 0.0f, !std::isnan(t) ? t : !std::isnan(b) ? -b : 0.0f};
}

/// The node's content box size, from its layout.
Vec2 innerSize(YGNodeRef n) {
    return {YGNodeLayoutGetWidth(n) - YGNodeLayoutGetPadding(n, YGEdgeLeft) - YGNodeLayoutGetPadding(n, YGEdgeRight) -
                YGNodeLayoutGetBorder(n, YGEdgeLeft) - YGNodeLayoutGetBorder(n, YGEdgeRight),
            YGNodeLayoutGetHeight(n) - YGNodeLayoutGetPadding(n, YGEdgeTop) - YGNodeLayoutGetPadding(n, YGEdgeBottom) -
                YGNodeLayoutGetBorder(n, YGEdgeTop) - YGNodeLayoutGetBorder(n, YGEdgeBottom)};
}

} // namespace

class YogaLayoutEngine final : public LayoutEngine {
public:
    explicit YogaLayoutEngine(const YogaLayoutOptions& options) : m_shared(std::make_shared<Shared>()) {
        YGConfigSetPointScaleFactor(m_shared->config, options.pointScaleFactor);
        YGConfigSetErrata(m_shared->config, YGErrataNone); // follow the CSS spec, not legacy quirks
    }

    void layout(Widget& root, Vec2 viewport, UpdateStats& stats) override {
        m_shared->stats = &stats;
        // The root fills the viewport exactly, whatever its own style says (as with the
        // built-in engine).
        ComputedStyle rootStyle = root.computedStyle();
        rootStyle.width = Length::px(viewport.x);
        rootStyle.height = Length::px(viewport.y);
        rootStyle.position = Position::Relative;
        rootStyle.marginLeft = rootStyle.marginTop = rootStyle.marginRight = rootStyle.marginBottom = Length::px(0);
        rootStyle.left = rootStyle.top = rootStyle.right = rootStyle.bottom = Length::autoLength();
        rootStyle.minWidth = rootStyle.minHeight = Length::autoLength();
        rootStyle.maxWidth = rootStyle.maxHeight = Length::none();
        rootStyle.display = Display::Flex;
        YogaData& d = sync(root, &rootStyle);
        YGNodeCalculateLayout(d.node, viewport.x, viewport.y, YGDirectionLTR);
        read(root, {}, stats); // the root has no offset (its style was overridden above)
        setLayout(root, Rect::xywh(0, 0, viewport.x, viewport.y));
        m_shared->stats = nullptr;
    }

private:
    /// The widget's node, made on first use.
    YogaData& nodeFor(Widget& w, bool& created) {
        YogaData& d = data<YogaData>(w);
        created = d.node == nullptr;
        if (created) {
            d.shared = m_shared;
            d.widget = &w;
            d.node = YGNodeNewWithConfig(m_shared->config);
            YGNodeSetContext(d.node, &d);
            if (w.hasMeasure()) YGNodeSetMeasureFunc(d.node, measure);
        }
        return d;
    }

    /// Brings the node of `w` (and of its dirty descendants) up to date. Returns its data.
    /// `rootStyle` replaces the computed style for the root (and makes it always synced).
    YogaData& sync(Widget& w, const ComputedStyle* rootStyle = nullptr) {
        bool created = false;
        YogaData& d = nodeFor(w, created);
        if (!rootStyle && !created && !w.layoutDirty()) return d; // clean: so is everything below
        applyStyle(d.node, rootStyle ? *rootStyle : w.computedStyle());
        if (w.hasMeasure()) {
            // A leaf for Yoga (measured widgets can't have Yoga children). Content changes
            // arrive through invalidate(); marking here too covers anything that didn't.
            if (w.layoutDirty() && !created) YGNodeMarkDirty(d.node);
            return d;
        }
        const std::size_t count = w.childCount();
        bool same = YGNodeGetChildCount(d.node) == count;
        for (std::size_t i = 0; i < count; ++i) {
            YGNodeRef child = sync(w.child(i)).node;
            same = same && YGNodeGetChild(d.node, i) == child;
        }
        if (!same) {
            YGNodeRemoveAllChildren(d.node);
            for (std::size_t i = 0; i < count; ++i) {
                YGNodeRef child = data<YogaData>(w.child(i)).node;
                if (YGNodeRef owner = YGNodeGetOwner(child)) YGNodeRemoveChild(owner, child); // moved here from elsewhere
                YGNodeInsertChild(d.node, child, i);
            }
        }
        return d;
    }

    /// Copies Yoga's results back. Positions are relative to the parent's border box in both.
    /// Yoga flags the nodes it laid out; an unflagged node and everything below it kept its
    /// layout, so that subtree is skipped.
    static void read(Widget& w, Vec2 parentInner, UpdateStats& stats) {
        YogaData& d = data<YogaData>(w);
        if (!YGNodeGetHasNewLayout(d.node)) return;
        ++stats.layoutsComputed;
        YGNodeSetHasNewLayout(d.node, false);
        const Vec2 offset = relativeOffset(w.computedStyle(), parentInner);
        setLayout(w, Rect::xywh(YGNodeLayoutGetLeft(d.node) + offset.x, YGNodeLayoutGetTop(d.node) + offset.y, YGNodeLayoutGetWidth(d.node),
                                YGNodeLayoutGetHeight(d.node)));
        markLayoutClean(w);
        if (w.hasMeasure()) return; // its children (if any) aren't laid out, as with the built-in engine
        const Vec2 inner = innerSize(d.node);
        for (std::size_t i = 0; i < w.childCount(); ++i) read(w.child(i), inner, stats);
    }

    std::shared_ptr<Shared> m_shared;
};

std::unique_ptr<LayoutEngine> makeYogaLayoutEngine(YogaLayoutOptions options) {
    return std::make_unique<YogaLayoutEngine>(options);
}

} // namespace knit::retained
