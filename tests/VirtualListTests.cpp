#include <string>
#include <vector>

#include "Helpers.hpp"

using namespace knit::retained;
using namespace knit::retained::test;

namespace {

/// A list of `count` labels "item N" in a 400×300 Sim; counts binds.
struct V : Sim {
    VirtualList& list;
    int binds = 0;
    explicit V(std::size_t count, float itemWidth = 0.0f)
        : list(doc.root().add<VirtualList>()) {
        list.style().height = px(300);
        list.setItemHeight(20).setItemWidth(itemWidth);
        list.setItems([] { return std::make_unique<Label>(); },
                      [this](Widget& w, std::size_t i) {
                          static_cast<Label&>(w).setText("item " + std::to_string(i));
                          ++binds;
                      });
        list.setItemCount(count);
        frame();
    }
    std::string text(std::size_t i) {
        Widget* w = list.itemWidget(i);
        return w ? static_cast<Label*>(w)->text() : std::string("<none>");
    }
};

} // namespace

TEST_CASE("VirtualList makes widgets only for the rows in view") {
    V v(100000);
    // 300 px / 20 px = 15 rows in view, + 2 rows of overscan below (none above at the top).
    CHECK(v.list.widgetCount() == 17);
    CHECK(v.list.realizedRange() == std::pair<std::size_t, std::size_t>{0, 17});
    CHECK(v.text(0) == "item 0");
    CHECK(v.text(16) == "item 16");
    CHECK(v.list.itemWidget(17) == nullptr);
    // The content is as tall as all rows, so the bar and scroll range are right.
    CHECK(v.list.contentContainer().globalRect().height() == doctest::Approx(2000000.0f));
    CHECK(v.list.maxScrollOffset() == doctest::Approx(2000000.0f - 300.0f));
    // Items are placed at their row.
    CHECK(v.list.itemWidget(3)->globalRect().min.y == doctest::Approx(v.list.globalRect().min.y + 60.0f));
    CHECK(v.list.itemWidget(3)->globalRect().width() == doctest::Approx(v.list.contentContainer().contentRect().width()));
}

TEST_CASE("VirtualList reuses widgets as it scrolls, in the same frame") {
    V v(100000);
    const std::size_t made = v.list.widgetCount();
    v.list.setScrollOffset(20.0f * 50000);
    v.frame();
    CHECK(v.list.widgetCount() <= made + 2); // overscan above now too
    CHECK(v.text(50000) == "item 50000");
    CHECK(v.list.itemWidget(0) == nullptr);
    const Rect row = v.list.itemWidget(50000)->globalRect();
    CHECK(row.min.y == doctest::Approx(v.list.globalRect().min.y));

    // Wheel: the rows that come into view exist in the frame that scrolled.
    v.move(100, 100);
    v.in.wheel = {0, -3}; // towards the user: content moves up
    v.frame();
    const float offset = v.list.scrollOffset();
    CHECK(offset > 20.0f * 50000);
    const auto firstVisible = static_cast<std::size_t>(offset / 20.0f);
    REQUIRE(v.list.itemWidget(firstVisible) != nullptr);
    REQUIRE(v.list.itemWidget(firstVisible + 14) != nullptr);
    CHECK(v.list.itemWidget(firstVisible + 14)->globalRect().max.y <= v.list.globalRect().max.y + 20.0f);
    CHECK(v.list.widgetCount() <= made + 2);
}

TEST_CASE("VirtualList grid: columns from the item width, rows from the height") {
    V v(1000, 100.0f);
    v.list.setGap(10);
    v.frame();
    const float width = v.list.contentContainer().contentRect().width();
    const auto expected = static_cast<std::size_t>((width + 10.0f) / 110.0f);
    CHECK(v.list.columns() == expected);
    const Rect a = v.list.itemWidget(0)->globalRect(), b = v.list.itemWidget(1)->globalRect();
    CHECK(b.min.x - a.min.x == doctest::Approx(110.0f));
    const Rect next = v.list.itemWidget(expected)->globalRect(); // first of the second row
    CHECK(next.min.x == doctest::Approx(a.min.x));
    CHECK(next.min.y - a.min.y == doctest::Approx(30.0f));
    // Narrower: fewer columns, the same items re-placed.
    v.list.style().width = px(250);
    v.frame();
    CHECK(v.list.columns() == 2);
    CHECK(v.list.itemWidget(2)->globalRect().min.x == doctest::Approx(a.min.x));
}

TEST_CASE("VirtualList: count changes, refresh, indexOf, scrollToIndex") {
    V v(10);
    CHECK(v.list.realizedRange().second == 10);
    v.list.setItemCount(3);
    v.frame();
    CHECK(v.list.realizedRange().second == 3);
    CHECK(v.list.itemWidget(5) == nullptr);
    int shown = 0;
    v.list.forEachItem([&](Widget& w, std::size_t) { shown += w.computedStyle().display == Display::None ? 0 : 1; });
    CHECK(shown == 3);
    v.doc.root().forEach([&](Widget& w) { // spare widgets are hidden
        if (w.hasClass("knit-virtual-list__item") && !v.list.indexOf(w)) CHECK(w.computedStyle().display == Display::None);
    });

    const int before = v.binds;
    v.list.refresh();
    CHECK(v.binds == before + 3);
    v.list.refreshItem(1);
    CHECK(v.binds == before + 4);
    CHECK(v.list.indexOf(*v.list.itemWidget(2)) == 2u);
    CHECK_FALSE(v.list.indexOf(v.doc.root()));

    v.list.setItemCount(5000);
    v.list.scrollToIndex(4000);
    v.frame();
    REQUIRE(v.list.itemWidget(4000) != nullptr);
    const Rect r = v.list.itemWidget(4000)->globalRect();
    CHECK(r.min.y >= v.list.globalRect().min.y);
    CHECK(r.max.y <= v.list.globalRect().max.y);
    v.list.scrollToIndex(0);
    v.frame();
    CHECK(v.list.scrollOffset() == 0.0f);
}

TEST_CASE("VirtualList: idle frames do no work; markup attributes") {
    V v(100000);
    v.frame();
    v.frame();
    CHECK(v.doc.stats().layoutsComputed == 0);
    CHECK(v.doc.stats().stylesResolved == 0);

    Sim s;
    auto ui = Template::fromString(R"(<ui><VirtualList name="l" item-height="30" item-width="80" gap="4" overscan="1"/></ui>)");
    CHECK(ui->instantiate(s.doc.root()).empty());
    auto* l = s.doc.root().find<VirtualList>("l");
    REQUIRE(l);
    CHECK(l->itemHeight() == 30.0f);
    CHECK(l->itemWidth() == 80.0f);
}

TEST_CASE("VirtualList: new item factories replace the old widgets") {
    V v(100);
    v.list.setItems([] { return std::make_unique<Button>(); },
                    [](Widget& w, std::size_t i) { static_cast<Button&>(w).setText("b" + std::to_string(i)); });
    v.frame();
    int labels = 0, buttons = 0;
    v.list.contentContainer().forEach([&](Widget& w) {
        if (&w == &v.list.contentContainer()) return;
        if (dynamic_cast<Button*>(&w)) ++buttons;
        else if (dynamic_cast<Label*>(&w) && w.parent() == &v.list.contentContainer()) ++labels;
    });
    CHECK(labels == 0);
    CHECK(buttons == 17);
    CHECK(static_cast<Button*>(v.list.itemWidget(4))->text() == "b4");
}
