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

TEST_CASE("rounded rects are one shape quad, a pixel larger for the anti-aliased edge") {
    DrawList l;
    l.reset({{0, 0}, {100, 100}});
    l.rectFilled(Rect::xywh(10, 10, 40, 20), Color::hex(0xFFFFFF), 6.0f);
    REQUIRE(l.vertices().size() == 4);
    CHECK(l.indices().size() == 6);
    const Vertex& v = l.vertices()[0];
    CHECK(v.pos == Vec2{9, 9});
    CHECK(v.shapePos == Vec2{-21, -11}); // from the centre (30, 20)
    CHECK(v.uv == FontAtlas::whiteTexel()); // solid: samples the atlas's white block
    CHECK(v.shapeHalfSize == Vec2{20, 10});
    for (float r : v.cornerRadii) CHECK(r == 6.0f);
    CHECK(v.border == 0.0f);
    CHECK(l.vertices()[2].shapePos == Vec2{21, 11});
}

TEST_CASE("shape radii follow the corner mask, are clamped, and outlines keep their width") {
    DrawList l;
    l.reset({{0, 0}, {200, 200}});
    l.rectFilled(Rect::xywh(0, 0, 40, 20), Color::hex(0xFFFFFF), 50.0f, CornerTop);
    const Vertex& top = l.vertices()[0];
    CHECK(top.cornerRadii[0] == 10.0f); // clamped to half the height
    CHECK(top.cornerRadii[1] == 10.0f);
    CHECK(top.cornerRadii[2] == 0.0f);
    CHECK(top.cornerRadii[3] == 0.0f);

    l.roundedRect(Rect::xywh(0, 0, 40, 40), Color::hex(0xFFFFFF), {1, 2, 3, 4}, 2.0f);
    const Vertex& own = l.vertices()[4];
    CHECK(own.cornerRadii[0] == 1.0f);
    CHECK(own.cornerRadii[3] == 4.0f);
    CHECK(own.border == 2.0f);

    l.rect(Rect::xywh(0, 0, 40, 40), Color::hex(0xFFFFFF), 4.0f, 1.5f);
    CHECK(l.vertices()[8].border == 1.5f);
}

TEST_CASE("circles are shapes: filled ones fill the radius, outlines centre on it") {
    DrawList l;
    l.reset({{0, 0}, {100, 100}});
    l.circleFilled({50, 50}, 10, Color::hex(0xFFFFFF));
    CHECK(l.vertices()[0].shapeHalfSize == Vec2{10, 10});
    CHECK(l.vertices()[0].cornerRadii[0] == 10.0f);
    l.circle({50, 50}, 10, Color::hex(0xFFFFFF), 2.0f);
    CHECK(l.vertices()[4].shapeHalfSize == Vec2{11, 11});
    CHECK(l.vertices()[4].border == 2.0f);
    CHECK(l.indices().size() == 12);
}

TEST_CASE("finish() normalises atlas uvs, shapes included, and leaves shape positions alone") {
    FontAtlas atlas;
    DrawList l;
    l.reset({{0, 0}, {100, 100}});
    l.rectFilled(Rect::xywh(10, 10, 20, 20), Color::hex(0xFF0000));      // plain
    l.rectFilled(Rect::xywh(10, 10, 20, 20), Color::hex(0xFF0000), 4.0f); // shape
    l.finish(atlas);
    const float u = FontAtlas::whiteTexel().x / static_cast<float>(atlas.width());
    CHECK(l.vertices()[0].uv.x == doctest::Approx(u));
    CHECK(l.vertices()[0].shapeHalfSize.x == 0.0f);
    CHECK(l.vertices()[4].uv.x == doctest::Approx(u));
    CHECK(l.vertices()[4].shapePos == Vec2{-11, -11});
}

TEST_CASE("rounded images are shape quads on their texture, with uvs extended over the edge pixel") {
    DrawList l;
    l.reset({{0, 0}, {200, 200}});
    l.roundedImage(Rect::xywh(0, 0, 100, 50), 7, CornerRadii::all(8));
    REQUIRE(l.vertices().size() == 4);
    REQUIRE(l.commands().size() == 1);
    CHECK(l.commands()[0].texture == 7);
    const Vertex& v = l.vertices()[0];
    CHECK(v.shapeHalfSize == Vec2{50, 25});
    CHECK(v.uv.x == doctest::Approx(-0.01f)); // one pixel left of a 100 px image
    CHECK(v.uv.y == doctest::Approx(-0.02f));
    CHECK(l.vertices()[2].uv.x == doctest::Approx(1.01f));

    l.roundedImage(Rect::xywh(0, 0, 100, 50), 7, {}); // no radii: a plain image
    CHECK(l.vertices()[4].shapeHalfSize.x == 0.0f);
    CHECK(l.vertices()[4].uv == Vec2{0, 0});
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
