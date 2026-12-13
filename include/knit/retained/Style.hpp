#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "knit/Math.hpp"

namespace knit::retained {

/// A length in a style: auto, pixels, a percentage of the parent's size, or none (for max-*).
struct Length {
    enum class Unit : std::uint8_t { Auto, Px, Percent, None };
    Unit unit = Unit::Auto;
    float value = 0.0f;

    [[nodiscard]] static constexpr Length autoLength() noexcept { return {Unit::Auto, 0.0f}; }
    [[nodiscard]] static constexpr Length px(float v) noexcept { return {Unit::Px, v}; }
    [[nodiscard]] static constexpr Length percent(float v) noexcept { return {Unit::Percent, v}; }
    [[nodiscard]] static constexpr Length none() noexcept { return {Unit::None, 0.0f}; }

    [[nodiscard]] constexpr bool isAuto() const noexcept { return unit == Unit::Auto; }
    [[nodiscard]] constexpr bool isNone() const noexcept { return unit == Unit::None; }
    /// Resolves against `base` (the parent's size on the matching axis). Returns NaN when the
    /// length is auto/none, or a percentage of an undefined (NaN) base.
    [[nodiscard]] float resolve(float base) const noexcept;
    constexpr bool operator==(const Length&) const = default;
};

/// Shorthands for building styles in code: `s.width = px(120); s.flexBasis = pct(50);`
[[nodiscard]] constexpr Length px(float v) noexcept { return Length::px(v); }
[[nodiscard]] constexpr Length pct(float v) noexcept { return Length::percent(v); }

enum class FlexDirection : std::uint8_t { Column, ColumnReverse, Row, RowReverse };
enum class Justify : std::uint8_t { FlexStart, FlexEnd, Center, SpaceBetween, SpaceAround, SpaceEvenly };
/// align-items / align-self. `Auto` (align-self only) means "use the parent's align-items".
enum class Align : std::uint8_t { Auto, FlexStart, FlexEnd, Center, Stretch };
enum class Position : std::uint8_t { Relative, Absolute };
enum class Display : std::uint8_t { Flex, None };
enum class Visibility : std::uint8_t { Visible, Hidden };
enum class Overflow : std::uint8_t { Visible, Hidden };
enum class WhiteSpace : std::uint8_t { Normal, NoWrap };
/// font-weight: `normal` (400), `bold` (700) or a number 1–1000; the value is the weight.
enum class FontWeight : std::uint16_t {
    Thin = 100, ExtraLight = 200, Light = 300, Normal = 400, Medium = 500,
    SemiBold = 600, Bold = 700, ExtraBold = 800, Black = 900,
};
enum class FontStyle : std::uint8_t { Normal, Italic };
/// text-align: horizontal placement of text in the content box.
enum class TextAlign : std::uint8_t { Left, Center, Right };
/// vertical-align: vertical placement of text in the content box (as in a table cell).
enum class VerticalAlign : std::uint8_t { Top, Middle, Bottom };
/// pointer-events: `none` makes an element transparent to the pointer (its children still
/// take input if they set `auto`; the property is inherited, as in CSS).
enum class PointerEvents : std::uint8_t { Auto, None };
/// object-fit: how an Image's picture fills its content box. `fill` stretches; `contain` fits
/// it inside, keeping its aspect ratio; `cover` fills the box, keeping the ratio and cropping;
/// `none` keeps its natural size (cropped if larger); `scale-down` is the smaller of none and
/// contain. Centred, like CSS's default object-position.
enum class ObjectFit : std::uint8_t { Fill, Contain, Cover, None, ScaleDown };

/// Every style property, once. X(Type, member, "css-name", default, inherited, affectsLayout)
/// Names and values are standard CSS. Style, ComputedStyle, the cascade, the style sheet parser
/// and (later) the Python bindings are all generated from this list, so a property is added in
/// one place.
#define KNIT_STYLE_PROPERTIES(X)                                                                   \
    X(Length, width, "width", Length::autoLength(), false, true)                                  \
    X(Length, height, "height", Length::autoLength(), false, true)                                \
    X(Length, minWidth, "min-width", Length::autoLength(), false, true)                           \
    X(Length, minHeight, "min-height", Length::autoLength(), false, true)                         \
    X(Length, maxWidth, "max-width", Length::none(), false, true)                                 \
    X(Length, maxHeight, "max-height", Length::none(), false, true)                               \
    X(FlexDirection, flexDirection, "flex-direction", FlexDirection::Column, false, true)        \
    X(Justify, justifyContent, "justify-content", Justify::FlexStart, false, true)               \
    X(Align, alignItems, "align-items", Align::Stretch, false, true)                              \
    X(Align, alignSelf, "align-self", Align::Auto, false, true)                                   \
    X(float, flexGrow, "flex-grow", 0.0f, false, true)                                            \
    X(float, flexShrink, "flex-shrink", 1.0f, false, true)                                        \
    X(Length, flexBasis, "flex-basis", Length::autoLength(), false, true)                         \
    X(float, rowGap, "row-gap", 0.0f, false, true)                                                \
    X(float, columnGap, "column-gap", 0.0f, false, true)                                          \
    X(Position, position, "position", Position::Relative, false, true)                            \
    X(Length, left, "left", Length::autoLength(), false, true)                                    \
    X(Length, top, "top", Length::autoLength(), false, true)                                      \
    X(Length, right, "right", Length::autoLength(), false, true)                                  \
    X(Length, bottom, "bottom", Length::autoLength(), false, true)                                \
    X(Length, marginLeft, "margin-left", Length::px(0), false, true)                              \
    X(Length, marginTop, "margin-top", Length::px(0), false, true)                                \
    X(Length, marginRight, "margin-right", Length::px(0), false, true)                            \
    X(Length, marginBottom, "margin-bottom", Length::px(0), false, true)                          \
    X(Length, paddingLeft, "padding-left", Length::px(0), false, true)                            \
    X(Length, paddingTop, "padding-top", Length::px(0), false, true)                              \
    X(Length, paddingRight, "padding-right", Length::px(0), false, true)                          \
    X(Length, paddingBottom, "padding-bottom", Length::px(0), false, true)                        \
    X(float, borderLeftWidth, "border-left-width", 0.0f, false, true)                             \
    X(float, borderTopWidth, "border-top-width", 0.0f, false, true)                               \
    X(float, borderRightWidth, "border-right-width", 0.0f, false, true)                           \
    X(float, borderBottomWidth, "border-bottom-width", 0.0f, false, true)                         \
    X(Display, display, "display", Display::Flex, false, true)                                    \
    X(Overflow, overflow, "overflow", Overflow::Visible, false, false)                            \
    X(Visibility, visibility, "visibility", Visibility::Visible, true, false)                     \
    X(float, opacity, "opacity", 1.0f, false, false)                                              \
    X(Color, backgroundColor, "background-color", (Color{0, 0, 0, 0}), false, false)              \
    X(Color, borderColor, "border-color", (Color{0, 0, 0, 0}), false, false)                      \
    X(float, borderTopLeftRadius, "border-top-left-radius", 0.0f, false, false)                   \
    X(float, borderTopRightRadius, "border-top-right-radius", 0.0f, false, false)                 \
    X(float, borderBottomRightRadius, "border-bottom-right-radius", 0.0f, false, false)           \
    X(float, borderBottomLeftRadius, "border-bottom-left-radius", 0.0f, false, false)             \
    X(Color, color, "color", (Color{230, 230, 230, 255}), true, false)                            \
    X(float, fontSize, "font-size", 13.0f, true, true)                                            \
    X(FontWeight, fontWeight, "font-weight", FontWeight::Normal, true, true)                     \
    X(FontStyle, fontStyle, "font-style", FontStyle::Normal, true, true)                         \
    X(TextAlign, textAlign, "text-align", TextAlign::Left, true, false)                          \
    X(VerticalAlign, verticalAlign, "vertical-align", VerticalAlign::Top, false, false)          \
    X(PointerEvents, pointerEvents, "pointer-events", PointerEvents::Auto, true, false)          \
    X(WhiteSpace, whiteSpace, "white-space", WhiteSpace::Normal, true, true) \
    X(ObjectFit, objectFit, "object-fit", ObjectFit::Fill, false, false)

/// Declared style values: each property is either set or not. Used for an element's inline
/// style (and, later, for the declarations of a style-sheet rule).
///     button.style().width = px(120);
///     button.style().setMargin(px(4));
struct Style {
#define KNIT_X(Type, member, name, def, inherited, layout) std::optional<Type> member;
    KNIT_STYLE_PROPERTIES(KNIT_X)
#undef KNIT_X

    // Shorthands (all four sides / corners).
    Style& setMargin(Length all);
    Style& setMargin(Length vertical, Length horizontal);
    Style& setPadding(Length all);
    Style& setPadding(Length vertical, Length horizontal);
    Style& setBorderWidth(float all);
    Style& setBorderRadius(float all);
    Style& setFlex(float grow, float shrink = 1.0f, Length basis = Length::autoLength());

    /// Copies every property `other` sets over this one.
    void merge(const Style& other);
    [[nodiscard]] bool empty() const;
};

/// Resolved values, one per property: what layout and paint read.
struct ComputedStyle {
#define KNIT_X(Type, member, name, def, inherited, layout) Type member = def;
    KNIT_STYLE_PROPERTIES(KNIT_X)
#undef KNIT_X

    /// Default values for properties `declared` doesn't set; inherited properties come from
    /// `parent` when it is given.
    static ComputedStyle resolve(const Style& declared, const ComputedStyle* parent);
    /// True when any property that affects layout differs.
    [[nodiscard]] bool layoutDiffers(const ComputedStyle& other) const;
    bool operator==(const ComputedStyle&) const = default;
};

} // namespace knit::retained
