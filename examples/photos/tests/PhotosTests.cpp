// Headless checks of knit_photos: the real markup, style sheet and Photos.cpp, driven with
// simulated clicks and keys (no window, no fonts).

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>
#include "Helpers.hpp"
#include "Photos.hpp"

using namespace knit::retained;
using knit::retained::test::Sim;
using knit::Key;

namespace {

/// Pictures of known shapes, at a tenth of their size (the thumbnail takes the pixels' aspect).
std::vector<photos::Photo> shapes(std::initializer_list<knit::Vec2> sizes) {
    std::vector<photos::Photo> out;
    int i = 0;
    for (knit::Vec2 s : sizes) {
        photos::Photo p;
        p.title = "P" + std::to_string(i++);
        p.pixels.width = static_cast<int>(s.x / 10);
        p.pixels.height = static_cast<int>(s.y / 10);
        p.pixels.pixels.assign(static_cast<std::size_t>(p.pixels.width * p.pixels.height * 4), 200);
        p.size = s;
        out.push_back(std::move(p));
    }
    return out;
}

struct P : Sim {
    photos::PhotosApp app;
    explicit P(std::vector<photos::Photo> pictures, knit::Vec2 window = {1000, 700})
        : app(doc, KNIT_PHOTOS_DIR, std::move(pictures)) {
        size = window;
        step();
        step();
    }
    void step() { app.layoutFor(size.x); frame(); }
    Widget& w(const std::string& n) { Widget* x = doc.root().find(n); REQUIRE_MESSAGE(x, n); return *x; }
    std::string text(const char* n) { return doc.root().find<Label>(n)->text(); }
    bool viewerOpen() { return !w("viewer").hasClass("hidden"); }
};

} // namespace

TEST_CASE("no diagnostics; the grid has as many columns as fit") {
    P p(photos::samplePhotos(8));
    for (auto& d : p.app.diagnostics()) MESSAGE(d.message);
    CHECK(p.app.diagnostics().empty());
    // 1000 wide: (1000 - 48 + 14) / (220 + 14) = 4.1 → 4 columns.
    CHECK(p.app.columnCount() == 4);
    CHECK(p.w("grid").childCount() == 4);
    CHECK(p.text("count") == "8 pictures");
    CHECK(p.w("empty").hasClass("hidden"));

    p.size = {520, 700}; // narrower: (520 - 48 + 14) / 234 = 2.07 → 2 columns, every tile still there
    p.step();
    CHECK(p.app.columnCount() == 2);
    std::size_t tiles = 0;
    for (std::size_t c = 0; c < p.w("grid").childCount(); ++c) tiles += p.w("grid").child(c).childCount();
    CHECK(tiles == 8);
}

TEST_CASE("each picture goes into the shortest column, and tiles keep the picture's shape") {
    // Window for 2 columns. A tall picture first: the next three all fit beside it.
    P p(shapes({{100, 300}, {100, 100}, {100, 100}, {100, 100}}), {560, 700});
    REQUIRE(p.app.columnCount() == 2);
    Widget& left = p.w("grid").child(0);
    Widget& right = p.w("grid").child(1);
    CHECK(left.childCount() == 1);
    CHECK(right.childCount() == 3);
    CHECK(right.child(0).name() == "tile-1");
    // Tiles are laid out with the aspect ratio of their picture.
    Image* tallThumb = nullptr;
    left.child(0).forEach([&](Widget& x) { if (auto* i = dynamic_cast<Image*>(&x)) tallThumb = i; });
    REQUIRE(tallThumb);
    CHECK(tallThumb->globalRect().size().y == doctest::Approx(tallThumb->globalRect().size().x * 3.0f).epsilon(0.02));
}

TEST_CASE("click a picture for the full view; next, back, keys and close") {
    P p(photos::samplePhotos(5));
    CHECK_FALSE(p.viewerOpen());
    p.click(p.w("tile-2"));
    CHECK(p.viewerOpen());
    CHECK(p.app.current() == 2u);
    CHECK(p.text("viewer-index") == "3 / 5");

    p.click(p.w("viewer-next"));
    CHECK(p.app.current() == 3u);
    p.key(Key::Right);
    CHECK(p.app.current() == 4u);
    CHECK_FALSE(p.w("viewer-next").enabled()); // the last one
    p.key(Key::Right);
    CHECK(p.app.current() == 4u);
    p.click(p.w("viewer-prev"));
    p.key(Key::Left);
    CHECK(p.app.current() == 2u);
    p.key(Key::Home);
    CHECK(p.app.current() == 0u);
    CHECK_FALSE(p.w("viewer-prev").enabled());
    p.key(Key::End);
    CHECK(p.text("viewer-index") == "5 / 5");

    p.key(Key::Escape);
    CHECK_FALSE(p.viewerOpen());
    CHECK_FALSE(p.app.current());
    p.click(p.w("tile-0"));
    p.click(p.w("viewer-close"));
    CHECK_FALSE(p.viewerOpen());
}

TEST_CASE("the full view covers the grid") {
    P p(photos::samplePhotos(4));
    p.app.open(1);
    p.step();
    // A click where a tile is underneath hits the viewer, not the tile.
    const knit::Rect tile = p.w("tile-0").globalRect();
    CHECK(p.doc.pick(tile.min + tile.size() * 0.5f) != &p.w("tile-0"));
    CHECK(p.w("viewer").globalRect().size().x == p.size.x);
    CHECK(p.w("viewer").globalRect().size().y == p.size.y);
}

TEST_CASE("no pictures: a message instead of the grid") {
    P p({});
    CHECK_FALSE(p.w("empty").hasClass("hidden"));
    CHECK(p.text("count") == "0 pictures");
}
