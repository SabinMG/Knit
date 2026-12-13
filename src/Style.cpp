#include "knit/retained/Style.hpp"

#include <cmath>
#include <limits>

namespace knit::retained {

float Length::resolve(float base) const noexcept {
    switch (unit) {
    case Unit::Px: return value;
    case Unit::Percent: return std::isnan(base) ? std::numeric_limits<float>::quiet_NaN() : base * value * 0.01f;
    case Unit::Auto:
    case Unit::None: break;
    }
    return std::numeric_limits<float>::quiet_NaN();
}

Style& Style::setMargin(Length all) { return setMargin(all, all); }
Style& Style::setMargin(Length vertical, Length horizontal) {
    marginTop = marginBottom = vertical;
    marginLeft = marginRight = horizontal;
    return *this;
}
Style& Style::setPadding(Length all) { return setPadding(all, all); }
Style& Style::setPadding(Length vertical, Length horizontal) {
    paddingTop = paddingBottom = vertical;
    paddingLeft = paddingRight = horizontal;
    return *this;
}
Style& Style::setBorderWidth(float all) {
    borderLeftWidth = borderTopWidth = borderRightWidth = borderBottomWidth = all;
    return *this;
}
Style& Style::setBorderRadius(float all) {
    borderTopLeftRadius = borderTopRightRadius = borderBottomRightRadius = borderBottomLeftRadius = all;
    return *this;
}
Style& Style::setFlex(float grow, float shrink, Length basis) {
    flexGrow = grow;
    flexShrink = shrink;
    flexBasis = basis;
    return *this;
}

void Style::merge(const Style& other) {
#define KNIT_X(Type, member, name, def, inherited, layout) \
    if (other.member) member = other.member;
    KNIT_STYLE_PROPERTIES(KNIT_X)
#undef KNIT_X
}

bool Style::empty() const {
#define KNIT_X(Type, member, name, def, inherited, layout) \
    if (member) return false;
    KNIT_STYLE_PROPERTIES(KNIT_X)
#undef KNIT_X
    return true;
}

ComputedStyle ComputedStyle::resolve(const Style& declared, const ComputedStyle* parent) {
    ComputedStyle c;
#define KNIT_X(Type, member, name, def, inherited, layout)       \
    if (declared.member) c.member = *declared.member;            \
    else if constexpr (inherited) { if (parent) c.member = parent->member; }
    KNIT_STYLE_PROPERTIES(KNIT_X)
#undef KNIT_X
    return c;
}

bool ComputedStyle::layoutDiffers(const ComputedStyle& other) const {
#define KNIT_X(Type, member, name, def, inherited, layout) \
    if constexpr (layout) { if (!(member == other.member)) return true; }
    KNIT_STYLE_PROPERTIES(KNIT_X)
#undef KNIT_X
    return false;
}

} // namespace knit::retained
