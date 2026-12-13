#include <chrono>
#include <filesystem>
#include <fstream>

#include "Helpers.hpp"

using namespace knit::retained;
using knit::Color;

TEST_CASE("property values parse by name") {
    Style s;
    std::string err;
    CHECK(setStyleProperty(s, "width", "50%"));
    CHECK(s.width == pct(50));
    CHECK(setStyleProperty(s, "height", "auto"));
    CHECK(s.height == Length::autoLength());
    CHECK(setStyleProperty(s, "max-width", "none"));
    CHECK(s.maxWidth == Length::none());
    CHECK(setStyleProperty(s, "min-height", "12"));
    CHECK(s.minHeight == px(12));
    CHECK(setStyleProperty(s, "flex-grow", "2.5"));
    CHECK(s.flexGrow == 2.5f);
    CHECK(setStyleProperty(s, "border-left-width", "2px"));
    CHECK(s.borderLeftWidth == 2.0f);
    CHECK(setStyleProperty(s, "FLEX-DIRECTION", " Row-Reverse "));
    CHECK(s.flexDirection == FlexDirection::RowReverse);
    CHECK(setStyleProperty(s, "text-align", "center"));
    CHECK(s.textAlign == TextAlign::Center);
    CHECK(setStyleProperty(s, "vertical-align", "middle"));
    CHECK(s.verticalAlign == VerticalAlign::Middle);
    CHECK(setStyleProperty(s, "font-weight", "bold"));
    CHECK(s.fontWeight == FontWeight::Bold);
    CHECK(setStyleProperty(s, "font-weight", "600"));
    CHECK(s.fontWeight == FontWeight::SemiBold);
    CHECK_FALSE(setStyleProperty(s, "font-weight", "1200"));
    CHECK(setStyleProperty(s, "font-style", "italic"));
    CHECK(s.fontStyle == FontStyle::Italic);
    CHECK(setStyleProperty(s, "pointer-events", "none"));
    CHECK(s.pointerEvents == PointerEvents::None);
    CHECK(setStyleProperty(s, "white-space", "nowrap"));
    CHECK(s.whiteSpace == WhiteSpace::NoWrap);

    CHECK_FALSE(setStyleProperty(s, "colour", "red", &err));
    CHECK(err.find("unknown property") != std::string::npos);
    CHECK_FALSE(setStyleProperty(s, "width", "12em", &err));
    CHECK(err.find("invalid value") != std::string::npos);
    CHECK_FALSE(setStyleProperty(s, "justify-content", "middle"));
    CHECK(isStyleProperty("margin"));
    CHECK_FALSE(isStyleProperty("--x"));
}

TEST_CASE("colours") {
    auto color = [](const char* v) {
        Style s;
        REQUIRE(setStyleProperty(s, "color", v));
        return *s.color;
    };
    CHECK(color("#fff") == Color{255, 255, 255, 255});
    CHECK(color("#3d6ee8") == Color{0x3d, 0x6e, 0xe8, 255});
    CHECK(color("#3d6ee880") == Color{0x3d, 0x6e, 0xe8, 0x80});
    CHECK(color("#f008") == Color{255, 0, 0, 0x88});
    CHECK(color("rgb(10, 20, 30)") == Color{10, 20, 30, 255});
    CHECK(color("rgba(10,20,30,0.5)") == Color{10, 20, 30, 128});
    CHECK(color("transparent") == Color{0, 0, 0, 0});
    CHECK(color("White") == Color{255, 255, 255, 255});
    Style s;
    CHECK_FALSE(setStyleProperty(s, "color", "#12"));
    CHECK_FALSE(setStyleProperty(s, "color", "rgb(1,2)"));
    CHECK_FALSE(setStyleProperty(s, "color", "chartreuse-ish"));
}

TEST_CASE("shorthands") {
    Style s;
    CHECK(setStyleProperty(s, "margin", "1px 2px 3px 4px"));
    CHECK(s.marginTop == px(1));
    CHECK(s.marginRight == px(2));
    CHECK(s.marginBottom == px(3));
    CHECK(s.marginLeft == px(4));
    CHECK(setStyleProperty(s, "padding", "4px 8px"));
    CHECK(s.paddingTop == px(4));
    CHECK(s.paddingLeft == px(8));
    CHECK(s.paddingBottom == px(4));
    CHECK(setStyleProperty(s, "padding", "1 2 3"));
    CHECK(s.paddingLeft == px(2)); // left mirrors right
    CHECK(setStyleProperty(s, "border-radius", "6px"));
    CHECK(s.borderBottomLeftRadius == 6.0f);
    CHECK(setStyleProperty(s, "border-width", "1 0"));
    CHECK(s.borderTopWidth == 1.0f);
    CHECK(s.borderLeftWidth == 0.0f);
    CHECK(setStyleProperty(s, "gap", "4 8"));
    CHECK(s.rowGap == 4.0f);
    CHECK(s.columnGap == 8.0f);
    CHECK(setStyleProperty(s, "flex", "1"));
    CHECK(s.flexGrow == 1.0f);
    CHECK(s.flexShrink == 1.0f);
    CHECK(s.flexBasis == px(0));
    CHECK(setStyleProperty(s, "flex", "2 0 50%"));
    CHECK(s.flexShrink == 0.0f);
    CHECK(s.flexBasis == pct(50));
    CHECK(setStyleProperty(s, "flex", "none"));
    CHECK(s.flexGrow == 0.0f);

    Style before = s;
    CHECK_FALSE(setStyleProperty(s, "margin", "1px oops"));
    CHECK(s.marginTop == before.marginTop); // a bad shorthand changes nothing
}

TEST_CASE("selectors parse and compute specificity") {
    Selector sel;
    std::string err;
    REQUIRE(Selector::parse("Button", sel));
    CHECK(sel.specificity() == 1);
    REQUIRE(Selector::parse(".a.b:hover", sel));
    CHECK(sel.specificity() == 300);
    REQUIRE(Selector::parse("#save", sel));
    CHECK(sel.specificity() == 10000);
    REQUIRE(Selector::parse("Widget > Label.title #x", sel));
    CHECK(sel.parts.size() == 3);
    CHECK(sel.combinators[0] == Selector::Combinator::Child);
    CHECK(sel.combinators[1] == Selector::Combinator::Descendant);
    CHECK(sel.specificity() == 10000 + 100 + 2);
    CHECK_FALSE(Selector::parse("ns|Label", sel)); // no namespace prefixes
    REQUIRE(Selector::parse("*", sel));
    CHECK(sel.specificity() == 0);
    REQUIRE(Selector::parse("a>b", sel));
    CHECK(sel.parts.size() == 2);

    CHECK_FALSE(Selector::parse("", sel, &err));
    CHECK_FALSE(Selector::parse("> a", sel, &err));
    CHECK_FALSE(Selector::parse("a >", sel, &err));
    CHECK_FALSE(Selector::parse(".", sel, &err));
    CHECK_FALSE(Selector::parse("a:nth-child", sel, &err));
    CHECK(err.find("unsupported pseudo-class") != std::string::npos);
    CHECK_FALSE(Selector::parse(".a Label", sel) == false);
}

TEST_CASE("selectors match elements") {
    Document doc;
    auto& panel = doc.root().add<Widget>().addClass("panel");
    auto& row = panel.add<Widget>().addClass("row");
    auto& label = row.add<Label>("x").setName("title").addClass("big");

    auto m = [](const char* text, const Widget& e) {
        Selector s;
        REQUIRE(Selector::parse(text, s));
        return s.matches(e);
    };
    CHECK(m("Label", label));
    CHECK_FALSE(m("Widget", label));
    CHECK(m("#title", label));
    CHECK(m(".big", label));
    CHECK(m("Label.big#title", label));
    CHECK(m(".panel Label", label));
    CHECK(m(".panel .row > Label", label));
    CHECK_FALSE(m(".panel > Label", label));
    CHECK(m(":root .big", label));
    CHECK(m(":root", doc.root()));
    CHECK_FALSE(m(":root", panel));
    CHECK_FALSE(m("Label:hover", label));
    label.setPseudoState(PseudoState::Hover, true);
    CHECK(m("Label:hover", label));
    CHECK(m(".row:hover > Label", label) == false);
}

TEST_CASE("sheets parse with comments, comma lists and diagnostics") {
    auto sheet = StyleSheet::fromString(R"(
/* a comment
   over lines */
.a, .b > Label { color: red; width: 10px }
#x { colour: blue; height: 5px; }
@import "other.css";
.c { width: lots; }
.d:wiggle { width: 1px; }
.e { margin: 4px }
)");
    const auto& rules = sheet->rules();
    REQUIRE(rules.size() == 5); // .a, .b > Label, #x, .c, .e
    CHECK(rules[0].declarations.color == Color{255, 0, 0, 255});
    CHECK(rules[1].declarations.width == px(10));
    CHECK(rules[2].declarations.height == px(5));
    CHECK_FALSE(rules[2].declarations.color.has_value());
    CHECK(rules[4].declarations.marginLeft == px(4));

    const auto& d = sheet->diagnostics();
    REQUIRE(d.size() == 4);
    CHECK(d[0].line == 5); // colour
    CHECK(d[0].message.find("colour") != std::string::npos);
    CHECK(d[1].line == 6); // @import
    CHECK(d[2].line == 7); // lots
    CHECK(d[3].line == 8); // :wiggle
}

TEST_CASE("the cascade: specificity, order, inline style, inheritance") {
    Document doc;
    auto sheet = StyleSheet::fromString(R"(
:root { color: #102030; font-size: 11px; }
Label { width: 10px; height: 10px; }
.wide { width: 20px; }
Label { height: 30px; }
#hero { width: 40px; }
)");
    doc.root().addStyleSheet(sheet);
    auto& a = doc.root().add<Label>("a");
    auto& b = doc.root().add<Label>("b").addClass("wide");
    auto& c = doc.root().add<Label>("c").addClass("wide").setName("hero");
    auto& d = doc.root().add<Label>("d").setName("hero");
    d.style().width = px(5);
    doc.update({200, 200});

    CHECK(a.computedStyle().width == px(10));
    CHECK(a.computedStyle().height == px(30));               // later rule, same specificity
    CHECK(b.computedStyle().width == px(20));                // class beats type
    CHECK(c.computedStyle().width == px(40));                // id beats class
    CHECK(d.computedStyle().width == px(5));                 // inline beats everything
    CHECK(a.computedStyle().color == Color::hex(0x102030));  // inherited from :root
    CHECK(a.computedStyle().fontSize == 11.0f);
}

TEST_CASE("class and state changes restyle descendants") {
    Document doc;
    doc.root().addStyleSheet(StyleSheet::fromString(R"(
.dark Label { color: white; }
Label { color: black; }
.item:hover { background-color: #333; }
)"));
    auto& panel = doc.root().add<Widget>();
    auto& label = panel.add<Label>("x").addClass("item");
    doc.update({100, 100});
    CHECK(label.computedStyle().color == Color{0, 0, 0, 255});

    panel.addClass("dark");
    doc.update({100, 100});
    CHECK(label.computedStyle().color == Color{255, 255, 255, 255});
    CHECK(doc.stats().layoutsComputed == 0); // colour only

    label.setPseudoState(PseudoState::Hover, true);
    doc.update({100, 100});
    CHECK(label.computedStyle().backgroundColor == Color::hex(0x333333));
    label.setPseudoState(PseudoState::Hover, false);
    doc.update({100, 100});
    CHECK(label.computedStyle().backgroundColor.a == 0);

    doc.update({100, 100});
    CHECK(doc.stats().stylesResolved == 0); // idle
}

TEST_CASE("custom properties and var()") {
    Document doc;
    doc.root().addStyleSheet(StyleSheet::fromString(R"(
:root { --accent: #3d6ee8; --pad: 6px; --both: var(--pad) 12px; }
.panel { --accent: rgb(1, 2, 3); }
Label { color: var(--accent); padding: var(--both); }
.fallback { background-color: var(--missing, red); }
.broken { width: var(--missing); }
)"));
    auto& top = doc.root().add<Label>("a");
    auto& panel = doc.root().add<Widget>().addClass("panel");
    auto& inner = panel.add<Label>("b").addClass("fallback").addClass("broken");
    doc.update({200, 200});
    CHECK(top.computedStyle().color == Color::hex(0x3d6ee8));
    CHECK(top.computedStyle().paddingTop == px(6));
    CHECK(top.computedStyle().paddingLeft == px(12));
    CHECK(inner.computedStyle().color == Color{1, 2, 3, 255}); // overridden in the subtree
    CHECK(inner.computedStyle().backgroundColor == Color{255, 0, 0, 255});
    CHECK(inner.computedStyle().width == Length::autoLength()); // unresolvable: ignored

    panel.removeClass("panel");
    doc.update({200, 200});
    CHECK(inner.computedStyle().color == Color::hex(0x3d6ee8));
}

TEST_CASE("style sheets built in code, and edited sheets restyle") {
    Document doc;
    auto sheet = std::make_shared<StyleSheet>();
    sheet->rule(".primary").backgroundColor = Color::hex(0x3d6ee8);
    sheet->rule("Label").fontSize = 20.0f;
    doc.root().addStyleSheet(sheet);
    auto& l = doc.root().add<Label>("x").addClass("primary");
    doc.update({100, 100});
    CHECK(l.computedStyle().backgroundColor == Color::hex(0x3d6ee8));
    CHECK(l.computedStyle().fontSize == 20.0f);
    CHECK_THROWS(sheet->rule("> nope"));

    sheet->parse(".primary { background-color: #ff0000; }");
    doc.update({100, 100});
    CHECK(l.computedStyle().backgroundColor == Color{255, 0, 0, 255});
    CHECK(l.computedStyle().fontSize == 13.0f); // rule gone: default again

    doc.root().removeStyleSheet(*sheet);
    doc.update({100, 100});
    CHECK(l.computedStyle().backgroundColor.a == 0);
}

TEST_CASE("sheets on inner elements apply to their subtree only") {
    Document doc;
    auto& a = doc.root().add<Widget>();
    auto& b = doc.root().add<Widget>();
    auto& la = a.add<Label>("a");
    auto& lb = b.add<Label>("b");
    a.addStyleSheet(StyleSheet::fromString("Label { font-size: 30px; }"));
    doc.update({100, 100});
    CHECK(la.computedStyle().fontSize == 30.0f);
    CHECK(lb.computedStyle().fontSize == 13.0f);
}

TEST_CASE("Widget::setStyleProperty sets inline style by name") {
    Document doc;
    auto& l = doc.root().add<Label>("x");
    CHECK(l.setStyleProperty("margin", "2px 4px"));
    std::string err;
    CHECK_FALSE(l.setStyleProperty("width", "wide", &err));
    CHECK_FALSE(err.empty());
    doc.update({100, 100});
    CHECK(l.computedStyle().marginLeft == px(4));
    Style inl;
    parseInlineStyle(inl, "width: 10px; color: red; bogus: 1");
    CHECK(inl.width == px(10));
    CHECK(inl.color == Color{255, 0, 0, 255});
}

TEST_CASE("hot reload re-reads changed files") {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "knit_tests";
    fs::create_directories(dir);
    const fs::path file = dir / "hot.css";
    { std::ofstream(file) << "Label { font-size: 15px; }"; }

    Document doc;
    auto sheet = StyleSheet::fromFile(file);
    CHECK(sheet->diagnostics().empty());
    doc.root().addStyleSheet(sheet);
    auto& l = doc.root().add<Label>("x");
    doc.update({100, 100});
    CHECK(l.computedStyle().fontSize == 15.0f);
    CHECK(doc.reloadChangedStyleSheets() == 0);

    { std::ofstream(file) << "Label { font-size: 25px; }"; }
    fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(2)); // coarse mtimes
    CHECK(doc.reloadChangedStyleSheets() == 1);
    doc.update({100, 100});
    CHECK(l.computedStyle().fontSize == 25.0f);

    auto missing = StyleSheet::fromFile(dir / "missing.css");
    CHECK(missing->rules().empty());
    CHECK(missing->diagnostics().size() == 1);
    fs::remove_all(dir);
}
