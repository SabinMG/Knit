#include "Helpers.hpp"

using namespace knit::retained;

TEST_CASE("children are added, found, detached and removed") {
    Document doc;
    auto& panel = doc.root().add<Widget>().setName("panel");
    auto& a = panel.add<Label>("A").setName("a");
    auto& b = panel.add<Label>("B").setName("b").addClass("primary");

    CHECK(panel.childCount() == 2);
    CHECK(a.parent() == &panel);
    CHECK(a.document() == &doc);
    CHECK(panel.indexOf(b) == 1);
    CHECK(doc.root().find("b") == &b);
    CHECK(doc.root().find<Label>("a") == &a);
    CHECK(doc.root().find<Label>() == &a);
    CHECK(doc.root().find("panel", "Widget") == &panel);
    CHECK(doc.root().find("panel", "Label") == nullptr);
    CHECK(b.hasClass("primary"));

    std::unique_ptr<Widget> owned = panel.detach(a);
    CHECK(owned->parent() == nullptr);
    CHECK(owned->document() == nullptr);
    CHECK(panel.childCount() == 1);

    panel.insert(0, std::move(owned));
    CHECK(&panel.child(0) == &a);
    CHECK(a.document() == &doc);

    b.removeFromParent();
    CHECK(panel.childCount() == 1);
    panel.clear();
    CHECK(panel.childCount() == 0);
}

TEST_CASE("handles report destroyed elements") {
    Document doc;
    auto& label = doc.root().add<Label>("x");
    WidgetHandle h = label.handle();
    CHECK(h.alive());
    CHECK(h.as<Label>() == &label);
    CHECK(h.as<Widget>() == &label); // a Label is a Widget
    CHECK(h.as<Button>() == nullptr);
    label.removeFromParent();
    CHECK_FALSE(h.alive());
    CHECK(h.get() == nullptr);
}

TEST_CASE("inserting an element that already has a parent throws") {
    Document doc;
    auto& a = doc.root().add<Widget>();
    auto stray = std::make_unique<Widget>();
    auto& inner = stray->add<Widget>();
    (void)inner;
    CHECK_THROWS(a.insert(0, nullptr));
    a.append(std::move(stray));
    CHECK(a.childCount() == 1);
}

TEST_CASE("classes and pseudo-states") {
    Label l("x");
    l.addClass("a").addClass("b").addClass("a");
    CHECK(l.classes().size() == 2);
    l.toggleClass("a", false);
    CHECK_FALSE(l.hasClass("a"));
    CHECK(l.enabled());
    l.setEnabled(false);
    CHECK(l.hasPseudoState(PseudoState::Disabled));
    l.setPseudoState(PseudoState::Hover, true);
    CHECK(l.hasPseudoState(PseudoState::Hover | PseudoState::Disabled));
    l.setEnabled(true);
    CHECK(l.enabled());
    CHECK(l.hasPseudoState(PseudoState::Hover));
}

TEST_CASE("fluent setters keep the derived type") {
    Document doc;
    Label& l = doc.root().add<Label>("a").addClass("title").withStyle([](Style& s) { s.fontSize = 20.0f; }).setText("b");
    CHECK(l.text() == "b");
    CHECK(l.inlineStyle().fontSize == 20.0f);
}

TEST_CASE("Widget is the base of every control, and the plain container") {
    Document doc;
    auto& box = doc.root().add<Widget>().setName("box");
    auto& save = box.add<Button>("Save").setName("save");
    Widget* asBase = &save;
    CHECK(asBase->typeName() == "Button");
    CHECK(doc.root().find<Widget>("save") == &save);        // any control is a Widget
    CHECK(doc.root().query("Widget") == std::vector<Widget*>{&doc.root(), &box}); // CSS matches the type name only
    CHECK(box.typeName() == "Widget");
}
