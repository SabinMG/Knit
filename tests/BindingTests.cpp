#include <memory>
#include <string>

#include "Helpers.hpp"

using namespace knit::retained;
using knit::retained::test::Sim;
using knit::DrawData;
using knit::Key;
using knit::Rect;

TEST_CASE("Property notifies on change only, and subscriptions end safely") {
    Property<int> p{1};
    int calls = 0;
    {
        Subscription sub = p.subscribe([&] { ++calls; });
        p.set(1); // equal: no notification
        p = 2;
        CHECK(calls == 1);
        CHECK(p.get() == 2);
        CHECK(p.toString() == "2");
        CHECK(p.fromString(" 7 "));
        CHECK(p.get() == 7);
        CHECK(p.fromString("2.6")); // integers round decimals
        CHECK(p.get() == 3);
        CHECK_FALSE(p.fromString("seven"));
        CHECK(calls == 3);
    }
    p = 9; // subscription gone
    CHECK(calls == 3);

    Subscription outlives;
    {
        Property<std::string> temp{"a"};
        outlives = temp.subscribe([] {});
        CHECK(outlives.active());
    }
    CHECK_FALSE(outlives.active()); // the property went first: no crash, just inactive
}

TEST_CASE("text conversions") {
    CHECK(toText(true) == "true");
    CHECK(toText(0.5f) == "0.5");
    CHECK(toText(std::string("x")) == "x");
    bool b = false;
    CHECK(fromText("1", b));
    CHECK(b);
    float f = 0;
    CHECK(fromText("+1.25", f));
    CHECK(f == 1.25f);
    CHECK_FALSE(fromText("1.25px", f));
}

TEST_CASE("Model finds properties by dotted path") {
    Model m;
    m.add<std::string>("name", "Player");
    auto& scale = m.child("transform").add<float>("scale", 2.0f);
    CHECK(m.find("transform.scale") == &scale);
    CHECK(m.find<float>("transform.scale") == &scale);
    CHECK(m.find<int>("transform.scale") == nullptr);
    CHECK(m.find("transform.nope") == nullptr);
    CHECK(m.find("nope.scale") == nullptr);
    CHECK(&m.add<float>("x") == &m.add<float>("x")); // add returns the existing one
    CHECK_THROWS(m.add<int>("name"));
}

TEST_CASE("controls bind two-way without echo") {
    Sim s;
    auto& root = s.doc.root();
    auto& toggle = root.add<Toggle>("On");
    auto& slider = root.add<Slider>(0.0f, 10.0f);
    auto& field = root.add<TextField>();
    auto& label = root.add<Label>();
    slider.style().width = knit::retained::px(100);

    Property<bool> on{true};
    Property<float> scale{2.5f};
    Property<std::string> name{"Player"};
    int changeEvents = 0;
    slider.onChange([&](float) { ++changeEvents; });

    CHECK(toggle.bind(on));
    CHECK(slider.bind(scale));
    CHECK(field.bind(name));
    CHECK(label.bind(scale)); // one-way, any type as text
    CHECK(toggle.value());
    CHECK(slider.value() == 2.5f);
    CHECK(field.value() == "Player");
    CHECK(label.text() == "2.5");
    CHECK(changeEvents == 0); // showing the property sends no change event

    scale = 4.0f; // model → widgets
    CHECK(slider.value() == 4.0f);
    CHECK(label.text() == "4");

    s.doc.update(s.size);
    s.click(toggle); // widget → model
    CHECK_FALSE(on.get());

    slider.setValue(7.0f); // a user-style change writes through and updates other views
    CHECK(scale.get() == 7.0f);
    CHECK(label.text() == "7");
    CHECK(changeEvents == 1); // only the user-style change; scale = 4 did not echo as an event

    // Typing in the middle keeps the caret there (the field isn't refreshed by its own write).
    field.focus();
    s.key(Key::Home);
    s.type("A");
    CHECK(name.get() == "APlayer");
    CHECK(field.caretIndex() == 1);
    name = "Enemy";
    CHECK(field.value() == "Enemy");
}

TEST_CASE("bindings convert types, fail cleanly and survive either side going away") {
    Document doc;
    auto& toggle = doc.root().add<Toggle>();
    auto& slider = doc.root().add<Slider>(0.0f, 10.0f);
    auto& field = doc.root().add<TextField>();
    Property<std::string> text{"not a bool"};
    CHECK_FALSE(toggle.bind(text));
    CHECK_FALSE(toggle.bound());

    Property<int> count{3};
    CHECK(slider.bind(count));
    slider.setValue(5.6f);
    CHECK(count.get() == 6); // rounded into the int
    CHECK(field.bind(count));
    CHECK(field.value() == "6");
    field.setValue("12");
    CHECK(count.get() == 12);
    CHECK(slider.value() == 10.0f); // clamped view of the same property
    field.setValue("12x"); // doesn't parse: the property keeps its value
    CHECK(count.get() == 12);

    {
        auto temp = std::make_unique<Property<float>>(1.0f);
        CHECK(slider.bind(*temp));
    }
    CHECK_FALSE(slider.bound()); // property destroyed first
    slider.setValue(3.0f);       // writing to nothing is fine

    auto owner = std::make_unique<Property<float>>(1.0f);
    auto& doomed = doc.root().add<Slider>(0.0f, 10.0f);
    CHECK(doomed.bind(*owner));
    doomed.removeFromParent(); // widget destroyed first
    *owner = 5.0f;              // no subscriber left to call
}

TEST_CASE("markup bind paths and bindTree") {
    auto ui = Template::fromString(R"(<ui>
        <TextField name="n" bind="name" />
        <Slider bind="transform.scale" min="0" max="10" />
        <Label name="echo" bind="transform.scale" />
        <Toggle bind="missing" />
        <Button bind="name" text="no value" />
    </ui>)");
    Document doc;
    CHECK(ui->instantiate(doc.root()).empty());
    Model model;
    model.add<std::string>("name", "Player");
    model.child("transform").add<float>("scale", 2.0f);
    const auto problems = doc.root().bindTree(model);
    REQUIRE(problems.size() == 2);
    CHECK(problems[0].find("missing") != std::string::npos);
    CHECK(problems[1].find("Button") != std::string::npos);
    CHECK(doc.root().find<TextField>("n")->value() == "Player");
    CHECK(doc.root().find<Label>("echo")->text() == "2");
    doc.root().queryFirst<Slider>("Slider")->setValue(3.5f);
    CHECK(model.find<float>("transform.scale")->get() == 3.5f);
    CHECK(doc.root().find<Label>("echo")->text() == "3.5");
}
