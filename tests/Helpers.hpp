#pragma once

#include <cmath>

#include <doctest/doctest.h>

#include "knit/retained/Retained.hpp"

namespace knit::retained::test {

using knit::Color;
using knit::Rect;
using knit::Vec2;
using knit::Key;
using knit::MouseButton;

/// Checks a layout rect (x, y, w, h) relative to the parent.
inline void checkRect(const Rect& r, float x, float y, float w, float h) {
    CHECK(r.min.x == doctest::Approx(x));
    CHECK(r.min.y == doctest::Approx(y));
    CHECK(r.width() == doctest::Approx(w));
    CHECK(r.height() == doctest::Approx(h));
}

/// A document whose root uses font-size 10, so font-less text measures 5 px per code point
/// and 12.5 px per line.
struct Fixture {
    Document doc;
    Widget& root = doc.root();
    Fixture() { root.style().fontSize = 10.0f; }
};

/// Drives a document with simulated input, one frame per action.
struct Sim {
    Document doc;
    knit::Input in;
    Vec2 size{400, 300};

    Sim() { doc.update(size); }
    void frame() {
        doc.processInput(in);
        in.clearFrameEvents();
        doc.update(size);
    }
    void move(float x, float y) {
        in.mousePos = {x, y};
        frame();
    }
    void move(const Widget& e) { move(e.globalRect().center().x, e.globalRect().center().y); }
    void down() { in.addMouseButton(MouseButton::Left, true); frame(); }
    void up() { in.addMouseButton(MouseButton::Left, false); frame(); }
    void click(const Widget& e) { move(e); down(); up(); }
    void key(Key k, bool shift = false, bool shortcut = false) {
        in.mods.shift = shift;
        in.mods.shortcut = in.mods.ctrl = shortcut;
        in.addKey(k);
        frame();
        in.mods = {};
    }
    void type(const char* text) { in.addText(text); frame(); }
};

/// Puts back the default layout engine the test run started with (tests/main.cpp).
void restoreDefaultLayoutEngine();

inline Widget& box(Widget& parent, float w, float h) {
    auto& e = parent.add<Widget>();
    e.style().width = px(w);
    e.style().height = px(h);
    return e;
}

} // namespace knit::retained::test
