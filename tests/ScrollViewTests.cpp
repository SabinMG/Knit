#include "Helpers.hpp"

using namespace knit::retained;
using knit::retained::test::box;
using knit::retained::test::Sim;
using knit::DrawData;
using knit::Key;
using knit::Rect;

namespace {

/// A 100×100 scroll view at the top-left holding ten 30 px rows (300 px of content).
struct ScrollFixture : Sim {
    ScrollView& view;
    std::vector<Widget*> rows;
    ScrollFixture() : view(doc.root().add<ScrollView>()) {
        view.style().width = px(100);
        view.style().height = px(100);
        for (int i = 0; i < 10; ++i) rows.push_back(&box(view.contentContainer(), 100, 30));
        doc.update(size);
    }
    void wheel(float notches) {
        in.wheel = {0, notches};
        frame();
    }
};

} // namespace

TEST_CASE("scroll view: range, wheel, clamping and moved children") {
    ScrollFixture f;
    CHECK(f.view.maxScrollOffset() == doctest::Approx(200));
    CHECK(f.rows[0]->parent() == &f.view.contentContainer());

    f.move(50, 50);
    f.wheel(-1); // wheel towards the user: content moves up
    CHECK(f.view.scrollOffset() == doctest::Approx(40));
    CHECK(f.rows[0]->globalRect().min.y == doctest::Approx(-40));
    CHECK(f.doc.stats().layoutsComputed == 0); // scrolling doesn't relayout
    f.wheel(-10);
    CHECK(f.view.scrollOffset() == doctest::Approx(200)); // clamped
    f.wheel(3);
    CHECK(f.view.scrollOffset() == doctest::Approx(80));

    // Picking follows the scrolled positions and respects the viewport clip.
    CHECK(f.doc.pick({50, 5}) == f.rows[2]); // row 2 spans 60..90, shown at -20..10
    CHECK(f.doc.pick({50, 150}) != f.rows[7]); // below the view: clipped

    // Shrinking the content clamps the offset.
    for (int i = 9; i >= 4; --i) f.rows[static_cast<std::size_t>(i)]->removeFromParent();
    f.doc.update(f.size);
    CHECK(f.view.maxScrollOffset() == doctest::Approx(20));
    CHECK(f.view.scrollOffset() == doctest::Approx(20));
}

TEST_CASE("scroll view: the bar drags, and lets clicks through when nothing overflows") {
    ScrollFixture f;
    const Widget& bar = f.view.child(1);
    CHECK(bar.hasClass("knit-scroll-view__scrollbar"));
    const Rect r = bar.globalRect();
    f.move(r.center().x, r.min.y + 5); // on the thumb (top third of the track)
    f.down();
    f.move(r.center().x, r.min.y + 5 + (r.height() - r.height() / 3.0f) * 0.5f); // half the range
    f.up();
    CHECK(f.view.scrollOffset() == doctest::Approx(100).epsilon(0.05));

    ScrollFixture g;
    for (int i = 9; i >= 2; --i) g.rows[static_cast<std::size_t>(i)]->removeFromParent();
    g.doc.update(g.size);
    CHECK(g.view.maxScrollOffset() == 0.0f);
    const Rect br = g.view.child(1).globalRect();
    CHECK(g.doc.pick({br.center().x, 10}) == g.rows[0]); // the bar isn't hit
}

TEST_CASE("nested scroll views pass the wheel on only at their ends") {
    Sim s;
    auto& outer = s.doc.root().add<ScrollView>();
    outer.style().width = px(100);
    outer.style().height = px(100);
    auto& inner = outer.contentContainer().add<ScrollView>();
    inner.style().height = px(50);
    box(inner.contentContainer(), 100, 90); // inner can scroll 40
    box(outer.contentContainer(), 100, 200);  // outer can scroll 150
    s.doc.update(s.size);
    s.move(50, 25);
    s.in.wheel = {0, -1};
    s.frame();
    CHECK(inner.scrollOffset() == doctest::Approx(40));
    CHECK(outer.scrollOffset() == 0.0f);
    s.in.wheel = {0, -1};
    s.frame(); // inner is at its end: the outer view scrolls
    CHECK(outer.scrollOffset() == doctest::Approx(40));
}

TEST_CASE("scroll into view") {
    ScrollFixture f;
    f.view.scrollIntoView(*f.rows[5]); // 150..180
    CHECK(f.view.scrollOffset() == doctest::Approx(80));
    f.doc.update(f.size);
    f.view.scrollIntoView(*f.rows[1]);
    CHECK(f.view.scrollOffset() == doctest::Approx(30));
}

TEST_CASE("paint reuses cached geometry when scrolling and when siblings move") {
    ScrollFixture f;
    for (Widget* r : f.rows) r->style().backgroundColor = knit::Color{200, 0, 0, 255};
    f.doc.update(f.size);
    const DrawData& d = f.doc.paint();
    const std::size_t indices = d.totalIndices();
    const float y0 = d.lists[0]->vertices()[d.lists[0]->vertices().size() - 1].pos.y;

    f.move(50, 50);
    f.wheel(-1);
    f.doc.paint();
    // The scroll bar's thumb, plus row 4, seen for the first time (hidden rows aren't recorded).
    CHECK(f.doc.stats().widgetsRepainted == 2);
    CHECK(f.doc.paint().totalIndices() == indices); // as many rows in view as before
    (void)y0;
    // Back up over rows already recorded: only the thumb is recorded again.
    f.wheel(1);
    f.doc.paint();
    CHECK(f.doc.stats().widgetsRepainted == 1);

    // One row changes colour: only it is recorded again.
    f.rows[3]->style().backgroundColor = knit::Color{0, 0, 200, 255};
    f.doc.update(f.size);
    f.doc.paint();
    CHECK(f.doc.stats().widgetsRepainted == 1);

    // A row above others grows: the rows below move, but are copied, not recorded again.
    f.rows[0]->style().height = px(60);
    f.doc.update(f.size);
    f.doc.paint();
    CHECK(f.doc.stats().widgetsRepainted <= 3); // row 0, and the bar (and its view if resized)
    CHECK(f.doc.stats().widgetsReused + f.doc.stats().widgetsCulled >= 9); // copied, or out of view
}

TEST_CASE("paint skips widgets outside their clip, and draws them once they scroll in") {
    ScrollFixture f; // 100 px view, ten 30 px rows: rows 0–3 visible
    for (Widget* r : f.rows) r->style().backgroundColor = knit::Color{200, 0, 0, 255};
    f.doc.update(f.size);
    f.doc.paint();
    CHECK(f.doc.stats().widgetsCulled == 6);

    // A hidden row changes colour: nothing visible changes, and it stays waiting.
    f.rows[9]->style().backgroundColor = knit::Color{0, 200, 0, 255};
    f.doc.update(f.size);
    f.doc.paint();
    CHECK(f.doc.stats().widgetsRepainted == 0);

    // Scrolled to the end it is drawn, in its new colour.
    f.view.setScrollOffset(1000);
    f.doc.update(f.size);
    const DrawData& d = f.doc.paint();
    CHECK(f.doc.stats().widgetsCulled == 6); // rows 0–5 are now above the view
    bool green = false;
    for (const auto& v : d.lists[0]->vertices()) green = green || (v.color.g == 200 && v.color.r == 0);
    CHECK(green);
}
