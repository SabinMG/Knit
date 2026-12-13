#include <filesystem>

#include "Helpers.hpp"
#include "knit/Font.hpp"

using namespace knit::retained;
using knit::Color;
using knit::DrawData;
using knit::Rect;
using knit::Vec2;

namespace {
/// Bounding box of every vertex in the draw data.
Rect bounds(const DrawData& d) {
    Rect r{{1e9f, 1e9f}, {-1e9f, -1e9f}};
    for (const auto* list : d.lists)
        for (const auto& v : list->vertices()) {
            r.min.x = std::min(r.min.x, v.pos.x);
            r.min.y = std::min(r.min.y, v.pos.y);
            r.max.x = std::max(r.max.x, v.pos.x);
            r.max.y = std::max(r.max.y, v.pos.y);
        }
    return r;
}
} // namespace

TEST_CASE("paint draws backgrounds and reuses geometry on idle frames") {
    Document doc;
    auto& panel = doc.root().add<Widget>();
    panel.style().width = px(40);
    panel.style().height = px(20);
    panel.style().marginLeft = px(10);
    panel.style().backgroundColor = Color{255, 0, 0, 255};

    doc.update({100, 100});
    const DrawData& d = doc.paint();
    CHECK(doc.stats().widgetsRepainted == 2);
    REQUIRE(d.totalIndices() > 0);
    const Rect b = bounds(d);
    CHECK(b.min.x == doctest::Approx(10).epsilon(0.05)); // AA fringe may add ~0.5 px
    CHECK(b.max.x == doctest::Approx(50).epsilon(0.05));
    CHECK(d.displaySize == Vec2{100, 100});
    const std::size_t indices = d.totalIndices();

    doc.update({100, 100});
    doc.paint();
    CHECK(doc.stats().widgetsRepainted == 0); // nothing changed: previous geometry reused
    CHECK(doc.paint().totalIndices() == indices);

    panel.style().backgroundColor = Color{0, 255, 0, 255}; // paint-only change
    doc.update({100, 100});
    CHECK(doc.stats().layoutsComputed == 0);
    doc.paint();
    CHECK(doc.stats().widgetsRepainted == 1); // only the panel; the root's geometry is reused
    CHECK(doc.stats().widgetsReused == 1);
    CHECK(d.lists[0]->vertices()[0].color.g == 255);
}

TEST_CASE("hidden, transparent and zero-opacity elements draw nothing") {
    Document doc;
    auto& a = doc.root().add<Widget>();
    a.style().height = px(10);
    doc.update({100, 100});
    CHECK(doc.paint().totalIndices() == 0); // no background colour

    a.style().backgroundColor = Color{255, 255, 255, 255};
    a.style().opacity = 0.0f;
    doc.update({100, 100});
    CHECK(doc.paint().totalIndices() == 0);

    a.style().opacity = 0.5f;
    doc.update({100, 100});
    const DrawData& d = doc.paint();
    REQUIRE(d.totalIndices() > 0);
    CHECK(d.lists[0]->vertices()[0].color.a < 200); // faded

    a.style().visibility = Visibility::Hidden;
    doc.update({100, 100});
    CHECK(doc.paint().totalIndices() == 0);
}

TEST_CASE("overflow: hidden clips children to the padding box") {
    Document doc;
    auto& clip = doc.root().add<Widget>();
    clip.style().width = px(50);
    clip.style().height = px(50);
    clip.style().setBorderWidth(2);
    clip.style().overflow = Overflow::Hidden;
    auto& big = clip.add<Widget>();
    big.style().height = px(200);
    big.style().backgroundColor = Color{255, 255, 255, 255};
    doc.update({100, 100});
    const DrawData& d = doc.paint();
    REQUIRE(!d.lists[0]->commands().empty());
    const Rect c = d.lists[0]->commands().back().clip;
    CHECK(c.min.x == doctest::Approx(2));
    CHECK(c.max.y == doctest::Approx(48));
}

TEST_CASE("scale multiplies paint, not layout") {
    Document doc;
    doc.setScale(2.0f);
    auto& a = doc.root().add<Widget>();
    a.style().width = px(10);
    a.style().height = px(10);
    a.style().backgroundColor = Color{255, 255, 255, 255};
    doc.update({100, 50});
    CHECK(a.layout().width() == doctest::Approx(10));
    const DrawData& d = doc.paint();
    CHECK(d.displaySize == Vec2{200, 100});
    CHECK(bounds(d).max.x == doctest::Approx(20).epsilon(0.05));
}

TEST_CASE("labels draw text aligned in their content box") {
    knit::FontAtlas atlas;
    const auto path = std::filesystem::path(KNIT_TEST_FONT_DIR) / "Inter-Regular.ttf";
    knit::Font* font = atlas.addFontFromFile(path, 16.0f);
    REQUIRE(font);

    Document doc;
    doc.setFontAtlas(&atlas);
    doc.setFont(font);
    auto& l = doc.root().add<Label>("Hi");
    l.style().fontSize = 16.0f;
    l.style().height = px(40);
    l.style().textAlign = TextAlign::Right;
    l.style().verticalAlign = VerticalAlign::Middle;
    doc.update({200, 100});
    const DrawData& d = doc.paint();
    REQUIRE(d.totalIndices() > 0);
    CHECK(d.atlas == &atlas);
    const Rect b = bounds(d);
    CHECK(b.max.x <= 200.5f);
    CHECK(b.min.x > 200.0f - font->measure("Hi") - 2.0f); // right-aligned
    CHECK(b.min.y > 5.0f);                                 // vertically centred, not at the top
    CHECK(b.max.y < 35.0f);

    l.setText("Hello"); // text change repaints
    doc.update({200, 100});
    doc.paint();
    CHECK(doc.stats().widgetsRepainted > 0);
}

TEST_CASE("a font resolver picks fonts per size and style") {
    knit::FontAtlas atlas;
    const auto dir = std::filesystem::path(KNIT_TEST_FONT_DIR);
    knit::Font* regular = atlas.addFontFromFile(dir / "Inter-Regular.ttf", 12.0f);
    knit::Font* bold = atlas.addFontFromFile(dir / "Inter-SemiBold.ttf", 24.0f);
    REQUIRE(regular);
    REQUIRE(bold);

    Document doc;
    doc.setFontResolver([&](float size, FontWeight weight, FontStyle) {
        return (weight >= FontWeight::SemiBold || size > 20.0f) ? bold : regular;
    });
    CHECK(doc.fontFor(12.0f) == regular);
    CHECK(doc.fontFor(12.0f, FontWeight::Bold) == bold);
    auto& title = doc.root().add<Label>("Title");
    title.style().fontSize = 24.0f;
    title.style().alignSelf = Align::FlexStart;
    doc.update({300, 100});
    CHECK(title.layout().width() == doctest::Approx(bold->measure("Title")));
}
