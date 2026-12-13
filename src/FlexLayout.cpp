// FlexLayoutEngine, the default LayoutEngine: a single-line subset of CSS Flexbox.
//
// Sizes are border-box (width includes padding and border, as in Yoga). Each element is laid
// out by `layoutNode`, which either measures (returns the size for some constraints) or
// performs (also places the children and recurses). Measuring is cached per element, and a
// clean element laid out again at the same size skips its whole subtree.
//
// Supported: flex-direction (+ reverse), justify-content, align-items/self (incl. stretch),
// flex-grow/shrink/basis, min/max sizes, row-gap/column-gap, margins, padding, borders,
// percentages, position: relative offsets and absolute, display: none.
// Not yet: flex-wrap, auto margins, align-content, aspect ratio, baseline alignment.

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include "knit/retained/Document.hpp"
#include "knit/retained/Widget.hpp"
#include "knit/retained/LayoutEngine.hpp"

namespace knit::retained {

namespace {

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
constexpr float kInf = std::numeric_limits<float>::infinity();

bool defined(float v) { return !std::isnan(v); }
/// A max size that limits anything: maxOf() gives infinity for `none`, which is "defined" but
/// must not turn an unconstrained measurement into "at most infinity" (percentages of it would
/// be infinite too).
bool limits(float max) { return std::isfinite(max); }
float orZero(float v) { return defined(v) ? v : 0.0f; }

struct Edges {
    float left = 0, top = 0, right = 0, bottom = 0;
    [[nodiscard]] float horizontal() const { return left + right; }
    [[nodiscard]] float vertical() const { return top + bottom; }
};

/// Padding + border, with percentages resolved against the containing block's width (CSS).
Edges paddingBorder(const ComputedStyle& s, float containingWidth) {
    return {orZero(s.paddingLeft.resolve(containingWidth)) + s.borderLeftWidth,
            orZero(s.paddingTop.resolve(containingWidth)) + s.borderTopWidth,
            orZero(s.paddingRight.resolve(containingWidth)) + s.borderRightWidth,
            orZero(s.paddingBottom.resolve(containingWidth)) + s.borderBottomWidth};
}

Edges margins(const ComputedStyle& s, float containingWidth) {
    return {orZero(s.marginLeft.resolve(containingWidth)), orZero(s.marginTop.resolve(containingWidth)),
            orZero(s.marginRight.resolve(containingWidth)), orZero(s.marginBottom.resolve(containingWidth))};
}

float minOf(const Length& l, float base) { return orZero(l.resolve(base)); }
float maxOf(const Length& l, float base) {
    const float v = l.resolve(base);
    return defined(v) ? v : kInf;
}

float clampSize(float v, float lo, float hi) { return std::max(lo, std::min(v, hi)); }

bool isRow(FlexDirection d) { return d == FlexDirection::Row || d == FlexDirection::RowReverse; }
bool isReverse(FlexDirection d) { return d == FlexDirection::RowReverse || d == FlexDirection::ColumnReverse; }

bool inFlow(const Widget& e) {
    const ComputedStyle& s = e.computedStyle();
    return s.display != Display::None && s.position != Position::Absolute;
}

/// Per-element state: a few recent measure results and the size of the last full layout.
struct FlexData final : LayoutData {
    struct Entry {
        float width, height;
        MeasureMode widthMode, heightMode;
        Vec2 result;
    };
    static constexpr std::size_t kSize = 8;
    Entry cache[kSize]{};
    std::uint8_t count = 0;
    std::uint8_t next = 0;
    float lastWidth = -1.0f;
    float lastHeight = -1.0f;

    void invalidate() override {
        count = 0;
        next = 0; // entries are found in [0, count): new ones must start at 0 again
        lastWidth = lastHeight = -1.0f;
    }
};

} // namespace

class FlexLayoutEngine final : public LayoutEngine {
public:
    void layout(Widget& root, Vec2 viewport, UpdateStats& stats) override {
        m_stats = &stats;
        layoutNode(root, viewport.x, MeasureMode::Exactly, viewport.y, MeasureMode::Exactly, viewport.x, true);
        m_stats = nullptr;
    }

private:
    struct Item {
        Widget* e;
        Edges margin;
        float marginMain, marginCross;
        float minMain, maxMain, minCross, maxCross;
        float padBorderMain, padBorderCross;
        float basis;   ///< flex base size (border box)
        float target;  ///< resolved main size
        float cross;   ///< resolved cross size
        Align align;
        bool frozen;
    };

    /// Returns the border-box size of `e` for the given constraints. With `perform`, the
    /// constraints must be Exactly on both axes and the subtree is laid out.
    Vec2 layoutNode(Widget& e, float w, MeasureMode wm, float h, MeasureMode hm, float containingW, bool perform) {
        FlexData& d = data<FlexData>(e);
        if (perform) {
            if (!e.layoutDirty() && d.lastWidth == w && d.lastHeight == h) return {w, h};
        } else {
            for (std::uint8_t i = 0; i < d.count; ++i) {
                const auto& m = d.cache[i];
                if (m.widthMode == wm && m.heightMode == hm && sameConstraint(m.width, w, wm) && sameConstraint(m.height, h, hm))
                    return m.result;
            }
            ++m_stats->measures;
        }

        const Vec2 size = e.hasMeasure() ? measureLeaf(e, w, wm, h, hm, containingW)
                                         : layoutFlex(e, w, wm, h, hm, containingW, perform);
        if (perform) {
            ++m_stats->layoutsComputed;
            markLayoutClean(e);
            d.lastWidth = w;
            d.lastHeight = h;
        } else {
            d.cache[d.next] = {w, h, wm, hm, size};
            d.next = static_cast<std::uint8_t>((d.next + 1) % FlexData::kSize);
            d.count = static_cast<std::uint8_t>(std::min<std::size_t>(d.count + 1u, FlexData::kSize));
        }
        return size;
    }

    static bool sameConstraint(float a, float b, MeasureMode mode) {
        return mode == MeasureMode::Undefined || a == b;
    }

    static Vec2 measureLeaf(Widget& e, float w, MeasureMode wm, float h, MeasureMode hm, float containingW) {
        const Edges pb = paddingBorder(e.computedStyle(), containingW);
        const float innerW = wm == MeasureMode::Undefined ? kNaN : std::max(0.0f, w - pb.horizontal());
        const float innerH = hm == MeasureMode::Undefined ? kNaN : std::max(0.0f, h - pb.vertical());
        const Vec2 content = e.measureContent(innerW, wm, innerH, hm);
        auto fit = [](float natural, float avail, MeasureMode mode) {
            if (mode == MeasureMode::Exactly) return avail;
            if (mode == MeasureMode::AtMost) return std::min(natural, avail);
            return natural;
        };
        return {fit(content.x + pb.horizontal(), w, wm), fit(content.y + pb.vertical(), h, hm)};
    }

    Vec2 layoutFlex(Widget& e, float w, MeasureMode wm, float h, MeasureMode hm, float containingW, bool perform) {
        const ComputedStyle& s = e.computedStyle();
        const Edges pb = paddingBorder(s, containingW);
        const bool row = isRow(s.flexDirection);

        const float innerW = wm == MeasureMode::Undefined ? kNaN : std::max(0.0f, w - pb.horizontal());
        const float innerH = hm == MeasureMode::Undefined ? kNaN : std::max(0.0f, h - pb.vertical());
        const float innerMain = row ? innerW : innerH;
        const float innerCross = row ? innerH : innerW;
        const MeasureMode mainMode = row ? wm : hm;
        const MeasureMode crossMode = row ? hm : wm;
        const float gap = row ? s.columnGap : s.rowGap;

        // ---- 1. Flex base sizes ----------------------------------------------------------
        std::vector<Item> items;
        items.reserve(e.childCount());
        for (std::size_t ci = 0; ci < e.childCount(); ++ci) {
            Widget& c = e.child(ci);
            if (!inFlow(c)) continue;
            const ComputedStyle& cs = c.computedStyle();
            Item it{};
            it.e = &c;
            it.margin = margins(cs, innerW);
            it.marginMain = row ? it.margin.horizontal() : it.margin.vertical();
            it.marginCross = row ? it.margin.vertical() : it.margin.horizontal();
            const Edges cpb = paddingBorder(cs, innerW);
            it.padBorderMain = row ? cpb.horizontal() : cpb.vertical();
            it.padBorderCross = row ? cpb.vertical() : cpb.horizontal();
            it.minMain = std::max(it.padBorderMain, minOf(row ? cs.minWidth : cs.minHeight, innerMain));
            it.maxMain = maxOf(row ? cs.maxWidth : cs.maxHeight, innerMain);
            it.minCross = std::max(it.padBorderCross, minOf(row ? cs.minHeight : cs.minWidth, innerCross));
            it.maxCross = maxOf(row ? cs.maxHeight : cs.maxWidth, innerCross);
            it.align = cs.alignSelf == Align::Auto ? s.alignItems : cs.alignSelf;

            float basis = cs.flexBasis.resolve(innerMain);
            if (!defined(basis)) basis = (row ? cs.width : cs.height).resolve(innerMain);
            if (!defined(basis)) {
                // Content size: measure with no main constraint, and the cross constraint the
                // item will get (so wrapped text in a column measures at the right width).
                float crossC = kNaN;
                MeasureMode crossM = MeasureMode::Undefined;
                const float crossStyle = (row ? cs.height : cs.width).resolve(innerCross);
                if (defined(crossStyle)) {
                    crossC = clampSize(crossStyle, it.minCross, it.maxCross);
                    crossM = MeasureMode::Exactly;
                } else if (crossMode != MeasureMode::Undefined) {
                    crossC = std::max(0.0f, innerCross - it.marginCross);
                    crossM = (it.align == Align::Stretch && crossMode == MeasureMode::Exactly) ? MeasureMode::Exactly
                                                                                                : MeasureMode::AtMost;
                    // A max-width/height of its own limits it further (wrapped text wraps there).
                    if (limits(it.maxCross) && it.maxCross < crossC) crossC = it.maxCross;
                } else if (limits(it.maxCross)) {
                    crossC = it.maxCross;
                    crossM = MeasureMode::AtMost;
                }
                const Vec2 m = row ? layoutNode(c, kNaN, MeasureMode::Undefined, crossC, crossM, innerW, false)
                                   : layoutNode(c, crossC, crossM, kNaN, MeasureMode::Undefined, innerW, false);
                basis = row ? m.x : m.y;
            }
            it.basis = std::max(basis, it.padBorderMain);
            it.target = clampSize(it.basis, it.minMain, it.maxMain);
            items.push_back(it);
        }

        const float gaps = items.size() > 1 ? gap * static_cast<float>(items.size() - 1) : 0.0f;
        float sumHypo = gaps;
        for (const Item& it : items) sumHypo += it.target + it.marginMain;

        // ---- 2. Container main size --------------------------------------------------------
        float mainSize; // inner (content-box) main size
        if (mainMode == MeasureMode::Exactly) mainSize = innerMain;
        else if (mainMode == MeasureMode::AtMost) mainSize = std::min(sumHypo, innerMain);
        else mainSize = sumHypo;

        // ---- 3. Resolve flexible lengths (CSS Flexbox §9.7) ---------------------------------
        resolveFlexible(items, mainSize - gaps, sumHypo - gaps);

        // ---- 4. Cross sizes -------------------------------------------------------------
        for (Item& it : items) {
            const ComputedStyle& cs = it.e->computedStyle();
            const float crossStyle = (row ? cs.height : cs.width).resolve(innerCross);
            if (defined(crossStyle)) {
                it.cross = clampSize(crossStyle, it.minCross, it.maxCross);
            } else if (it.align == Align::Stretch && crossMode == MeasureMode::Exactly) {
                it.cross = clampSize(innerCross - it.marginCross, it.minCross, it.maxCross);
            } else {
                float avail = crossMode == MeasureMode::Undefined ? kNaN : std::max(0.0f, innerCross - it.marginCross);
                if (limits(it.maxCross) && !(avail <= it.maxCross)) avail = it.maxCross; // NaN compares false
                const MeasureMode am = defined(avail) ? MeasureMode::AtMost : MeasureMode::Undefined;
                const Vec2 m = row ? layoutNode(*it.e, it.target, MeasureMode::Exactly, avail, am, innerW, false)
                                   : layoutNode(*it.e, avail, am, it.target, MeasureMode::Exactly, innerW, false);
                it.cross = clampSize(row ? m.y : m.x, it.minCross, it.maxCross);
            }
        }

        float crossSize; // inner cross size
        if (crossMode == MeasureMode::Exactly) {
            crossSize = innerCross;
        } else {
            float line = 0.0f;
            for (const Item& it : items) line = std::max(line, it.cross + it.marginCross);
            crossSize = crossMode == MeasureMode::AtMost ? std::min(line, innerCross) : line;
            // Stretched items fill the line once its size is known.
            for (Item& it : items) {
                const ComputedStyle& cs = it.e->computedStyle();
                if (it.align == Align::Stretch && !defined((row ? cs.height : cs.width).resolve(innerCross)))
                    it.cross = clampSize(crossSize - it.marginCross, it.minCross, it.maxCross);
            }
        }

        const float outerW = wm == MeasureMode::Exactly ? w : (row ? mainSize : crossSize) + pb.horizontal();
        const float outerH = hm == MeasureMode::Exactly ? h : (row ? crossSize : mainSize) + pb.vertical();
        if (!perform) return {outerW, outerH};

        // ---- 5. Place in-flow children ----------------------------------------------------
        float used = gaps;
        for (const Item& it : items) used += it.target + it.marginMain;
        const float free = mainSize - used;
        const auto n = static_cast<float>(items.size());
        float lead = 0.0f, between = gap;
        switch (s.justifyContent) {
        case Justify::FlexStart: break;
        case Justify::FlexEnd: lead = free; break;
        case Justify::Center: lead = free * 0.5f; break;
        case Justify::SpaceBetween:
            if (free > 0 && items.size() > 1) between += free / (n - 1);
            break;
        case Justify::SpaceAround:
            if (free > 0 && !items.empty()) { lead = free / n * 0.5f; between += free / n; }
            break;
        case Justify::SpaceEvenly:
            if (free > 0 && !items.empty()) { lead = free / (n + 1); between += free / (n + 1); }
            break;
        }

        const bool reverse = isReverse(s.flexDirection);
        const float mainStart = row ? pb.left : pb.top;
        const float crossStart = row ? pb.top : pb.left;
        float cursor = lead;
        for (Item& it : items) {
            const float mStart = row ? it.margin.left : it.margin.top;
            const float mEnd = row ? it.margin.right : it.margin.bottom;
            const float cStart = row ? it.margin.top : it.margin.left;
            const float cEnd = row ? it.margin.bottom : it.margin.right;

            float mainPos = reverse ? mainSize - cursor - mEnd - it.target : cursor + mStart;
            cursor += it.target + it.marginMain + between;

            float crossPos = cStart;
            switch (it.align) {
            case Align::FlexEnd: crossPos = crossSize - cEnd - it.cross; break;
            case Align::Center: crossPos = cStart + (crossSize - it.marginCross - it.cross) * 0.5f; break;
            default: break;
            }

            const float x = (row ? mainPos : crossPos) + (row ? mainStart : crossStart);
            const float y = (row ? crossPos : mainPos) + (row ? crossStart : mainStart);
            const float cw = row ? it.target : it.cross;
            const float ch = row ? it.cross : it.target;
            const Vec2 offset = relativeOffset(it.e->computedStyle(), innerW, innerH);
            setLayout(*it.e, Rect::xywh(x + offset.x, y + offset.y, cw, ch));
            layoutNode(*it.e, cw, MeasureMode::Exactly, ch, MeasureMode::Exactly, innerW, true);
        }

        // ---- 6. Absolute and hidden children ---------------------------------------------
        for (std::size_t ci = 0; ci < e.childCount(); ++ci) {
            Widget& c = e.child(ci);
            const ComputedStyle& cs = c.computedStyle();
            if (cs.display == Display::None) {
                setLayout(c, Rect::xywh(0, 0, 0, 0));
                clearLayout(c);
            } else if (cs.position == Position::Absolute) {
                placeAbsolute(c, s, outerW, outerH, pb);
            }
        }
        return {outerW, outerH};
    }

    static void resolveFlexible(std::vector<Item>& items, float available, float sumHypo) {
        if (items.empty()) return;
        const bool growing = sumHypo < available;
        for (Item& it : items) {
            const ComputedStyle& cs = it.e->computedStyle();
            const float factor = growing ? cs.flexGrow : cs.flexShrink;
            it.frozen = factor <= 0.0f || (growing ? it.basis > it.target : it.basis < it.target);
        }
        for (int guard = 0; guard < 32; ++guard) {
            float remaining = available;
            float factors = 0.0f;
            for (const Item& it : items) {
                const ComputedStyle& cs = it.e->computedStyle();
                remaining -= (it.frozen ? it.target : it.basis) + it.marginMain;
                if (!it.frozen) factors += growing ? cs.flexGrow : cs.flexShrink * it.basis;
            }
            if (factors <= 0.0f) break;

            float violation = 0.0f;
            for (Item& it : items) {
                if (it.frozen) continue;
                const ComputedStyle& cs = it.e->computedStyle();
                const float share = growing ? cs.flexGrow / factors : cs.flexShrink * it.basis / factors;
                const float unclamped = it.basis + remaining * share;
                it.target = clampSize(unclamped, it.minMain, it.maxMain);
                violation += it.target - unclamped;
            }
            bool any = false;
            for (Item& it : items) {
                if (it.frozen) continue;
                const ComputedStyle& cs = it.e->computedStyle();
                const float share = growing ? cs.flexGrow / factors : cs.flexShrink * it.basis / factors;
                const float unclamped = it.basis + remaining * share;
                const bool minHit = it.target > unclamped;
                const bool maxHit = it.target < unclamped;
                if (violation == 0.0f || (violation > 0.0f && minHit) || (violation < 0.0f && maxHit)) {
                    it.frozen = true;
                    any = true;
                }
            }
            if (violation == 0.0f || !any) break;
        }
    }

    static Vec2 relativeOffset(const ComputedStyle& cs, float baseW, float baseH) {
        if (cs.position != Position::Relative) return {};
        Vec2 o;
        const float l = cs.left.resolve(baseW), r = cs.right.resolve(baseW);
        const float t = cs.top.resolve(baseH), b = cs.bottom.resolve(baseH);
        o.x = defined(l) ? l : defined(r) ? -r : 0.0f;
        o.y = defined(t) ? t : defined(b) ? -b : 0.0f;
        return o;
    }

    /// Absolute children are placed in the parent's padding box.
    void placeAbsolute(Widget& c, const ComputedStyle& parent, float outerW, float outerH, const Edges& parentPb) {
        const ComputedStyle& cs = c.computedStyle();
        const float boxX = parent.borderLeftWidth, boxY = parent.borderTopWidth;
        const float boxW = std::max(0.0f, outerW - parent.borderLeftWidth - parent.borderRightWidth);
        const float boxH = std::max(0.0f, outerH - parent.borderTopWidth - parent.borderBottomWidth);
        const Edges m = margins(cs, boxW);
        const Edges cpb = paddingBorder(cs, boxW);
        const float l = cs.left.resolve(boxW), r = cs.right.resolve(boxW);
        const float t = cs.top.resolve(boxH), b = cs.bottom.resolve(boxH);

        float cw = cs.width.resolve(boxW);
        float ch = cs.height.resolve(boxH);
        if (!defined(cw) && defined(l) && defined(r)) cw = boxW - l - r - m.horizontal();
        if (!defined(ch) && defined(t) && defined(b)) ch = boxH - t - b - m.vertical();
        if (!defined(cw) || !defined(ch)) {
            const Vec2 sz = layoutNode(c, defined(cw) ? cw : boxW, defined(cw) ? MeasureMode::Exactly : MeasureMode::AtMost,
                                       defined(ch) ? ch : boxH, defined(ch) ? MeasureMode::Exactly : MeasureMode::AtMost, boxW, false);
            if (!defined(cw)) cw = sz.x;
            if (!defined(ch)) ch = sz.y;
        }
        cw = clampSize(cw, std::max(cpb.horizontal(), minOf(cs.minWidth, boxW)), maxOf(cs.maxWidth, boxW));
        ch = clampSize(ch, std::max(cpb.vertical(), minOf(cs.minHeight, boxH)), maxOf(cs.maxHeight, boxH));

        const float x = defined(l) ? boxX + l + m.left
                        : defined(r) ? boxX + boxW - r - m.right - cw
                                     : parentPb.left + m.left;
        const float y = defined(t) ? boxY + t + m.top
                        : defined(b) ? boxY + boxH - b - m.bottom - ch
                                     : parentPb.top + m.top;
        setLayout(c, Rect::xywh(x, y, cw, ch));
        layoutNode(c, cw, MeasureMode::Exactly, ch, MeasureMode::Exactly, boxW, true);
    }

    static void clearLayout(Widget& e) {
        markLayoutClean(e);
        data<FlexData>(e).invalidate(); // lay out again when shown
        for (std::size_t i = 0; i < e.childCount(); ++i) {
            setLayout(e.child(i), Rect::xywh(0, 0, 0, 0));
            clearLayout(e.child(i));
        }
    }

    UpdateStats* m_stats = nullptr;
};

std::unique_ptr<LayoutEngine> makeFlexLayoutEngine() { return std::make_unique<FlexLayoutEngine>(); }

} // namespace knit::retained
