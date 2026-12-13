// Headless checks of knit_files: the real markup, style sheet and Files.cpp on a temporary
// folder tree, driven with simulated clicks and keys (no window, no fonts).

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <fstream>
#include <random>

#include "Files.hpp"
#include "Helpers.hpp"

using namespace knit::retained;
using knit::retained::test::Sim;
using knit::Key;
namespace fs = std::filesystem;

namespace {

/// A scratch tree, removed afterwards:
///   root/ docs/ (notes.txt, deep/ (inner.md)), pics/ (a.png 4×2), src/ (main.cpp), .secret, b.txt, c.zip
struct Tree {
    fs::path root;
    Tree() {
        std::random_device rd;
        root = fs::temp_directory_path() / ("knit-files-test-" + std::to_string(rd()));
        fs::create_directories(root / "docs" / "deep");
        fs::create_directories(root / "pics");
        fs::create_directories(root / "src");
        write("docs/notes.txt", "first line\nsecond line\n");
        write("docs/deep/inner.md", "# inner\n");
        write("src/main.cpp", "int main() { return 0; }\n");
        write(".secret", "x");
        write("b.txt", std::string(3000, 'b'));
        write("c.zip", "zz");
        knit::ImageData img;
        img.width = 4;
        img.height = 2;
        img.pixels.assign(32, 255);
        // A tiny uncompressed TGA (type 2, 32 bpp) that ImageData can decode.
        std::ofstream f(root / "pics" / "a.tga", std::ios::binary);
        const unsigned char header[18] = {0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 2, 0, 32, 8};
        f.write(reinterpret_cast<const char*>(header), 18);
        f.write(reinterpret_cast<const char*>(img.pixels.data()), 32);
    }
    ~Tree() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    void write(const char* rel, const std::string& text) { std::ofstream(root / rel) << text; }
};

struct F : Sim {
    Tree tree;
    files::FileBrowser app{doc, KNIT_FILES_DIR, {{"Scratch", tree.root}}, tree.root};
    F() {
        size = {1200, 760};
        step();
        step();
    }
    void step() {
        frame();
        for (int i = 0; i < 3 && app.afterLayout(); ++i) doc.update(size);
    }
    Widget& w(const std::string& n) { Widget* x = doc.root().find(n); REQUIRE_MESSAGE(x, n); return *x; }
    template <class T> T& as(const std::string& n) { T* x = doc.root().find<T>(n); REQUIRE_MESSAGE(x, n); return *x; }
    std::string text(const char* n) { return doc.root().find<Label>(n)->text(); }
    std::vector<std::string> names() {
        std::vector<std::string> out;
        for (const auto& e : app.entries()) out.push_back(e.name);
        return out;
    }
    std::size_t index(const std::string& name) {
        const auto n = names();
        const auto it = std::find(n.begin(), n.end(), name);
        REQUIRE_MESSAGE(it != n.end(), name);
        return static_cast<std::size_t>(it - n.begin());
    }
    /// The tile or row showing an entry (the view is a VirtualList: ask it).
    Widget& item(const std::string& name) {
        Widget* found = as<VirtualList>("view").itemWidget(index(name));
        REQUIRE_MESSAGE(found, name);
        return *found;
    }
    void press(const Widget& e, knit::MouseButton b, int clicks = 1) {
        move(e);
        in.addMouseButton(b, true, clicks);
        frame();
        in.addMouseButton(b, false, clicks);
        step();
    }
    void doubleClick(const Widget& e) { press(e, knit::MouseButton::Left, 1); press(e, knit::MouseButton::Left, 2); }
};

} // namespace

TEST_CASE("model: kinds, sizes, sorting, filter") {
    CHECK(files::kindOf("a/b.PNG", false) == files::Kind::Image);
    CHECK(files::kindOf("CMakeLists.txt", false) == files::Kind::Code);
    CHECK(files::kindOf("x", true) == files::Kind::Folder);
    CHECK(files::formatSize(999) == "999 B");
    CHECK(files::formatSize(1536) == "1.5 KB");
    CHECK(files::formatSize(50u << 20) == "50 MB");
    std::vector<files::Entry> v{{"/a", "b.txt", "", files::Kind::Text, false, false, 30, 3},
                                {"/a", "A.txt", "", files::Kind::Text, false, false, 10, 2},
                                {"/a", "zdir", "", files::Kind::Folder, true, false, 0, 1}};
    files::sortEntries(v, files::SortKey::Name, true);
    CHECK(v[0].name == "zdir"); // folders first
    CHECK(v[1].name == "A.txt");
    files::sortEntries(v, files::SortKey::Size, false);
    CHECK(v[1].name == "b.txt");
    CHECK(files::matchesFilter(v[1], "B.T"));
    CHECK_FALSE(files::matchesFilter(v[1], "zip"));
    const auto small = files::shrink(knit::ImageData{400, 200, std::vector<std::uint8_t>(400 * 200 * 4, 9)}, 100);
    CHECK(small.width == 100);
    CHECK(small.height == 50);
}

TEST_CASE("opens a folder: no diagnostics, folders first, hidden files hidden, grid columns") {
    F f;
    for (auto& d : f.app.diagnostics()) MESSAGE(d.message);
    CHECK(f.app.diagnostics().empty());
    CHECK(f.names() == std::vector<std::string>{"docs", "pics", "src", "b.txt", "c.zip"});
    CHECK(f.text("status") == "5 items · 1 hidden");
    CHECK(f.app.gridColumns() > 2);
    CHECK(f.as<Button>("crumb-0").text() == "Scratch");

    f.app.setShowHidden(true);
    CHECK(f.names().size() == 6);
    CHECK(f.text("status") == "6 items");
}

TEST_CASE("double-click a folder, back, forward, up, path buttons, Backspace") {
    F f;
    f.doubleClick(f.item("docs"));
    CHECK(f.app.folder() == f.tree.root / "docs");
    CHECK(f.names() == std::vector<std::string>{"deep", "notes.txt"});
    CHECK(f.as<Button>("crumb-1").text() == "docs");
    f.click(f.w("back"));
    CHECK(f.app.folder() == f.tree.root);
    f.click(f.w("forward"));
    CHECK(f.app.folder() == f.tree.root / "docs");
    f.app.navigate(f.tree.root / "docs" / "deep");
    f.step();
    f.click(f.w("crumb-0")); // "Scratch"
    CHECK(f.app.folder() == f.tree.root);
    f.app.navigate(f.tree.root / "docs");
    f.step();
    f.click(f.item("notes.txt"));
    f.key(Key::Backspace); // up, selecting the folder we came from
    CHECK(f.app.folder() == f.tree.root);
    REQUIRE(f.app.selection().size() == 1);
    CHECK(f.app.entries()[f.app.selection()[0]].name == "docs");
}

TEST_CASE("selection: click, Ctrl, Shift, keys; details and status follow") {
    F f;
    f.click(f.item("b.txt"));
    CHECK(f.text("detail-name") == "b.txt");
    CHECK(f.text("status") == "5 items · 1 hidden · 1 selected (2.9 KB)");
    f.in.mods.shortcut = f.in.mods.ctrl = true;
    f.click(f.item("c.zip"));
    f.in.mods = {};
    CHECK(f.app.selection().size() == 2);
    CHECK(f.text("detail-name") == "2 items");
    f.in.mods.shift = true;
    f.click(f.item("docs"));
    f.in.mods = {};
    CHECK(f.app.selection().size() == 5); // from the anchor (c.zip, the last Ctrl-click) back to docs
    f.key(Key::Home);
    CHECK(f.app.selection() == std::vector<std::size_t>{0});
    f.key(Key::Right);
    f.key(Key::Right, true);
    CHECK(f.app.selection().size() == 2);
    f.key(Key::Escape);
    CHECK(f.app.selection().empty());
    CHECK(f.text("detail-name") == f.tree.root.filename().string());

    // A text file shows its first lines; a picture its dimensions.
    f.app.navigate(f.tree.root / "docs");
    f.step();
    f.click(f.item("notes.txt"));
    CHECK(f.text("detail-text") == "first line\nsecond line");
    CHECK_FALSE(f.w("detail-text").hasClass("hidden"));
    f.app.navigate(f.tree.root / "pics");
    f.step();
    f.click(f.item("a.tga"));
    CHECK_FALSE(f.w("preview-image").hasClass("hidden"));
}

TEST_CASE("filter, list view and sorting") {
    F f;
    f.click(f.w("search"));
    f.type("TXT");
    CHECK(f.names() == std::vector<std::string>{"b.txt"});
    CHECK(f.text("status") == "1 of 5 items · 1 hidden");
    f.key(Key::Escape); // clears
    CHECK(f.names().size() == 5);

    f.click(f.w("view-list"));
    CHECK(f.app.viewMode() == files::FileBrowser::ViewMode::List);
    CHECK_FALSE(f.w("list-header").hasClass("hidden"));
    f.click(f.w("sort-size")); // biggest first
    CHECK(f.names()[3] == "b.txt");
    f.click(f.w("sort-size"));
    CHECK(f.names()[3] == "c.zip");
    CHECK(f.as<Button>("sort-size").text() == "Size  ↑");
    f.click(f.w("sort-name"));
    f.click(f.w("sort-name")); // Z..A, folders still first
    CHECK(f.names() == std::vector<std::string>{"src", "pics", "docs", "c.zip", "b.txt"});
}

TEST_CASE("folder tree: lazy children, choosing a folder opens it, navigation reveals it") {
    F f;
    auto& tree = f.as<TreeView>("folders").item(0);
    CHECK(tree.text() == "Scratch");
    CHECK(tree.expanded()); // revealed: the current folder is its root
    REQUIRE(tree.itemCount() == 3);
    TreeItem& docs = tree.item(0);
    CHECK(docs.text() == "docs");
    CHECK(docs.itemCount() == 1); // a placeholder until opened
    docs.setExpanded(true);
    f.step();
    REQUIRE(docs.itemCount() == 1);
    CHECK(docs.item(0).text() == "deep");
    f.click(docs.item(0).row());
    CHECK(f.app.folder() == f.tree.root / "docs" / "deep");
    f.app.navigate(f.tree.root / "src");
    f.step();
    REQUIRE(f.as<TreeView>("folders").selectedItems().size() == 1);
    CHECK(f.as<TreeView>("folders").selectedItems()[0]->text() == "src");
}

TEST_CASE("context menu: opens at the pointer, closes outside, copy path, rename on disk") {
    F f;
    f.press(f.item("b.txt"), knit::MouseButton::Right);
    CHECK(f.app.menuOpen());
    CHECK(f.app.selection().size() == 1);
    f.press(f.w("status"), knit::MouseButton::Left); // outside
    CHECK_FALSE(f.app.menuOpen());

    f.press(f.item("b.txt"), knit::MouseButton::Right);
    Widget& menu = f.w("menu");
    Button* copy = nullptr;
    Button* rename = nullptr;
    menu.forEach([&](Widget& x) {
        if (auto* b = dynamic_cast<Button*>(&x)) {
            if (b->text() == "Copy path") copy = b;
            if (b->text() == "Rename…") rename = b;
        }
    });
    REQUIRE(copy);
    REQUIRE(rename);
    f.click(*copy);
    CHECK_FALSE(f.app.menuOpen());
    CHECK(f.doc.clipboardText() == (f.tree.root / "b.txt").string());

    f.press(f.item("b.txt"), knit::MouseButton::Right);
    rename = nullptr;
    f.w("menu").forEach([&](Widget& x) {
        if (auto* b = dynamic_cast<Button*>(&x); b && b->text() == "Rename…") rename = b;
    });
    REQUIRE(rename);
    f.click(*rename);
    f.step(); // the host's afterLayout: the dialog's field takes focus
    REQUIRE(f.app.dialogOpen());
    CHECK(f.as<TextField>("dialog-field").value() == "b.txt");
    f.type("renamed"); // replaces the selected "b" (not the extension)
    f.key(Key::Enter);
    CHECK_FALSE(f.app.dialogOpen());
    CHECK(fs::exists(f.tree.root / "renamed.txt"));
    CHECK_FALSE(fs::exists(f.tree.root / "b.txt"));
    REQUIRE(f.app.selection().size() == 1);
    CHECK(f.app.entries()[f.app.selection()[0]].name == "renamed.txt");
}

TEST_CASE("dialog: new folder, refusing bad names, Escape cancels") {
    F f;
    f.press(f.w("view"), knit::MouseButton::Right); // empty space: the folder's menu
    CHECK(f.app.menuOpen());
    f.app.closeMenu();
    f.app.beginNewFolder();
    f.step();
    f.type("docs");
    f.key(Key::Enter);
    CHECK(f.app.dialogOpen()); // exists already
    CHECK(f.text("dialog-error") == "\"docs\" already exists here.");
    f.as<TextField>("dialog-field").setValue("a/b");
    f.click(f.w("dialog-ok"));
    CHECK(f.text("dialog-error") == "A name can't contain / or \\.");
    f.as<TextField>("dialog-field").setValue("fresh");
    f.click(f.w("dialog-ok"));
    CHECK_FALSE(f.app.dialogOpen());
    CHECK(fs::is_directory(f.tree.root / "fresh"));
    CHECK(f.names()[1] == "fresh");
    // The tree learns about it too.
    auto& tree = f.as<TreeView>("folders").item(0);
    bool found = false;
    for (std::size_t i = 0; i < tree.itemCount(); ++i) found = found || tree.item(i).text() == "fresh";
    CHECK(found);

    f.app.beginRename(f.index("c.zip"));
    f.step();
    f.key(Key::Escape);
    CHECK_FALSE(f.app.dialogOpen());
    CHECK(fs::exists(f.tree.root / "c.zip"));
}

TEST_CASE("a UI that doesn't load: diagnostics, and no crash") {
    // Markup without the named widgets (as when an old binary meets newer markup).
    Tree tree;
    const fs::path dir = tree.root / "ui";
    fs::create_directories(dir);
    std::ofstream(dir / "files.kui") << "<ui><Widget name=\"nothing\"/></ui>";
    Sim s;
    files::FileBrowser app(s.doc, dir, {{"Scratch", tree.root}}, tree.root);
    CHECK_FALSE(app.ok());
    CHECK_FALSE(app.diagnostics().empty());
    s.frame();
    CHECK_FALSE(app.afterLayout());
    CHECK_FALSE(app.navigate(tree.root));
    app.setFilter("x");
    app.select(0);
    app.setViewMode(files::FileBrowser::ViewMode::List);
}
