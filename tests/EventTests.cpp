#include <string>
#include <vector>

#include "Helpers.hpp"

using namespace knit::retained;
using knit::Color;
using knit::Key;
using knit::MouseButton;
using knit::Rect;
using knit::Vec2;

using knit::retained::test::box;
using knit::retained::test::Sim;

TEST_CASE("dispatch: capture, target, bubble") {
    Sim s;
    auto& panel = box(s.doc.root(), 100, 100);
    auto& child = box(panel, 50, 50);
    s.doc.update(s.size);
    std::vector<std::string> log;
    auto rec = [&](const char* what) { return [&log, what](ClickEvent&) { log.emplace_back(what); }; };
    s.doc.root().on<ClickEvent>(rec("root-down"), Phase::Capture);
    s.doc.root().on<ClickEvent>(rec("root-up"));
    panel.on<ClickEvent>(rec("panel-down"), Phase::Capture);
    panel.on<ClickEvent>(rec("panel-up"));
    child.on<ClickEvent>(rec("child-up"));
    child.on<ClickEvent>(rec("child-down"), Phase::Capture);

    ClickEvent e;
    child.sendEvent(e);
    CHECK(log == std::vector<std::string>{"root-down", "panel-down", "child-down", "child-up", "panel-up", "root-up"});
    CHECK(e.target == &child);

    log.clear();
    const CallbackId id = panel.on<ClickEvent>([](ClickEvent& ev) { ev.stopPropagation(); });
    ClickEvent e2;
    child.sendEvent(e2);
    CHECK(log == std::vector<std::string>{"root-down", "panel-down", "child-down", "child-up", "panel-up"});

    log.clear();
    panel.off(id);
    ClickEvent e3;
    child.sendEvent(e3);
    CHECK(log.size() == 6);
}

TEST_CASE("hover sets :hover along the chain and sends enter/leave") {
    Sim s;
    s.doc.root().addStyleSheet(StyleSheet::fromString(".item:hover { background-color: #ff0000; }"));
    auto& a = box(s.doc.root(), 100, 50).addClass("item");
    auto& b = box(s.doc.root(), 100, 50).addClass("item");
    s.doc.update(s.size);
    int enters = 0, leaves = 0;
    a.on<PointerEnterEvent>([&](PointerEnterEvent&) { ++enters; });
    a.on<PointerLeaveEvent>([&](PointerLeaveEvent&) { ++leaves; });

    s.move(a);
    CHECK(a.hasPseudoState(PseudoState::Hover));
    CHECK(s.doc.root().hasPseudoState(PseudoState::Hover));
    CHECK(a.computedStyle().backgroundColor == Color{255, 0, 0, 255});
    CHECK(s.doc.hoveredWidget() == &a);
    CHECK(enters == 1);

    s.move(b);
    CHECK_FALSE(a.hasPseudoState(PseudoState::Hover));
    CHECK(b.hasPseudoState(PseudoState::Hover));
    CHECK(a.computedStyle().backgroundColor.a == 0);
    CHECK(leaves == 1);

    s.in.mousePos = {-1e9f, -1e9f}; // left the window
    s.frame();
    CHECK(s.doc.hoveredWidget() == nullptr);
    CHECK_FALSE(s.doc.root().hasPseudoState(PseudoState::Hover));
}

TEST_CASE("picking respects pointer-events, overflow and display") {
    Sim s;
    auto& clip = box(s.doc.root(), 50, 50);
    clip.style().overflow = Overflow::Hidden;
    auto& big = box(clip, 200, 200);
    auto& overlay = box(s.doc.root(), 400, 100);
    overlay.style().position = Position::Absolute;
    overlay.style().top = px(0);
    s.doc.update(s.size);
    CHECK(s.doc.pick({10, 10}) == &overlay); // later sibling is on top
    auto& badge = box(overlay, 20, 20); // at (0,0) inside the overlay
    overlay.style().pointerEvents = PointerEvents::None; // inherited by badge...
    s.doc.update(s.size);
    CHECK(s.doc.pick({10, 10}) == &big);
    badge.style().pointerEvents = PointerEvents::Auto; // ...unless it opts back in
    s.doc.update(s.size);
    CHECK(s.doc.pick({10, 10}) == &badge);
    CHECK(s.doc.pick({30, 10}) == &big);
    CHECK(s.doc.pick({100, 20}) == &s.doc.root()); // big is clipped there
    overlay.style().display = Display::None;
    s.doc.update(s.size);
    CHECK(s.doc.pick({10, 10}) == &big);
}

TEST_CASE("buttons click, go :active while pressed, and ignore drags off and disabled") {
    Sim s;
    int clicks = 0;
    auto& b = s.doc.root().add<Button>("OK", [&] { ++clicks; });
    b.style().alignSelf = Align::FlexStart;
    s.doc.update(s.size);
    CHECK(b.layout().width() > 10);
    CHECK(b.computedStyle().backgroundColor.a > 0); // themed

    s.move(b);
    s.down();
    CHECK(b.hasPseudoState(PseudoState::Active));
    s.up();
    CHECK_FALSE(b.hasPseudoState(PseudoState::Active));
    CHECK(clicks == 1);
    CHECK(b.focused()); // pressing focuses

    s.move(b);
    s.down();
    s.move(300, 250); // drag off
    s.up();
    CHECK(clicks == 1);

    s.key(Key::Enter); // focused: Enter clicks
    s.key(Key::Space);
    CHECK(clicks == 3);

    b.setEnabled(false);
    s.click(b);
    CHECK(clicks == 3);
    CHECK_FALSE(b.focused());
}

TEST_CASE("preventDefault stops a control's default action") {
    Sim s;
    int clicks = 0;
    auto& b = s.doc.root().add<Button>("OK", [&] { ++clicks; });
    s.doc.update(s.size);
    b.focus();
    b.on<KeyDownEvent>([](KeyDownEvent& e) { e.preventDefault(); });
    s.key(Key::Enter);
    CHECK(clicks == 0);
}

TEST_CASE("focus: clicks, Tab order, events") {
    Sim s;
    auto& a = s.doc.root().add<Button>("A");
    auto& plain = box(s.doc.root(), 50, 20);
    auto& b = s.doc.root().add<Button>("B");
    auto& c = s.doc.root().add<TextField>("x");
    s.doc.update(s.size);
    int focusIns = 0;
    std::vector<Widget*> lostTo;
    a.on<FocusInEvent>([&](FocusInEvent&) { ++focusIns; });
    a.on<FocusOutEvent>([&](FocusOutEvent& e) { lostTo.push_back(e.relatedTarget); });

    s.key(Key::Tab);
    CHECK(s.doc.focusedWidget() == &a);
    CHECK(a.hasPseudoState(PseudoState::Focus));
    s.key(Key::Tab);
    CHECK(s.doc.focusedWidget() == &b);
    s.key(Key::Tab);
    CHECK(s.doc.focusedWidget() == &c);
    s.key(Key::Tab); // wraps
    CHECK(s.doc.focusedWidget() == &a);
    s.key(Key::Tab, /*shift=*/true);
    CHECK(s.doc.focusedWidget() == &c);
    CHECK(focusIns == 2);
    CHECK(lostTo == std::vector<Widget*>{&b, &c});

    s.click(plain); // not focusable: focus is cleared
    CHECK(s.doc.focusedWidget() == nullptr);
    CHECK_FALSE(plain.focus());
    CHECK(b.focus());
    b.removeFromParent();
    CHECK(s.doc.focusedWidget() == nullptr);
}

TEST_CASE("toggles flip on clicks (also on their label) and keys") {
    Sim s;
    std::vector<bool> changes;
    auto& t = s.doc.root().add<Toggle>("Enabled").onChange([&](bool v) { changes.push_back(v); });
    t.style().alignSelf = Align::FlexStart;
    s.doc.update(s.size);
    CHECK_FALSE(t.value());

    s.click(t.child(1)); // the label
    CHECK(t.value());
    CHECK(t.hasPseudoState(PseudoState::Checked));
    CHECK(t.child(0).child(0).computedStyle().display == Display::Flex); // check mark shown
    s.key(Key::Space);
    CHECK_FALSE(t.value());
    CHECK(changes == std::vector<bool>{true, false});

    t.setValue(true, false);
    CHECK(changes.size() == 2);
    t.setValue(false);
    CHECK(changes.size() == 3);
}

TEST_CASE("sliders drag with pointer capture and step with keys") {
    Sim s;
    std::vector<float> values;
    auto& sl = s.doc.root().add<Slider>(0.0f, 100.0f, 25.0f).onChange([&](float v) { values.push_back(v); });
    sl.style().width = px(200);
    s.doc.update(s.size);
    const Rect track = sl.child(0).globalRect();
    CHECK(sl.child(0).child(0).layout().width() == doctest::Approx(track.width() * 0.25f)); // fill

    s.move(track.min.x + track.width() * 0.5f, track.center().y);
    s.down();
    CHECK(sl.value() == doctest::Approx(50.0f));
    CHECK(s.doc.pointerCapture() == &sl);
    s.move(390, 280); // far outside: still captured, clamped
    CHECK(sl.value() == doctest::Approx(100.0f));
    s.up();
    CHECK(s.doc.pointerCapture() == nullptr);
    CHECK(sl.focused());

    s.key(Key::Left);
    CHECK(sl.value() == doctest::Approx(99.0f));
    s.key(Key::Home);
    CHECK(sl.value() == doctest::Approx(0.0f));
    s.key(Key::PageUp);
    CHECK(sl.value() == doctest::Approx(10.0f));
    CHECK(values.size() == 5);

    sl.setValue(500.0f);
    CHECK(sl.value() == 100.0f);
}

TEST_CASE("text fields edit, select, use the clipboard and report text input") {
    Sim s;
    std::vector<std::string> changes;
    std::string submitted;
    auto& f = s.doc.root().add<TextField>().onChange([&](const std::string& v) { changes.push_back(v); });
    f.onSubmit([&](const std::string& v) { submitted = v; });
    f.style().width = px(300);
    s.doc.update(s.size);

    s.click(f);
    CHECK(f.focused());
    CHECK(s.doc.output().wantTextInput);
    CHECK(s.doc.output().wantKeyboard);
    s.type("hello");
    CHECK(f.value() == "hello");
    s.key(Key::Backspace);
    CHECK(f.value() == "hell");
    s.key(Key::Left);
    s.key(Key::Left, true);
    CHECK(f.selectionStart() == 2);
    CHECK(f.selectionEnd() == 3);
    s.type("L");
    CHECK(f.value() == "heLl");
    s.key(Key::A, false, true); // select all
    s.key(Key::C, false, true);
    s.key(Key::End);
    s.key(Key::V, false, true);
    CHECK(f.value() == "heLlheLl");
    s.type("\xC3\xA9"); // é (2 bytes)
    s.key(Key::Backspace); // removes the whole code point
    CHECK(f.value() == "heLlheLl");
    s.key(Key::Home);
    s.key(Key::Delete);
    CHECK(f.value() == "eLlheLl");
    s.key(Key::Enter);
    CHECK(submitted == "eLlheLl");
    CHECK(changes.size() == 7);

    // Clicking at the start of the text puts the caret there.
    s.move(f.globalRect().min.x + 9, f.globalRect().center().y);
    s.down();
    s.up();
    CHECK(f.caretIndex() == 0);

    s.key(Key::Escape);
    CHECK_FALSE(f.focused());
    CHECK_FALSE(s.doc.output().wantTextInput);
}

TEST_CASE("output: cursor and wantMouse follow the hovered element") {
    Sim s;
    auto& f = s.doc.root().add<TextField>();
    f.style().width = px(100);
    s.doc.update(s.size);
    s.move(f);
    CHECK(s.doc.output().cursor == knit::Cursor::TextInput);
    CHECK(s.doc.output().wantMouse);
    s.move(300, 250);
    CHECK(s.doc.output().cursor == knit::Cursor::Arrow);
    CHECK_FALSE(s.doc.output().wantMouse); // over the bare root
}

TEST_CASE("removing elements from inside their own callbacks is safe") {
    Sim s;
    auto& b = s.doc.root().add<Button>("Remove me");
    s.doc.update(s.size);
    WidgetHandle h = b.handle();
    bool ran = false;
    b.onClick([&] {
        h.get()->removeFromParent(); // destroys the button whose callback is running
        ran = true;
    });
    b.on<ClickEvent>([&](ClickEvent&) { CHECK(h.alive()); }); // still alive until dispatch ends
    s.click(b);
    CHECK(ran);
    CHECK_FALSE(h.alive());
    CHECK(s.doc.root().childCount() == 0);
}
