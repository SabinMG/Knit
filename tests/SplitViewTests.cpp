#include <vector>

#include "Helpers.hpp"

using namespace knit::retained;
using namespace knit::retained::test;

namespace {

/// Font-less markup under a Sim's root; two frames so markup-added children get their weights.
template <class T>
T& load(Sim& sim, const char* markup, const char* name) {
    const auto tpl = Template::fromString(markup);
    CHECK(tpl->diagnostics().empty());
    CHECK(tpl->instantiate(sim.doc.root()).empty());
    sim.frame();
    sim.frame();
    T* found = sim.doc.root().find<T>(name);
    REQUIRE(found != nullptr);
    return *found;
}

} // namespace

TEST_CASE("a split view sizes children by weight and resizes them by dragging the gap") {
    Sim sim;
    auto& outer = load<SplitView>(sim, R"(<ui>
        <SplitView name="outer" axis="row" weights="3 1">
            <Widget name="left"/>
            <SplitView name="inner" axis="column" ratio="0.25">
                <Widget name="top"/>
                <Widget name="bottom"/>
            </SplitView>
        </SplitView></ui>)", "outer");
    auto& left = *sim.doc.root().find<Widget>("left");
    auto& inner = *sim.doc.root().find<SplitView>("inner");
    auto& top = *sim.doc.root().find<Widget>("top");

    // The built-in theme: 4px gaps, the split view fills the root.
    REQUIRE(outer.weights().size() == 2);
    CHECK(outer.weights()[0] == doctest::Approx(0.75f));
    CHECK(left.globalRect().width() == doctest::Approx(396.0f * 0.75f));
    CHECK(inner.globalRect().width() == doctest::Approx(396.0f * 0.25f));
    CHECK(top.globalRect().height() == doctest::Approx(296.0f * 0.25f));

    const float gapX = left.globalRect().max.x + 2.0f;
    CHECK(outer.gapAt({gapX, 150.0f}) == 0);
    CHECK(outer.gapAt({100.0f, 150.0f}) == -1);

    std::vector<float> saved;
    outer.onResize([&](const std::vector<float>& w) { saved = w; });
    sim.move(gapX, 150.0f);
    CHECK(sim.doc.output().cursor == knit::Cursor::ResizeH);
    sim.down();
    sim.move(gapX - 50.0f, 150.0f);
    CHECK(left.globalRect().width() == doctest::Approx(297.0f - 50.0f));
    CHECK(saved.empty()); // only when the drag ends
    sim.up();
    REQUIRE(saved.size() == 2);
    CHECK(saved[0] + saved[1] == doctest::Approx(1.0f));
    CHECK(saved[0] == doctest::Approx(247.0f / 396.0f));

    // Over a child: arrow cursor, and pressing there does not resize.
    sim.move(100.0f, 150.0f);
    CHECK(sim.doc.output().cursor == knit::Cursor::Arrow);
    sim.down();
    sim.move(10.0f, 150.0f);
    sim.up();
    CHECK(left.globalRect().width() == doctest::Approx(247.0f));

    // Never below the minimum size.
    sim.move(left.globalRect().max.x + 2.0f, 150.0f);
    sim.down();
    sim.move(-500.0f, 150.0f);
    sim.up();
    CHECK(left.globalRect().width() == doctest::Approx(outer.minPaneSize()));

    // The nested column split resizes on its own gap without moving the outer one.
    const float outerWidth = left.globalRect().width();
    const float gapY = top.globalRect().max.y + 2.0f;
    const float x = inner.globalRect().center().x;
    sim.move(x, gapY);
    CHECK(sim.doc.output().cursor == knit::Cursor::ResizeV);
    sim.down();
    sim.move(x, gapY + 30.0f);
    sim.up();
    CHECK(top.globalRect().height() == doctest::Approx(296.0f * 0.25f + 30.0f));
    CHECK(left.globalRect().width() == doctest::Approx(outerWidth));
}

TEST_CASE("a split view built in code: weights for children added later, axis switch") {
    Sim sim;
    auto& split = sim.doc.root().add<SplitView>(SplitView::Axis::Column).setWeights({1, 3});
    auto& a = split.add<Widget>();
    auto& b = split.add<Widget>();
    auto& c = split.add<Widget>(); // no weight given: gets the average
    sim.frame();
    sim.frame();
    REQUIRE(split.weights().size() == 3);
    CHECK(split.weights()[0] == doctest::Approx(1.0f / 6.0f));
    CHECK(split.weights()[2] == doctest::Approx(2.0f / 6.0f));
    CHECK(a.globalRect().height() == doctest::Approx(292.0f / 6.0f));
    CHECK(b.globalRect().height() == doctest::Approx(292.0f * 3.0f / 6.0f));
    CHECK(c.globalRect().width() == doctest::Approx(400.0f));

    split.setAxis(SplitView::Axis::Row);
    sim.frame();
    CHECK(split.hasClass("knit-split-view--row"));
    CHECK(!split.hasClass("knit-split-view--column"));
    CHECK(a.globalRect().width() == doctest::Approx(392.0f / 6.0f));
    CHECK(a.globalRect().height() == doctest::Approx(300.0f));
}

TEST_CASE("split view markup attributes reject bad values") {
    Document doc;
    const auto tpl = Template::fromString(R"(<ui><SplitView axis="diagonal" weights="a b"/><SplitView ratio="2"/></ui>)");
    CHECK(tpl->instantiate(doc.root()).size() == 3);
}

TEST_CASE("a split view never lays a child out below the minimum size") {
    Sim sim;
    auto& split = sim.doc.root().add<SplitView>().setWeights({1, 9}).setMinPaneSize(100.0f);
    auto& side = split.add<Widget>();
    auto& main = split.add<Widget>();
    sim.frame();
    sim.frame();
    CHECK(side.globalRect().width() == doctest::Approx(100.0f)); // 1/10 of 396 would be 39.6
    CHECK(main.globalRect().width() == doctest::Approx(296.0f));
}
