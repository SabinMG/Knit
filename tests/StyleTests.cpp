#include "Helpers.hpp"

using namespace knit::retained;
using knit::Color;

TEST_CASE("lengths resolve") {
    CHECK(px(12).resolve(100) == 12.0f);
    CHECK(pct(25).resolve(200) == 50.0f);
    CHECK(std::isnan(pct(25).resolve(std::nanf(""))));
    CHECK(std::isnan(Length::autoLength().resolve(100)));
    CHECK(std::isnan(Length::none().resolve(100)));
}

TEST_CASE("style shorthands, merge and empty") {
    Style s;
    CHECK(s.empty());
    s.setMargin(px(4), px(8)).setBorderRadius(3).setFlex(1);
    CHECK(s.marginTop == px(4));
    CHECK(s.marginLeft == px(8));
    CHECK(s.borderBottomLeftRadius == 3.0f);
    CHECK(s.flexGrow == 1.0f);

    Style o;
    o.marginTop = px(1);
    o.color = Color{1, 2, 3, 4};
    s.merge(o);
    CHECK(s.marginTop == px(1));
    CHECK(s.marginLeft == px(8));
    CHECK(s.color == Color{1, 2, 3, 4});
}

TEST_CASE("computed style: defaults and inheritance") {
    Style parentDecl;
    parentDecl.color = Color{10, 20, 30, 255};
    parentDecl.fontSize = 18.0f;
    parentDecl.backgroundColor = Color{255, 0, 0, 255};
    const ComputedStyle parent = ComputedStyle::resolve(parentDecl, nullptr);

    Style childDecl;
    childDecl.fontSize = 11.0f;
    const ComputedStyle child = ComputedStyle::resolve(childDecl, &parent);
    CHECK(child.color == Color{10, 20, 30, 255});        // inherited
    CHECK(child.fontSize == 11.0f);                      // declared wins
    CHECK(child.backgroundColor == Color{0, 0, 0, 0});   // not inherited
    CHECK(child.flexDirection == FlexDirection::Column); // Knit default (CSS uses row)
    CHECK(child.flexShrink == 1.0f);

    ComputedStyle other = child;
    other.color = Color{};
    CHECK_FALSE(other.layoutDiffers(child)); // colour is paint-only
    other.paddingLeft = px(3);
    CHECK(other.layoutDiffers(child));
}

TEST_CASE("documents propagate inherited styles and restyle on change") {
    Document doc;
    auto& panel = doc.root().add<Widget>();
    auto& label = panel.add<Label>("x");
    panel.style().color = Color{1, 2, 3, 255};
    doc.update({100, 100});
    CHECK(label.computedStyle().color == Color{1, 2, 3, 255});

    panel.style().color = Color{4, 5, 6, 255};
    doc.update({100, 100});
    CHECK(label.computedStyle().color == Color{4, 5, 6, 255});
    CHECK(doc.stats().layoutsComputed == 0); // colour doesn't affect layout
}
