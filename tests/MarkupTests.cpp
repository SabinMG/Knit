#include <filesystem>
#include <fstream>

#include "Helpers.hpp"

using namespace knit::retained;
using knit::Color;

TEST_CASE("markup builds a tree with attributes, classes, inline style and text content") {
    auto ui = Template::fromString(R"(<?xml version="1.0" encoding="utf-8"?>
<!-- a comment -->
<ui>
    <Widget name="panel" class="card  wide" style="padding: 4px; width: 50%">
        <Label text="Title &amp; more" name="title" />
        <Label>Hello &lt;world&gt; &#x263A;</Label>
        <Button name="save" text="Save" enabled="false" />
        <Toggle name="t" label="Visible" value="true" />
        <Slider name="s" value="5" min="0" max="10" />
        <TextField name="f" value="abc" placeholder="Type" />
    </Widget>
</ui>)");
    CHECK(ui->diagnostics().empty());
    Document doc;
    const auto diags = ui->instantiate(doc.root());
    CHECK(diags.empty());

    auto* panel = doc.root().find<Widget>("panel");
    REQUIRE(panel);
    CHECK(panel->hasClass("card"));
    CHECK(panel->hasClass("wide"));
    CHECK(panel->inlineStyle().paddingLeft == px(4));
    CHECK(panel->inlineStyle().width == pct(50));
    CHECK(doc.root().find<Label>("title")->text() == "Title & more");
    CHECK(static_cast<Label&>(panel->child(1)).text() == "Hello <world> \xE2\x98\xBA");
    CHECK_FALSE(doc.root().find<Button>("save")->enabled());
    CHECK(doc.root().find<Toggle>("t")->value());
    CHECK(doc.root().find<Toggle>("t")->text() == "Visible");
    CHECK(doc.root().find<Slider>("s")->value() == 5.0f); // value applied after min/max
    CHECK(doc.root().find<TextField>("f")->value() == "abc");
}

TEST_CASE("markup reports syntax errors with positions") {
    auto bad = Template::fromString("<ui>\n  <Label text=\"x\">\n</ui>");
    REQUIRE(!bad->diagnostics().empty());
    CHECK(bad->diagnostics()[0].line == 3);
    CHECK(bad->diagnostics()[0].message.find("does not close") != std::string::npos);

    auto bad2 = Template::fromString("<ui><Label text=x/></ui>");
    REQUIRE(!bad2->diagnostics().empty());
    CHECK(bad2->diagnostics()[0].message.find("quoted") != std::string::npos);

    auto wrongRoot = Template::fromString("<Panel/>");
    REQUIRE(wrongRoot->diagnostics().size() == 1);
    CHECK(wrongRoot->diagnostics()[0].message.find("<ui>") != std::string::npos);
}

TEST_CASE("unknown types and attributes are reported, the rest still loads") {
    auto ui = Template::fromString(R"(<ui>
  <Gizmo name="g"><Label text="lost"/></Gizmo>
  <Label name="ok" colour="red" text="fine" />
  <Slider value="lots" />
  <x:Label text="prefixes are not part of the format" />
</ui>)");
    Document doc;
    const auto diags = ui->instantiate(doc.root());
    REQUIRE(diags.size() == 4);
    CHECK(diags[0].line == 2);
    CHECK(diags[0].message.find("Gizmo") != std::string::npos);
    CHECK(diags[1].message.find("colour") != std::string::npos);
    CHECK(diags[2].message.find("lots") != std::string::npos);
    CHECK(diags[3].message.find("x:Label") != std::string::npos);
    CHECK(doc.root().find<Label>("ok")->text() == "fine");
    CHECK(doc.root().childCount() == 2);
}

TEST_CASE("markup loads style sheets and imports from files, with <set>") {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "knit_markup_tests";
    fs::create_directories(dir / "parts");
    { std::ofstream(dir / "main.css") << ".row { flex-direction: row; } Label { color: #ff0000; }"; }
    { std::ofstream(dir / "parts" / "row.kui") << R"(<ui>
        <Widget class="row">
            <Label name="title" text="default" />
            <Label name="value" text="0" />
        </Widget>
    </ui>)"; }
    { std::ofstream(dir / "main.kui") << R"(<ui>
        <style src="main.css" />
        <import name="Row" src="parts/row.kui" />
        <use template="Row" name="position" class="field">
            <set target="title" text="Position" />
        </use>
        <use template="Row" name="scale" />
        <use template="Missing" />
    </ui>)"; }

    auto ui = Template::fromFile(dir / "main.kui");
    CHECK(ui->diagnostics().empty());
    Document doc;
    const auto diags = ui->instantiate(doc.root());
    REQUIRE(diags.size() == 1); // the missing template
    CHECK(diags[0].message.find("Missing") != std::string::npos);

    auto* position = doc.root().find<Widget>("position");
    auto* scale = doc.root().find<Widget>("scale");
    REQUIRE(position);
    REQUIRE(scale);
    CHECK(position->hasClass("field"));
    CHECK(position->find<Label>("title")->text() == "Position");
    CHECK(scale->find<Label>("title")->text() == "default");
    CHECK(doc.root().styleSheets().size() == 1);
    doc.update({200, 200});
    CHECK(position->child(0).computedStyle().flexDirection == FlexDirection::Row);
    CHECK(position->find<Label>("value")->computedStyle().color == Color{255, 0, 0, 255});

    auto again = ui->create(); // instantiate as often as needed
    CHECK(again->childCount() == 2); // the two <use> that resolved
    fs::remove_all(dir);
}

TEST_CASE("<use> accepts only <set>, and <set> needs a target") {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "knit_markup_tests2";
    fs::create_directories(dir);
    { std::ofstream(dir / "a.kui") << "<ui><Label name=\"l\"/></ui>"; }
    auto ui = Template::fromString(R"(<ui>
        <import name="A" src="a.kui" />
        <use template="A"><Label /><set text="x" /></use>
    </ui>)", dir);
    CHECK(ui->diagnostics().empty());
    Document doc;
    const auto diags = ui->instantiate(doc.root());
    REQUIRE(diags.size() == 2);
    CHECK(diags[0].message.find("only <set>") != std::string::npos);
    CHECK(diags[1].message.find("target") != std::string::npos);
    fs::remove_all(dir);
}

TEST_CASE("custom element types register once and work in markup and setAttribute") {
    struct Swatch : WidgetT<Swatch, Widget> {
        std::string_view typeName() const override { return "Swatch"; }
        Color color{};
    };
    WidgetRegistry reg; // a private registry (the global one works the same way)
    reg.add<Swatch>("Swatch").attribute<Swatch>("color", [](Swatch& s, std::string_view v, std::string* err) {
        Style tmp;
        if (!setStyleProperty(tmp, "background-color", v, err)) return false;
        s.color = *tmp.backgroundColor;
        return true;
    });
    auto ui = Template::fromString(R"(<ui><Swatch name="a" color="#00ff00" class="x"/></ui>)");
    Document doc;
    CHECK(ui->instantiate(doc.root(), &reg).empty());
    auto* sw = doc.root().find<Swatch>("a");
    REQUIRE(sw);
    CHECK(sw->color == Color{0, 255, 0, 255});
    CHECK(sw->hasClass("x"));
    CHECK(reg.setAttribute(*sw, "color", "red"));
    CHECK(sw->color == Color{255, 0, 0, 255});
    CHECK_FALSE(reg.setAttribute(*sw, "colour", "red"));
    CHECK(reg.create("Nope") == nullptr);
}

TEST_CASE("Widget::setAttribute uses the global registry") {
    Document doc;
    auto& b = doc.root().add<Button>();
    std::string err;
    CHECK(b.setAttribute("text", "Go"));
    CHECK(b.text() == "Go");
    CHECK(b.setAttribute("class", "primary big"));
    CHECK(b.hasClass("big"));
    CHECK(b.setAttribute("style", "margin: 2px; pointer-events: none"));
    CHECK(b.inlineStyle().marginTop == px(2));
    CHECK(b.inlineStyle().pointerEvents == PointerEvents::None);
    CHECK_FALSE(b.setAttribute("enabled", "maybe", &err));
    CHECK(err.find("true or false") != std::string::npos);
    CHECK_FALSE(b.setAttribute("value", "1", &err)); // Buttons have no value
}

TEST_CASE("selector queries") {
    Document doc;
    auto& panel = doc.root().add<Widget>().addClass("panel");
    auto& a = panel.add<Label>("a").addClass("item");
    auto& b = panel.add<Button>("b").addClass("item").setName("save");
    auto& c = doc.root().add<Label>("c").addClass("item");
    CHECK(doc.root().query(".item") == std::vector<Widget*>{&a, &b, &c});
    CHECK(doc.root().query(".panel .item") == std::vector<Widget*>{&a, &b});
    CHECK(panel.query(".item").size() == 2);
    CHECK(doc.root().query("Button, Label.item").size() == 3);
    CHECK(doc.root().queryFirst("#save") == &b);
    CHECK(doc.root().queryFirst<Button>(".item") == &b);
    CHECK(doc.root().queryFirst(".nope") == nullptr);
    CHECK(doc.root().query("> bad").empty());
}
