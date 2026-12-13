// Headless checks of the gallery: the real markup, style sheet and Gallery.cpp, driven with
// simulated clicks and typing (no window, no fonts). Catches broken names, bind paths and wiring.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>
#include "Helpers.hpp"
#include "Gallery.hpp"

using namespace knit::retained;
using knit::retained::test::Sim;
using knit::Key;

struct G : Sim {
    gallery::Gallery ui{doc, KNIT_GALLERY_DIR};
    G() { size = {1180, 780}; frame(); frame(); }
    Widget& w(const char* n) { Widget* x = doc.root().find(n); REQUIRE_MESSAGE(x, n); return *x; }
    template <class T> T& as(const char* n) { T* x = doc.root().find<T>(n); REQUIRE_MESSAGE(x, n); return *x; }
    void go(const char* page) { click(w((std::string("nav-") + page).c_str())); }
    std::string text(const char* n) { return as<Label>(n).text(); }
};

TEST_CASE("no diagnostics, navigation") {
    G g;
    for (auto& d : g.ui.diagnostics()) MESSAGE(d.message);
    CHECK(g.ui.diagnostics().empty());
    g.go("buttons");
    CHECK_FALSE(g.w("page-buttons").hasClass("hidden"));
    CHECK(g.w("page-overview").hasClass("hidden"));
    CHECK(g.w("nav-buttons").hasClass("current"));
}

TEST_CASE("images page: every file loads, and new patterns replace their texture") {
    // Declared before the document: it calls destroy() for its textures when it goes away.
    std::vector<knit::TextureId> created, destroyed;
    knit::TextureId next = 1;
    G g;
    g.doc.setTextureHost({[&](const knit::ImageData&) { created.push_back(next); return next++; },
                          [&](knit::TextureId id) { destroyed.push_back(id); }});
    g.go("images");
    int images = 0;
    g.doc.root().forEach([&](Widget& w) {
        if (auto* img = dynamic_cast<Image*>(&w)) {
            ++images;
            CHECK_MESSAGE(img->error().empty(), img->error());
            CHECK(img->source());
        }
    });
    CHECK(images == 16);
    // Uploads happen when an image is first painted: below the fold, nothing uploads yet.
    g.doc.paint();
    CHECK(created.size() == 2); // the landscape and the loops icon (shared by several widgets)
    CHECK(g.text("pattern-info") == "seed 1, 256 × 160 RGBA");

    g.as<ScrollView>("page-view").scrollIntoView(g.w("new-pattern"));
    g.frame();
    g.doc.paint();
    const std::size_t shown = created.size(); // now including the avatar and the first pattern
    CHECK(shown > 2);

    auto* generated = &g.as<Image>("generated");
    const ImageSource* before = generated->source().get(); // not a shared_ptr: that would keep it alive
    g.click(g.w("new-pattern"));
    CHECK(generated->source().get() != before);
    CHECK(g.text("pattern-info") == "seed 2, 256 × 160 RGBA");
    g.doc.paint();
    CHECK(created.size() == shown + 1);
    CHECK(destroyed.size() == 1); // the first pattern: nothing shows it any more
}

TEST_CASE("buttons page") {
    G g; g.go("buttons");
    g.click(g.w("count-button")); g.click(g.w("count-button"));
    CHECK(g.text("count-label") == "Clicked 2 times.");
    Widget& seg = g.w("segmented");
    g.click(seg.child(2));
    CHECK(g.text("segmented-label") == "Showing: Month");
    CHECK(seg.child(2).hasClass("current"));
    CHECK_FALSE(seg.child(1).hasClass("current"));
}

TEST_CASE("layout playground") {
    G g; g.go("layout");
    g.click(g.w("j-center")); g.click(g.w("dir-column"));
    Widget& stage = g.w("stage");
    CHECK(stage.hasClass("j-center")); CHECK_FALSE(stage.hasClass("j-flex-start"));
    CHECK(stage.hasClass("dir-column")); CHECK_FALSE(stage.hasClass("dir-row"));
    CHECK(g.text("stage-css").find("justify-content: center;") != std::string::npos);
    CHECK(g.text("stage-css").find("flex-direction: column;") != std::string::npos);
}

TEST_CASE("text input page") {
    G g; g.go("text-input");
    g.click(g.w("live-field")); g.type("hi");
    CHECK(g.text("live-echo") == "You typed: hi");
    g.click(g.w("submit-field")); g.type("abc"); g.key(Key::Enter);
    CHECK(g.w("submitted").childCount() == 1);
    CHECK(g.as<TextField>("submit-field").value().empty());
}

TEST_CASE("binding page") {
    G g; g.go("binding");
    CHECK(g.text("volume-value") == "70%");
    g.click(g.w("bind-level-up"));
    CHECK(g.text("greeting").find("Level 17") != std::string::npos);
    Widget& page = g.w("page-binding");
    auto fields = page.query("TextField");
    REQUIRE(fields.size() == 2);
    CHECK(static_cast<TextField*>(fields[1])->value() == "17");
    auto toggles = page.query("Toggle");
    g.click(*toggles[0]);
    CHECK_FALSE(g.w("volume-slider").enabled());
    CHECK(g.text("greeting").find("muted") != std::string::npos);
    g.click(g.w("bind-reset"));
    CHECK(g.w("volume-slider").enabled());
    CHECK(g.text("greeting") == "Hello, Ada! Level 12, volume 70%.");
}

TEST_CASE("markup page") {
    G g; g.go("markup");
    g.click(g.w("add-contact"));
    Widget& list = g.w("contact-list");
    CHECK(list.childCount() == 4);
    CHECK(g.text("contact-count") == "4 contacts");
    CHECK(list.child(3).find<Label>("name")->text() == "Margaret Hamilton");
    g.click(*list.child(0).find("remove"));
    g.frame();
    CHECK(list.childCount() == 3);
    CHECK(g.text("contact-count") == "3 contacts");
}

TEST_CASE("events page") {
    G g; g.go("events");
    g.click(g.w("ev-inner"));
    auto lines = [&] {
        std::vector<std::string> v;
        Widget& c = g.as<ScrollView>("event-log").contentContainer();
        for (std::size_t i = 0; i < c.childCount(); ++i) v.push_back(static_cast<Label&>(c.child(i)).text());
        return v;
    };
    auto v = lines(); // click, capture outer, capture middle, inner x2 (both handlers), bubble middle, bubble outer
    REQUIRE(v.size() == 7);
    CHECK(v[0] == "click");
    CHECK(v.back().rfind("bubble   outer", 0) == 0);
    g.click(g.w("clear-log"));
    g.click(g.w("stop-middle"));
    g.click(g.w("ev-inner"));
    v = lines();
    CHECK(v.back().find("stopPropagation") != std::string::npos);
    g.click(g.w("key-box")); g.type("x");
    CHECK(g.text("key-box").find("Typed: x") != std::string::npos);
}

TEST_CASE("theme, accent, scrolling") {
    G g;
    g.click(g.w("light-theme"));
    CHECK(g.doc.root().hasClass("theme-light"));
    g.click(g.w("accent-teal"));
    CHECK(g.doc.root().hasClass("accent-teal"));
    CHECK(g.w("accent-teal").hasClass("current"));
    CHECK_FALSE(g.w("accent-blue").hasClass("current"));
    g.go("styling");
    g.as<ScrollView>("page-view").scrollIntoView(g.w("theme-dark")); // below the fold
    g.frame();
    g.click(g.w("theme-dark"));
    CHECK_FALSE(g.doc.root().hasClass("theme-light"));
    CHECK_FALSE(g.as<Toggle>("light-theme").value());

    g.go("scrolling");
    g.click(g.w("jump-button"));
    g.frame();
    Widget& row = g.w("row-150");
    CHECK(row.hasClass("found"));
    const auto lr = g.w("long-list").globalRect(), rr = row.globalRect();
    CHECK(rr.min.y >= lr.min.y - 0.5f); CHECK(rr.max.y <= lr.max.y + 0.5f);
}

TEST_CASE("trees page: selection, add, rename, delete") {
    G g;
    g.go("trees");
    auto& tree = g.as<TreeView>("outline");
    TreeItem& world = tree.item(0);
    TreeItem& buildings = world.item(1);
    g.click(buildings.row());
    CHECK(g.text("tree-selection") == "Buildings");

    g.click(g.w("tree-add"));
    REQUIRE(buildings.itemCount() == 4);
    TreeItem& added = buildings.item(3);
    CHECK(added.text() == "New item 1");
    CHECK(tree.selectedItems() == std::vector<TreeItem*>{&added});
    CHECK(g.text("tree-selection") == "New item 1");

    g.click(g.w("tree-rename"));
    REQUIRE(tree.renaming());
    g.type("Clock tower");
    g.key(Key::Enter);
    CHECK(added.text() == "Clock tower");
    CHECK(g.text("tree-action") == "Renamed \"New item 1\" to \"Clock tower\"");

    // An empty name is refused by the page's onRename.
    g.click(g.w("tree-rename"));
    g.key(Key::Backspace);
    g.key(Key::Enter);
    CHECK(added.text() == "Clock tower");

    g.click(buildings.row());
    g.click(g.w("tree-delete"));
    CHECK(world.itemCount() == 2);
    CHECK(tree.selectedItems().empty());
    CHECK(g.text("tree-selection") == "Nothing");
    CHECK(g.text("tree-action") == "Deleted 1 item");
}
