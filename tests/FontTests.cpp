#include <doctest/doctest.h>

#include "knit/DrawList.hpp"
#include "knit/Font.hpp"

using namespace knit;

TEST_CASE("fonts load, measure and hit-test") {
    FontAtlas atlas;
    Font* f = atlas.addFontFromFile(KNIT_TEST_FONT_DIR "/Inter-Regular.ttf", 16.0f);
    REQUIRE(f != nullptr);
    CHECK(f->size() == doctest::Approx(16.0f));
    CHECK(f->lineHeight() > 16.0f); // em size; ascent + descent is larger
    const float w = f->measure("Hello");
    CHECK(w > 20.0f);
    CHECK(f->measure("Hello world") > w);
    CHECK(f->hitTest("Hello", -5.0f) == 0);
    CHECK(f->hitTest("Hello", 1000.0f) == 5);
    const std::size_t mid = f->hitTest("Hello", w * 0.5f);
    CHECK(mid > 0);
    CHECK(mid < 5);
}

TEST_CASE("glyphs rasterise on demand and bump the atlas version") {
    FontAtlas atlas;
    Font* f = atlas.addFontFromFile(KNIT_TEST_FONT_DIR "/Inter-Regular.ttf", 16.0f);
    REQUIRE(f);
    const auto v0 = atlas.version();
    const Glyph& g = f->glyph(U'A');
    CHECK(g.visible);
    CHECK(atlas.version() > v0);
    const auto v1 = atlas.version();
    (void)f->glyph(U'A');
    CHECK(atlas.version() == v1);
    CHECK_FALSE(f->glyph(U' ').visible);
    CHECK(f->glyph(U' ').advance > 0.0f);
    // A code point the font lacks falls back instead of failing.
    CHECK(f->glyph(U'\U0001F600').advance > 0.0f);
}

TEST_CASE("the atlas grows instead of failing") {
    FontAtlas atlas;
    Font* f = atlas.addFontFromFile(KNIT_TEST_FONT_DIR "/Inter-Regular.ttf", 64.0f);
    REQUIRE(f);
    const int h0 = atlas.height();
    for (char32_t c = 0x20; c < 0x250; ++c) (void)f->glyph(c);
    CHECK(atlas.height() > h0);
    CHECK(atlas.pixels().size() == static_cast<std::size_t>(atlas.width() * atlas.height()));
}

TEST_CASE("scale changes the pixel size") {
    FontAtlas atlas;
    Font* f = atlas.addFontFromFile(KNIT_TEST_FONT_DIR "/Inter-Regular.ttf", 15.0f);
    REQUIRE(f);
    const float w1 = f->measure("Scale");
    atlas.setScale(2.0f);
    CHECK(f->size() == doctest::Approx(30.0f));
    CHECK(f->measure("Scale") == doctest::Approx(w1 * 2.0f).epsilon(0.1));
}

TEST_CASE("bad font data is rejected") {
    FontAtlas atlas;
    const std::uint8_t junk[] = {1, 2, 3, 4, 5, 6, 7, 8};
    CHECK(atlas.addFontFromMemory(junk, 12.0f) == nullptr);
    CHECK_FALSE(atlas.lastError().empty());
    CHECK(atlas.addFontFromFile("/nonexistent/font.ttf", 12.0f) == nullptr);
}

TEST_CASE("text draws one quad per visible glyph and ellipsises") {
    FontAtlas atlas;
    Font* f = atlas.addFontFromFile(KNIT_TEST_FONT_DIR "/Inter-Regular.ttf", 16.0f);
    REQUIRE(f);
    DrawList l;
    l.reset({{0, 0}, {500, 500}});
    l.text(*f, {0, 0}, Color{}, "ab c");
    CHECK(l.vertices().size() == 12); // the space draws nothing
    l.reset({{0, 0}, {500, 500}});
    l.textInRect(*f, Rect::xywh(0, 0, 30, 20), Color{}, "A very long label");
    float maxX = 0.0f;
    for (const Vertex& v : l.vertices()) maxX = std::max(maxX, v.pos.x);
    CHECK(maxX <= 30.5f);
}
