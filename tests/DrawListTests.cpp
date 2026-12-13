#include <doctest/doctest.h>

#include "knit/DrawList.hpp"
#include "knit/Font.hpp"

using namespace knit;

TEST_CASE("a square rect is one quad") {
    DrawList l;
    l.reset({{0, 0}, {100, 100}});
    l.rectFilled(Rect::xywh(10, 10, 20, 20), Color::hex(0xFF0000));
    CHECK(l.vertices().size() == 4);
    CHECK(l.indices().size() == 6);
    REQUIRE(l.commands().size() == 1);
    CHECK(l.commands()[0].indexCount == 6);
}

TEST_CASE("rounded rects and circles get an anti-aliasing fringe") {
    DrawList l;
    l.reset({{0, 0}, {100, 100}});
    l.rectFilled(Rect::xywh(10, 10, 40, 20), Color::hex(0xFFFFFF), 6.0f);
    const std::size_t n = l.vertices().size();
    CHECK(n > 8);
    CHECK(n % 2 == 0); // inner + outer vertex per outline point
    int transparent = 0;
    for (const Vertex& v : l.vertices()) transparent += v.color.a == 0 ? 1 : 0;
    CHECK(transparent == static_cast<int>(n / 2));
    l.circle({50, 50}, 10, Color::hex(0xFFFFFF), 2.0f);
    CHECK(l.indices().size() % 3 == 0);
}

TEST_CASE("indices always reference existing vertices") {
    DrawList l;
    l.reset({{0, 0}, {200, 200}});
    l.rectFilled(Rect::xywh(0, 0, 50, 50), Color{}, 8.0f, CornerTop);
    l.rect(Rect::xywh(0, 0, 50, 50), Color{}, 4.0f, 1.5f);
    l.line({0, 0}, {100, 50}, Color{}, 3.0f);
    const Vec2 tri[3] = {{0, 0}, {10, 0}, {5, 8}};
    l.polyline(tri, Color{}, 0.5f, true);
    l.triangleFilled({0, 0}, {10, 10}, {0, 10}, Color{});
    for (std::uint32_t i : l.indices()) CHECK(i < l.vertices().size());
}

TEST_CASE("clip and texture changes split commands; empty ones are dropped") {
    FontAtlas atlas;
    DrawList l;
    l.reset({{0, 0}, {100, 100}});
    l.pushClip(Rect::xywh(0, 0, 10, 10)); // nothing drawn yet: no new command
    l.rectFilled(Rect::xywh(0, 0, 5, 5), Color{});
    l.popClip();
    l.rectFilled(Rect::xywh(0, 0, 5, 5), Color{});
    l.image(Rect::xywh(0, 0, 5, 5), 77);
    l.pushClip(Rect::xywh(0, 0, 50, 50));
    l.popClip();
    l.finish(atlas);
    REQUIRE(l.commands().size() == 3);
    CHECK(l.commands()[0].clip == Rect::xywh(0, 0, 10, 10));
    CHECK(l.commands()[1].clip == Rect{{0, 0}, {100, 100}});
    CHECK(l.commands()[2].texture == 77);
}

TEST_CASE("pushClip intersects with the current clip") {
    DrawList l;
    l.reset({{0, 0}, {100, 100}});
    l.pushClip(Rect::xywh(50, 50, 100, 100));
    CHECK(l.clip() == Rect{{50, 50}, {100, 100}});
    l.pushClip(Rect::xywh(0, 0, 10, 10));
    CHECK(l.clip().empty());
}

TEST_CASE("finish normalises atlas uvs only") {
    FontAtlas atlas;
    DrawList l;
    l.reset({{0, 0}, {100, 100}});
    l.rectFilled(Rect::xywh(0, 0, 5, 5), Color{});
    l.image(Rect::xywh(0, 0, 5, 5), 9, {0.25f, 0.5f}, {1, 1});
    l.finish(atlas);
    const auto v = l.vertices();
    CHECK(v[0].uv.x == doctest::Approx(FontAtlas::whiteTexel().x / static_cast<float>(atlas.width())));
    CHECK(v[4].uv.x == doctest::Approx(0.25f));
    CHECK(v[4].uv.y == doctest::Approx(0.5f));
}
