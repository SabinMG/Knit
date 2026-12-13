#include <filesystem>

#include "Helpers.hpp"
#include "knit/Font.hpp"

using namespace knit::retained;
using knit::retained::test::checkRect;
using knit::retained::test::Fixture;
using knit::Rect;
using knit::Vec2;

namespace {
Widget& box(Widget& parent, float w, float h) {
    auto& e = parent.add<Widget>();
    if (w >= 0) e.style().width = px(w);
    if (h >= 0) e.style().height = px(h);
    return e;
}
} // namespace

TEST_CASE("column children stretch across and stack down") {
    Fixture f;
    auto& a = box(f.root, -1, 30);
    auto& b = box(f.root, -1, 20);
    f.doc.update({200, 100});
    checkRect(f.root.layout(), 0, 0, 200, 100);
    checkRect(a.layout(), 0, 0, 200, 30);
    checkRect(b.layout(), 0, 30, 200, 20);
}

TEST_CASE("row: flex-grow shares the free space") {
    Fixture f;
    f.root.style().flexDirection = FlexDirection::Row;
    auto& a = box(f.root, 50, -1);
    auto& b = box(f.root, 50, -1);
    auto& c = box(f.root, 50, -1);
    b.style().flexGrow = 1;
    f.doc.update({200, 40});
    checkRect(a.layout(), 0, 0, 50, 40);
    checkRect(b.layout(), 50, 0, 100, 40);
    checkRect(c.layout(), 150, 0, 50, 40);

    a.style().flexGrow = 1;
    b.style().flexGrow = 3;
    c.style().display = Display::None;
    a.style().width = Length::autoLength();
    b.style().width = Length::autoLength();
    a.style().flexBasis = px(0);
    b.style().flexBasis = px(0);
    f.doc.update({400, 40});
    checkRect(a.layout(), 0, 0, 100, 40);
    checkRect(b.layout(), 100, 0, 300, 40);
    checkRect(c.layout(), 0, 0, 0, 0);
}

TEST_CASE("flex-shrink, min and max sizes") {
    Fixture f;
    f.root.style().flexDirection = FlexDirection::Row;
    auto& a = box(f.root, 150, -1);
    auto& b = box(f.root, 150, -1);
    f.doc.update({200, 10});
    CHECK(a.layout().width() == doctest::Approx(100));
    CHECK(b.layout().width() == doctest::Approx(100));

    a.style().flexShrink = 0;
    f.doc.update({200, 10});
    CHECK(a.layout().width() == doctest::Approx(150));
    CHECK(b.layout().width() == doctest::Approx(50));

    a.style().flexShrink = 1;
    a.style().minWidth = px(130);
    f.doc.update({200, 10});
    CHECK(a.layout().width() == doctest::Approx(130));
    CHECK(b.layout().width() == doctest::Approx(70));

    // Growing with a max: the capped item freezes and the rest takes the remainder.
    a.style().minWidth = Length::autoLength();
    a.style().width = px(0);
    b.style().width = px(0);
    a.style().flexGrow = 1;
    b.style().flexGrow = 1;
    a.style().maxWidth = px(60);
    f.doc.update({200, 10});
    CHECK(a.layout().width() == doctest::Approx(60));
    CHECK(b.layout().width() == doctest::Approx(140));
}

TEST_CASE("padding, border, margin and gap") {
    Fixture f;
    f.root.style().flexDirection = FlexDirection::Row;
    f.root.style().setPadding(px(10)).setBorderWidth(2);
    f.root.style().columnGap = 5;
    auto& a = box(f.root, 20, 20);
    auto& b = box(f.root, 20, 20);
    b.style().marginLeft = px(3);
    b.style().marginTop = px(4);
    f.doc.update({100, 100});
    checkRect(a.layout(), 12, 12, 20, 20);
    checkRect(b.layout(), 12 + 20 + 5 + 3, 16, 20, 20);
    checkRect(f.root.contentRect(), 12, 12, 76, 76);
}

TEST_CASE("justify-content") {
    Fixture f;
    f.root.style().flexDirection = FlexDirection::Row;
    auto& a = box(f.root, 20, 10);
    auto& b = box(f.root, 20, 10);
    auto check = [&](Justify j, float ax, float bx) {
        f.root.style().justifyContent = j;
        f.doc.update({100, 10});
        CHECK(a.layout().min.x == doctest::Approx(ax));
        CHECK(b.layout().min.x == doctest::Approx(bx));
    };
    check(Justify::FlexStart, 0, 20);
    check(Justify::FlexEnd, 60, 80);
    check(Justify::Center, 30, 50);
    check(Justify::SpaceBetween, 0, 80);
    check(Justify::SpaceAround, 15, 65);
    check(Justify::SpaceEvenly, 20, 60);
}

TEST_CASE("align-items and align-self") {
    Fixture f;
    f.root.style().flexDirection = FlexDirection::Row;
    f.root.style().alignItems = Align::Center;
    auto& a = box(f.root, 10, 20);
    auto& b = box(f.root, 10, 20);
    auto& c = box(f.root, 10, -1);
    b.style().alignSelf = Align::FlexEnd;
    c.style().alignSelf = Align::Stretch;
    f.doc.update({100, 100});
    checkRect(a.layout(), 0, 40, 10, 20);
    checkRect(b.layout(), 10, 80, 10, 20);
    checkRect(c.layout(), 20, 0, 10, 100);
}

TEST_CASE("reverse directions") {
    Fixture f;
    f.root.style().flexDirection = FlexDirection::RowReverse;
    auto& a = box(f.root, 20, 10);
    auto& b = box(f.root, 30, 10);
    f.doc.update({100, 10});
    CHECK(a.layout().min.x == doctest::Approx(80));
    CHECK(b.layout().min.x == doctest::Approx(50));

    f.root.style().flexDirection = FlexDirection::ColumnReverse;
    f.doc.update({100, 100});
    CHECK(a.layout().min.y == doctest::Approx(90));
    CHECK(b.layout().min.y == doctest::Approx(80));
}

TEST_CASE("containers shrink-wrap their content") {
    Fixture f;
    f.root.style().alignItems = Align::FlexStart;
    auto& row = f.root.add<Widget>();
    row.style().flexDirection = FlexDirection::Row;
    row.style().setPadding(px(4));
    row.style().columnGap = 2;
    box(row, 10, 30);
    box(row, 20, 10);
    f.doc.update({300, 300});
    checkRect(row.layout(), 0, 0, 4 + 10 + 2 + 20 + 4, 4 + 30 + 4);
    // The short child stretches to the line height.
    CHECK(row.child(1).layout().height() == doctest::Approx(10)); // has an explicit height
}

TEST_CASE("labels are sized by their text") {
    Fixture f;
    f.root.style().alignItems = Align::FlexStart;
    auto& l = f.root.add<Label>("abcd");
    auto& padded = f.root.add<Label>("ab");
    padded.style().setPadding(px(2));
    f.doc.update({300, 300});
    checkRect(l.layout(), 0, 0, 20, 12.5f);
    checkRect(padded.layout(), 0, 12.5f, 14, 16.5f);

    l.setText("abcdefgh");
    f.doc.update({300, 300});
    CHECK(l.layout().width() == doctest::Approx(40));

    l.style().fontSize = 20;
    f.doc.update({300, 300});
    CHECK(l.layout().width() == doctest::Approx(80));
    CHECK(l.layout().height() == doctest::Approx(25));
}

TEST_CASE("percentages resolve against the parent") {
    Fixture f;
    f.root.style().setPadding(px(10));
    auto& a = f.root.add<Widget>();
    a.style().width = pct(50);
    a.style().height = pct(25);
    f.doc.update({220, 420});
    checkRect(a.layout(), 10, 10, 100, 100);
}

TEST_CASE("absolute and relative positioning") {
    Fixture f;
    f.root.style().setBorderWidth(1);
    auto& flow = box(f.root, -1, 20);
    auto& abs = box(f.root, 20, 20);
    abs.style().position = Position::Absolute;
    abs.style().right = px(10);
    abs.style().top = px(5);
    auto& fill = f.root.add<Widget>();
    fill.style().position = Position::Absolute;
    fill.style().left = px(0);
    fill.style().right = px(0);
    fill.style().bottom = px(0);
    fill.style().height = px(8);
    auto& rel = box(f.root, 10, 10);
    rel.style().left = px(5);
    rel.style().top = px(-2);
    f.doc.update({102, 102});
    checkRect(flow.layout(), 1, 1, 100, 20);
    checkRect(abs.layout(), 1 + 100 - 10 - 20, 6, 20, 20);
    checkRect(fill.layout(), 1, 1 + 100 - 8, 100, 8);
    checkRect(rel.layout(), 6, 1 + 20 - 2, 10, 10); // absolute siblings take no space
}

TEST_CASE("world bounds accumulate parent offsets") {
    Fixture f;
    f.root.style().setPadding(px(10));
    auto& panel = f.root.add<Widget>();
    panel.style().setPadding(px(5));
    auto& inner = box(panel, 10, 10);
    f.doc.update({200, 200});
    checkRect(inner.layout(), 5, 5, 10, 10);
    checkRect(inner.globalRect(), 15, 15, 10, 10);
}

TEST_CASE("idle updates do no work; changes relayout only what they must") {
    Fixture f;
    f.root.style().flexDirection = FlexDirection::Row;
    auto& left = f.root.add<Widget>();
    left.style().width = px(100);
    auto& right = f.root.add<Widget>();
    right.style().flexGrow = 1;
    for (int i = 0; i < 10; ++i) {
        left.add<Label>("left");
        right.add<Label>("right");
    }
    auto& changed = left.child(3);

    f.doc.update({400, 300});
    CHECK(f.doc.stats().layoutsComputed > 20);

    f.doc.update({400, 300});
    CHECK(f.doc.stats().stylesResolved == 0);
    CHECK(f.doc.stats().layoutsComputed == 0);
    CHECK(f.doc.stats().measures == 0);

    // Text change inside a fixed-width column: root, left and the changed label's column are
    // redone; the right column is clean and the same size, so it is skipped.
    static_cast<Label&>(changed).setText("longer text");
    f.doc.update({400, 300});
    const std::size_t laidOut = f.doc.stats().layoutsComputed;
    CHECK(laidOut >= 3);
    CHECK(laidOut < 15);
    CHECK(right.layout().width() == doctest::Approx(300));

    // Resizing the viewport relays out everything that depends on it.
    f.doc.update({500, 300});
    CHECK(right.layout().width() == doctest::Approx(400));
}

TEST_CASE("labels measure with a real font") {
    const std::filesystem::path path = std::filesystem::path(KNIT_TEST_FONT_DIR) / "Inter-Regular.ttf";
    knit::FontAtlas atlas;
    knit::Font* font = atlas.addFontFromFile(path, 16.0f);
    REQUIRE(font != nullptr);

    Document doc;
    doc.setFont(font);
    doc.root().style().alignItems = Align::FlexStart;
    auto& l = doc.root().add<Label>("Hello");
    l.style().fontSize = 16.0f;
    doc.update({300, 100});
    CHECK(l.layout().width() == doctest::Approx(font->measure("Hello")));
    CHECK(l.layout().height() == doctest::Approx(font->lineHeight()));

    l.style().fontSize = 32.0f;
    doc.update({300, 100});
    CHECK(l.layout().width() == doctest::Approx(font->measure("Hello") * 2));
}

namespace {
/// A toy engine: every child of the root gets the same fixed square, side by side.
class GridEngine final : public LayoutEngine {
public:
    struct Counter final : LayoutData {
        int layouts = 0;
    };
    void layout(Widget& root, Vec2, UpdateStats& stats) override {
        for (std::size_t i = 0; i < root.childCount(); ++i) {
            Widget& c = root.child(i);
            setLayout(c, Rect::xywh(static_cast<float>(i) * 10.0f, 0, 10, 10));
            ++data<Counter>(c).layouts;
            markLayoutClean(c);
            ++stats.layoutsComputed;
        }
    }
};
} // namespace

TEST_CASE("layout engines are pluggable") {
    Fixture f;
    auto& a = box(f.root, 50, 50);
    auto& b = box(f.root, 50, 50);
    f.doc.update({200, 200});
    checkRect(b.layout(), 0, 50, 50, 50); // built-in flexbox

    f.doc.setLayoutEngine(std::make_unique<GridEngine>());
    f.doc.update({200, 200});
    checkRect(a.layout(), 0, 0, 10, 10);
    checkRect(b.layout(), 10, 0, 10, 10);
    checkRect(b.globalRect(), 10, 0, 10, 10);
    CHECK(f.doc.stats().layoutsComputed == 2);

    f.doc.update({200, 200}); // clean: the engine isn't called
    CHECK(f.doc.stats().layoutsComputed == 0);

    f.doc.setLayoutEngine(makeFlexLayoutEngine());
    f.doc.update({200, 200});
    checkRect(b.layout(), 0, 50, 50, 50);
}

TEST_CASE("a container measured again after its children change uses the new size") {
    // Regression: the measure cache kept a stale entry after invalidation.
    Document doc;
    auto& outer = doc.root().add<Widget>();
    outer.style().height = px(100);
    auto& viewport = outer.add<Widget>();
    viewport.style().flexGrow = 1;
    auto& content = viewport.add<Widget>();
    content.style().flexShrink = 0;
    std::vector<Widget*> rows;
    for (int i = 0; i < 10; ++i) {
        rows.push_back(&content.add<Widget>());
        rows.back()->style().height = px(30);
    }
    doc.update({100, 300});
    CHECK(content.layout().height() == doctest::Approx(300));
    for (int i = 9; i >= 4; --i) rows[static_cast<std::size_t>(i)]->removeFromParent();
    doc.update({100, 300});
    CHECK(content.layout().height() == doctest::Approx(120));
}

TEST_CASE("wrapText breaks at newlines and, when wrapping, at spaces") {
    auto chars = [](std::string_view t) { return static_cast<float>(t.size()); }; // 1 unit per byte
    using V = std::vector<std::string_view>;
    CHECK(wrapText("one two three", 100, true, chars) == V{"one two three"});
    CHECK(wrapText("one two three", 7, true, chars) == V{"one two", "three"});
    CHECK(wrapText("one two three", 7, false, chars) == V{"one two three"});
    CHECK(wrapText("a\nb c", 100, false, chars) == V{"a", "b c"});
    CHECK(wrapText("tiny enormousword x", 6, true, chars) == V{"tiny", "enormousword", "x"});
    CHECK(wrapText("", 10, true, chars) == V{""});
}

TEST_CASE("labels wrap to the width they get, unless white-space: nowrap") {
    // Headless measuring at the fixture's font size: 5 units per code point, line height 12.5.
    Fixture f;
    f.root.style().alignItems = Align::FlexStart;
    auto& wrapped = f.root.add<Label>("aaaa bbbb cccc"); // 70 wide on one line
    wrapped.style().maxWidth = px(60);                     // "aaaa bbbb" (45) fits, "cccc" wraps
    auto& nowrap = f.root.add<Label>("aaaa bbbb cccc");
    nowrap.style().maxWidth = px(60);
    nowrap.style().whiteSpace = WhiteSpace::NoWrap;
    auto& lines = f.root.add<Label>("one\ntwo");
    f.doc.update({300, 300});
    CHECK(wrapped.layout().height() == doctest::Approx(25));
    CHECK(wrapped.layout().width() == doctest::Approx(45));
    CHECK(nowrap.layout().height() == doctest::Approx(12.5f));
    CHECK(nowrap.layout().width() == doctest::Approx(60));
    CHECK(lines.layout().height() == doctest::Approx(25));
    CHECK(lines.layout().width() == doctest::Approx(15));

    // Stretched across a narrow column, text wraps to the column's width.
    Fixture g;
    auto& para = g.root.add<Label>("aaaa bbbb cccc dddd");
    g.doc.update({40, 300}); // "aaaa bbbb" is 45: one word per line
    CHECK(para.layout().width() == doctest::Approx(40));
    CHECK(para.layout().height() == doctest::Approx(12.5f * 4));
}

TEST_CASE("percentage bases inside a growing box resolve against its final size") {
    // Regression: an item without max-height measured its cross size "at most infinity", so
    // percentages inside resolved to infinity and the growing row collapsed to 0.
    Fixture f;
    auto& row = f.root.add<Widget>();
    row.style().flexDirection = FlexDirection::Row;
    row.style().flexGrow = 1;
    row.add<Widget>().style().flexBasis = pct(75);
    auto& column = row.add<Widget>();
    column.style().flexBasis = pct(25);
    auto& top = column.add<Widget>();
    top.style().flexBasis = pct(25);
    column.add<Widget>().style().flexBasis = pct(75);
    f.doc.update({400, 300});
    checkRect(row.layout(), 0, 0, 400, 300);
    checkRect(column.layout(), 300, 0, 100, 300);
    checkRect(top.layout(), 0, 0, 100, 75);
}
