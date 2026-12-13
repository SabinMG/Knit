// Knit::yoga: the Yoga layout engine against the built-in one, and what only Yoga does.

#include <cstdint>
#include <string>
#include <vector>

#include "Helpers.hpp"
#include "knit/retained/YogaLayout.hpp"

using namespace knit::retained;
using knit::retained::test::checkRect;
using knit::retained::test::Fixture;
using knit::Rect;

namespace {

std::vector<Rect> rects(Widget& root) {
    std::vector<Rect> out;
    root.forEach([&](Widget& w) { out.push_back(w.layout()); });
    return out;
}

/// Lays `build`'s tree out with both engines and checks every rect matches.
template <class Build>
void sameWithBothEngines(const char* name, knit::Vec2 viewport, Build build) {
    Fixture f;
    f.doc.setLayoutEngine(makeFlexLayoutEngine()); // explicitly: the suite may run with Yoga as the default
    build(f.root);
    f.doc.update(viewport);
    const std::vector<Rect> flex = rects(f.root);
    f.doc.setLayoutEngine(makeYogaLayoutEngine());
    f.doc.update(viewport);
    const std::vector<Rect> yoga = rects(f.root);
    REQUIRE(flex.size() == yoga.size());
    for (std::size_t i = 0; i < flex.size(); ++i) {
        INFO(name << ", widget " << i << ": flex (" << flex[i].min.x << ", " << flex[i].min.y << ", " << flex[i].width() << " x "
                  << flex[i].height() << "), yoga (" << yoga[i].min.x << ", " << yoga[i].min.y << ", " << yoga[i].width() << " x "
                  << yoga[i].height() << ")");
        CHECK(flex[i].min.x == doctest::Approx(yoga[i].min.x));
        CHECK(flex[i].min.y == doctest::Approx(yoga[i].min.y));
        CHECK(flex[i].width() == doctest::Approx(yoga[i].width()));
        CHECK(flex[i].height() == doctest::Approx(yoga[i].height()));
    }
}

Widget& sized(Widget& parent, Length w, Length h) {
    auto& e = parent.add<Widget>();
    e.style().width = w;
    e.style().height = h;
    return e;
}

} // namespace

TEST_CASE("Yoga lays out the same as the built-in engine") {
    // One scenario per style feature, each where CSS defines the result and both engines follow
    // it. (Where they differ, see "known differences" below.)
    const knit::Vec2 vp{300, 200};
    sameWithBothEngines("column stretch", vp, [](Widget& r) {
        sized(r, Length::autoLength(), px(30));
        sized(r, px(50), px(20));
    });
    sameWithBothEngines("row grow and shrink", vp, [](Widget& r) {
        r.style().flexDirection = FlexDirection::Row;
        auto& row = sized(r, px(260), px(40));
        row.style().flexDirection = FlexDirection::Row;
        for (float basis : {50.0f, 100.0f, 150.0f}) {
            auto& c = row.add<Widget>();
            c.style().flexBasis = px(basis); // 300 into 260: shrunk in proportion to basis
        }
        auto& grow = r.add<Widget>();
        grow.style().flexGrow = 2;
        auto& grow2 = r.add<Widget>();
        grow2.style().flexGrow = 1;
        grow2.style().flexBasis = px(0);
    });
    sameWithBothEngines("max sizes stop growth and the rest is shared", vp, [](Widget& r) {
        r.style().flexDirection = FlexDirection::Row;
        auto& a = r.add<Widget>();
        a.style().flexGrow = 1;
        a.style().maxWidth = px(60);
        auto& b = r.add<Widget>();
        b.style().flexGrow = 1;
        auto& c = sized(r, px(40), Length::autoLength());
        c.style().minHeight = px(50);
        c.style().maxHeight = px(80);
        c.style().alignSelf = Align::FlexStart;
    });
    sameWithBothEngines("padding, border, margin and gaps", vp, [](Widget& r) {
        r.style().setPadding(px(7));
        r.style().rowGap = 5;
        auto& box = r.add<Widget>();
        box.style().setPadding(px(4));
        box.style().borderLeftWidth = box.style().borderTopWidth = 2;
        box.style().setMargin(px(3));
        box.style().flexDirection = FlexDirection::Row;
        box.style().columnGap = 6;
        sized(box, px(20), px(20));
        sized(box, px(30), px(10)).style().setMargin(px(2));
        sized(r, px(40), px(15));
    });
    for (Justify j : {Justify::FlexStart, Justify::FlexEnd, Justify::Center, Justify::SpaceBetween, Justify::SpaceAround, Justify::SpaceEvenly}) {
        sameWithBothEngines("justify-content", vp, [j](Widget& r) {
            r.style().flexDirection = FlexDirection::Row;
            r.style().justifyContent = j;
            r.style().columnGap = 4;
            for (int i = 0; i < 3; ++i) sized(r, px(40), px(20));
        });
    }
    sameWithBothEngines("align-items and align-self", vp, [](Widget& r) {
        r.style().flexDirection = FlexDirection::Row;
        r.style().alignItems = Align::Center;
        sized(r, px(30), px(20));
        sized(r, px(30), Length::autoLength()).style().alignSelf = Align::Stretch;
        sized(r, px(30), px(20)).style().alignSelf = Align::FlexEnd;
        sized(r, px(30), px(20)).style().alignSelf = Align::FlexStart;
    });
    for (FlexDirection d : {FlexDirection::RowReverse, FlexDirection::ColumnReverse}) {
        sameWithBothEngines("reverse directions, with relative offsets", vp, [d](Widget& r) {
            r.style().flexDirection = d;
            r.style().setPadding(px(5));
            sized(r, px(40), px(30)).style().setMargin(px(4));
            auto& moved = sized(r, px(40), px(30));
            moved.style().top = px(-7);
            moved.style().left = pct(10);
        });
    }
    sameWithBothEngines("containers fit their content", vp, [](Widget& r) {
        r.style().alignItems = Align::FlexStart;
        auto& row = r.add<Widget>();
        row.style().flexDirection = FlexDirection::Row;
        row.style().setPadding(px(3));
        sized(row, px(25), px(15));
        sized(row, px(35), px(25));
        r.add<Label>("wrapped text in a narrow column").style().maxWidth = px(60);
    });
    sameWithBothEngines("labels wrap to the width they get", vp, [](Widget& r) {
        auto& column = sized(r, px(90), Length::autoLength());
        column.style().alignSelf = Align::FlexStart;
        column.add<Label>("the quick brown fox jumps over the lazy dog");
        column.add<Label>("short");
        auto& nowrap = column.add<Label>("no wrap here");
        nowrap.style().whiteSpace = WhiteSpace::NoWrap;
        nowrap.style().alignSelf = Align::FlexStart;
    });
    sameWithBothEngines("percentages", vp, [](Widget& r) {
        auto& box = sized(r, pct(50), pct(25));
        box.style().paddingLeft = pct(10);
        sized(box, pct(50), pct(50)).style().marginTop = pct(5);
        sized(r, px(100), Length::autoLength()).style().flexBasis = pct(30);
    });
    sameWithBothEngines("absolute boxes with insets, and display: none", vp, [](Widget& r) {
        r.style().setPadding(px(10));
        r.style().borderLeftWidth = 3;
        auto& a = sized(r, px(40), px(40));
        a.style().position = Position::Absolute;
        a.style().left = px(5);
        a.style().top = px(8);
        auto& b = sized(r, px(30), px(20));
        b.style().position = Position::Absolute;
        b.style().right = px(4);
        b.style().bottom = pct(10);
        auto& stretched = r.add<Widget>();
        stretched.style().position = Position::Absolute;
        stretched.style().left = px(20);
        stretched.style().right = px(20);
        stretched.style().top = px(50);
        stretched.style().height = px(10);
        auto& hidden = sized(r, px(50), px(50));
        hidden.style().display = Display::None;
        sized(hidden, px(10), px(10));
        sized(r, px(60), px(30));
    });
    sameWithBothEngines("nested split views", vp, [](Widget& r) {
        auto& outer = r.add<SplitView>(SplitView::Axis::Row).setWeights({3, 1});
        outer.add<Widget>();
        auto& inner = outer.add<SplitView>(SplitView::Axis::Column).setRatio(0.3f);
        inner.add<Widget>();
        inner.add<Widget>();
    });
}

TEST_CASE("known differences between the engines") {
    // Pinned so a change in either engine shows up here. Yoga is its own flexbox, close to CSS
    // but not equal; the built-in engine is a CSS subset with simplifications of its own.
    auto both = [](auto build, knit::Vec2 viewport, auto check) {
        for (int yoga = 0; yoga < 2; ++yoga) {
            Fixture f;
            f.doc.setLayoutEngine(yoga ? makeYogaLayoutEngine() : makeFlexLayoutEngine());
            build(f.root);
            f.doc.update(viewport);
            check(f.root, yoga == 1);
        }
    };

    SUBCASE("text too wide for its box: the built-in engine cuts the box, Yoga lets it overflow (as CSS does)") {
        both([](Widget& r) {
            auto& column = sized(r, px(30), px(50));
            column.style().alignItems = Align::FlexStart;
            column.add<Label>("unbreakable").style().whiteSpace = WhiteSpace::NoWrap; // 55 px
        }, {200, 100}, [](Widget& r, bool yoga) {
            CHECK(r.child(0).child(0).layout().width() == doctest::Approx(yoga ? 55.0f : 30.0f));
        });
    }
    SUBCASE("growing from a basis below the min size: Yoga starts from the min size, CSS from the basis") {
        both([](Widget& r) {
            r.style().flexDirection = FlexDirection::Row;
            for (float grow : {3.0f, 1.0f}) {
                auto& c = r.add<Widget>();
                c.style().flexGrow = grow;
                c.style().flexBasis = px(0);
                c.style().minWidth = px(40);
            }
        }, {400, 100}, [](Widget& r, bool yoga) {
            // CSS: 400 shared 3:1 (300 / 100), both above 40. Yoga: 40 each, then 320 shared 3:1.
            CHECK(r.child(0).layout().width() == doctest::Approx(yoga ? 280.0f : 300.0f));
        });
    }
    SUBCASE("a content-sized row too wide for its space: CSS shrinks the items, Yoga doesn't") {
        both([](Widget& r) {
            r.style().alignItems = Align::FlexStart; // the row is as wide as its content, up to 100
            auto& row = r.add<Widget>();
            row.style().flexDirection = FlexDirection::Row;
            for (int i = 0; i < 2; ++i) row.add<Widget>().style().flexBasis = px(80);
        }, {100, 100}, [](Widget& r, bool yoga) {
            CHECK(r.child(0).layout().width() == doctest::Approx(yoga ? 160.0f : 100.0f));
            CHECK(r.child(0).child(0).layout().width() == doctest::Approx(yoga ? 80.0f : 50.0f));
        });
    }
}

TEST_CASE("the engine can be switched at any time, both ways") {
    Fixture f;
    f.doc.setLayoutEngine(makeFlexLayoutEngine());
    f.root.style().flexDirection = FlexDirection::Row;
    auto& a = test::box(f.root, 50, 30);
    auto& b = f.root.add<Widget>();
    b.style().flexGrow = 1;
    auto& label = b.add<Label>("hello"); // 25 x 12.5 without a font
    f.doc.update({200, 100});
    checkRect(b.layout(), 50, 0, 150, 100);

    f.doc.setLayoutEngine(makeYogaLayoutEngine());
    f.doc.update({200, 100});
    checkRect(a.layout(), 0, 0, 50, 30);
    checkRect(b.layout(), 50, 0, 150, 100);
    checkRect(label.layout(), 0, 0, 150, 12.5f);
    CHECK(f.doc.stats().layoutsComputed > 0);

    f.doc.update({200, 100}); // nothing changed: no layout at all
    CHECK(f.doc.stats().layoutsComputed == 0);

    f.doc.setLayoutEngine(makeFlexLayoutEngine());
    f.doc.update({300, 100});
    checkRect(b.layout(), 50, 0, 250, 100);
}

TEST_CASE("Yoga: changes after the first layout") {
    Fixture f;
    f.doc.setLayoutEngine(makeYogaLayoutEngine());
    auto& row = f.root.add<Widget>();
    row.style().flexDirection = FlexDirection::Row;
    auto& label = row.add<Label>("abc"); // 15 px wide
    auto& box = test::box(row, 20, 20);
    f.doc.update({200, 100});
    checkRect(box.layout(), 15, 0, 20, 20);

    label.setText("abcdef"); // the measured leaf is dirtied, and so is everything that depends on it
    f.doc.update({200, 100});
    CHECK(f.doc.stats().measures > 0);
    checkRect(box.layout(), 30, 0, 20, 20);

    box.style().width = px(40); // a style change
    f.doc.update({200, 100});
    checkRect(box.layout(), 30, 0, 40, 20);

    auto& added = test::box(row, 10, 10); // children added, moved and removed
    f.doc.update({200, 100});
    checkRect(added.layout(), 70, 0, 10, 10);
    row.remove(label);
    f.doc.update({200, 100});
    checkRect(box.layout(), 0, 0, 40, 20);
    checkRect(added.layout(), 40, 0, 10, 10);

    auto& other = f.root.add<Widget>();
    other.append(row.detach(added));
    f.doc.update({200, 100});
    checkRect(added.layout(), 0, 0, 10, 10);
    CHECK(row.childCount() == 1);

    box.style().display = Display::None;
    f.doc.update({200, 100});
    checkRect(box.layout(), 0, 0, 0, 0);
    box.style().display = Display::Flex;
    f.doc.update({200, 100});
    checkRect(box.layout(), 0, 0, 40, 20);

    f.doc.update({200, 100});
    CHECK(f.doc.stats().measures == 0); // idle
}

TEST_CASE("Yoga does margin: auto") {
    Fixture f;
    f.doc.setLayoutEngine(makeYogaLayoutEngine());
    f.root.style().flexDirection = FlexDirection::Row;
    auto& left = test::box(f.root, 40, 20);
    auto& right = test::box(f.root, 40, 20);
    right.style().marginLeft = Length::autoLength(); // pushed to the far end
    auto& column = f.root.add<Widget>();
    column.style().width = px(60);
    auto& centred = test::box(column, 20, 20);
    centred.style().marginLeft = centred.style().marginRight = Length::autoLength();
    f.doc.update({300, 100});
    checkRect(left.layout(), 0, 0, 40, 20);
    checkRect(right.layout(), 200, 0, 40, 20);
    checkRect(column.layout(), 240, 0, 60, 100);
    checkRect(centred.layout(), 20, 0, 20, 20);
}

TEST_CASE("Yoga rounds to pixels when asked") {
    Fixture f;
    f.root.style().flexDirection = FlexDirection::Row;
    std::vector<Widget*> thirds;
    for (int i = 0; i < 3; ++i) {
        auto& w = f.root.add<Widget>();
        w.style().flexGrow = 1;
        thirds.push_back(&w);
    }
    f.doc.setLayoutEngine(makeYogaLayoutEngine());
    f.doc.update({100, 10});
    CHECK(thirds[0]->layout().width() == doctest::Approx(100.0f / 3.0f)); // no rounding by default

    f.doc.setLayoutEngine(makeYogaLayoutEngine({.pointScaleFactor = 1.0f}));
    f.doc.update({100, 10});
    float total = 0.0f;
    for (Widget* w : thirds) {
        CHECK(w->layout().width() == std::round(w->layout().width()));
        total += w->layout().width();
    }
    CHECK(total == 100.0f);
}

TEST_CASE("widgets moved between documents with different engines") {
    Document flexDoc;
    flexDoc.setLayoutEngine(makeFlexLayoutEngine());
    Document yogaDoc;
    yogaDoc.setLayoutEngine(makeYogaLayoutEngine());
    auto& panel = flexDoc.root().add<Widget>();
    panel.style().flexDirection = FlexDirection::Row;
    auto& a = test::box(panel, 30, 30);
    flexDoc.update({200, 100});

    yogaDoc.root().append(flexDoc.root().detach(panel)); // its engine state was the other kind
    yogaDoc.update({200, 100});
    checkRect(panel.layout(), 0, 0, 200, 30);
    checkRect(a.layout(), 0, 0, 30, 30);

    flexDoc.root().append(yogaDoc.root().detach(panel));
    flexDoc.update({100, 100});
    checkRect(panel.layout(), 0, 0, 100, 30);
}

TEST_CASE("the default engine for new documents can be chosen") {
    Document::setDefaultLayoutEngine([] { return makeYogaLayoutEngine(); });
    Document doc;
    auto& w = test::box(doc.root(), 20, 20);
    w.style().marginLeft = Length::autoLength();
    w.style().marginRight = Length::autoLength();
    doc.update({100, 100});
    checkRect(w.layout(), 40, 0, 20, 20); // centred: Yoga

    Document::setDefaultLayoutEngine({}); // back to the built-in engine
    Document other;
    auto& v = test::box(other.root(), 20, 20);
    v.style().marginLeft = Length::autoLength();
    other.update({100, 100});
    checkRect(v.layout(), 0, 0, 20, 20); // auto margins are 0 there

    test::restoreDefaultLayoutEngine(); // as the test run set it (--layout=yoga)
}
