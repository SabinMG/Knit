#include <string>
#include <vector>

#include "Helpers.hpp"

using namespace knit::retained;
using namespace knit::retained::test;

namespace {

/// A tree: Scene > (Cube > Sphere, Light), Camera. Everything expanded.
struct TreeSim : Sim {
    TreeView& tree = doc.root().add<TreeView>();
    TreeItem& scene = tree.addItem("Scene");
    TreeItem& cube = scene.addItem("Cube", "#");
    TreeItem& sphere = cube.addItem("Sphere");
    TreeItem& light = scene.addItem("Light");
    TreeItem& camera = tree.addItem("Camera");
    int selectionChanges = 0;

    TreeSim() {
        scene.setExpanded(true);
        cube.setExpanded(true);
        tree.onSelectionChange([this] { ++selectionChanges; });
        frame();
        frame();
    }
    void pressRow(const TreeItem& item, bool ctrl = false, bool shift = false, int clicks = 1,
                  MouseButton button = MouseButton::Left) {
        move(item.row().globalRect().center().x, item.row().globalRect().center().y);
        in.mods.ctrl = in.mods.shortcut = ctrl;
        in.mods.shift = shift;
        in.addMouseButton(button, true, clicks);
        frame();
        in.addMouseButton(button, false, clicks);
        frame();
        in.mods = {};
    }
    /// Drags from `from`'s row to a point inside `to`'s row (0 = top edge, 1 = bottom edge).
    void drag(const TreeItem& from, const TreeItem* to, float fraction = 0.5f) {
        move(from.row().globalRect().center().x, from.row().globalRect().center().y);
        down();
        if (to) {
            const Rect& r = to->row().globalRect();
            move(r.center().x, r.min.y + r.height() * fraction);
        } else {
            move(100.0f, 290.0f); // empty space below the rows
        }
        up();
    }
    [[nodiscard]] std::vector<std::string> selectedNames() const {
        std::vector<std::string> out;
        for (TreeItem* it : tree.selectedItems()) out.push_back(it->text());
        return out;
    }
    [[nodiscard]] std::vector<std::string> visibleNames() const {
        std::vector<std::string> out;
        for (TreeItem* it : tree.visibleItems()) out.push_back(it->text());
        return out;
    }
};

using Names = std::vector<std::string>;

} // namespace

TEST_CASE("tree items nest, indent by depth and hide children when collapsed") {
    TreeSim t;
    CHECK(t.tree.itemCount() == 2);
    CHECK(t.scene.itemCount() == 2);
    CHECK(&t.scene.item(1) == &t.light);
    CHECK(t.sphere.parentItem() == &t.cube);
    CHECK(t.scene.parentItem() == nullptr);
    CHECK(t.sphere.treeView() == &t.tree);
    CHECK(t.sphere.depth() == 2);
    CHECK(t.scene.contains(t.sphere));
    CHECK(!t.cube.contains(t.light));
    CHECK(t.cube.icon() == "#");

    CHECK(t.visibleNames() == Names{"Scene", "Cube", "Sphere", "Light", "Camera"});
    // Each level is indented by indent() (16 by default); rows stack 24 px apart.
    const float x0 = t.scene.label().globalRect().min.x;
    CHECK(t.light.label().globalRect().min.x == doctest::Approx(x0 + 16.0f));
    CHECK(t.sphere.label().globalRect().min.x == doctest::Approx(x0 + 32.0f));
    CHECK(t.camera.row().globalRect().min.y - t.scene.row().globalRect().min.y == doctest::Approx(4 * 24.0f));
    CHECK(t.sphere.hasClass("knit-tree-item--leaf"));
    CHECK(!t.cube.hasClass("knit-tree-item--leaf"));

    std::vector<std::pair<std::string, bool>> expands;
    t.tree.onExpand([&](TreeItem& item, bool on) { expands.emplace_back(item.text(), on); });
    t.cube.setExpanded(false);
    t.frame();
    CHECK(t.visibleNames() == Names{"Scene", "Cube", "Light", "Camera"});
    CHECK(t.light.row().globalRect().min.y == doctest::Approx(t.cube.row().globalRect().max.y));
    REQUIRE(expands.size() == 1);
    CHECK(expands[0] == std::pair<std::string, bool>{"Cube", false});

    t.sphere.reveal();
    CHECK(t.cube.expanded());

    t.sphere.setData(42);
    CHECK(t.tree.findByData(42) == &t.sphere);
    CHECK(t.tree.findByData(7) == nullptr);

    t.tree.setIndent(10.0f);
    t.frame();
    CHECK(t.sphere.label().globalRect().min.x == doctest::Approx(x0 + 20.0f));
}

TEST_CASE("tree items from markup") {
    Sim sim;
    const auto tpl = Template::fromString(R"(<ui>
        <TreeView name="tree" selection="multiple" indent="12" draggable="true">
            <TreeItem text="Fruit" expanded="true">
                <TreeItem text="Apple" icon="*"/>
                <TreeItem text="Pear"/>
            </TreeItem>
            <TreeItem text="Vegetables"><TreeItem text="Leek"/></TreeItem>
        </TreeView></ui>)");
    CHECK(tpl->diagnostics().empty());
    CHECK(tpl->instantiate(sim.doc.root()).empty());
    sim.frame();
    sim.frame();
    auto* tree = sim.doc.root().find<TreeView>("tree");
    REQUIRE(tree != nullptr);
    CHECK(tree->selectionMode() == TreeView::SelectionMode::Multiple);
    CHECK(tree->indent() == 12.0f);
    CHECK(tree->dragEnabled());
    REQUIRE(tree->itemCount() == 2);
    CHECK(tree->item(0).itemCount() == 2);
    CHECK(tree->item(0).item(0).icon() == "*");
    CHECK(!tree->item(1).expanded());
    CHECK(!tree->item(1).hasClass("knit-tree-item--leaf")); // has a child, collapsed
    CHECK(tree->visibleItems().size() == 4);

    const auto bad = Template::fromString(R"(<ui><TreeView selection="some"/><TreeItem expanded="maybe"/></ui>)");
    Document doc;
    CHECK(bad->instantiate(doc.root()).size() == 2);
}

TEST_CASE("clicking selects; Ctrl toggles and Shift selects a range in multiple mode") {
    TreeSim t;
    t.pressRow(t.cube);
    CHECK(t.selectedNames() == Names{"Cube"});
    CHECK(t.tree.currentItem() == &t.cube);
    CHECK(t.cube.selected());
    CHECK(t.cube.hasClass("knit-tree-item--selected"));
    CHECK(t.selectionChanges == 1);

    // Single mode (the default): modifiers still replace.
    t.pressRow(t.light, true);
    CHECK(t.selectedNames() == Names{"Light"});
    CHECK(!t.cube.selected());

    t.tree.setSelectionMode(TreeView::SelectionMode::Multiple);
    t.pressRow(t.cube, true);
    CHECK(t.selectedNames() == Names{"Light", "Cube"});
    t.pressRow(t.light, true);
    CHECK(t.selectedNames() == Names{"Cube"});
    CHECK(t.tree.currentItem() == &t.light); // the cursor stays where the user clicked

    // Shift: from the anchor (the last plain/Ctrl click) to the clicked row, in display order.
    t.pressRow(t.scene);
    t.pressRow(t.light, false, true);
    CHECK(t.selectedNames() == Names{"Scene", "Cube", "Sphere", "Light"});
    t.pressRow(t.cube, false, true); // the anchor stays at Scene
    CHECK(t.selectedNames() == Names{"Scene", "Cube"});

    // Clicking the empty space clears; clicking the same thing again changes nothing.
    const int before = t.selectionChanges;
    t.move(100.0f, 290.0f);
    t.down();
    t.up();
    CHECK(t.selectedNames().empty());
    CHECK(t.selectionChanges == before + 1);
    t.move(100.0f, 290.0f);
    t.down();
    t.up();
    CHECK(t.selectionChanges == before + 1);

    // Back to single keeps the most recent one.
    t.tree.setSelection({&t.cube, &t.camera});
    t.tree.setSelectionMode(TreeView::SelectionMode::Single);
    CHECK(t.selectedNames() == Names{"Camera"});
    t.tree.setSelectionMode(TreeView::SelectionMode::None);
    CHECK(t.selectedNames().empty());
    t.pressRow(t.cube);
    CHECK(t.selectedNames().empty());
}

TEST_CASE("the arrow and double-click expand; double-click and Enter activate; right-click asks for a menu") {
    TreeSim t;
    std::vector<std::string> activated;
    t.tree.onActivate([&](TreeItem& item) { activated.push_back(item.text()); });

    // The arrow toggles without selecting.
    const Rect arrow = t.cube.row().child(1).globalRect();
    t.move(arrow.center().x, arrow.center().y);
    t.down();
    t.up();
    CHECK(!t.cube.expanded());
    CHECK(t.selectedNames().empty());
    t.move(arrow.center().x, arrow.center().y);
    t.down();
    t.up();
    CHECK(t.cube.expanded());

    t.pressRow(t.cube);
    t.pressRow(t.cube, false, false, 2);
    CHECK(!t.cube.expanded());
    CHECK(activated == Names{"Cube"});
    t.pressRow(t.light, false, false, 2); // a leaf: activates only
    CHECK(activated == Names{"Cube", "Light"});

    REQUIRE(t.tree.focus());
    t.key(Key::Enter);
    CHECK(activated.back() == "Light");

    TreeItem* menuItem = &t.scene;
    Vec2 menuPos;
    t.tree.onContextMenu([&](TreeItem* item, Vec2 pos) {
        menuItem = item;
        menuPos = pos;
    });
    t.pressRow(t.camera, false, false, 1, MouseButton::Right);
    CHECK(menuItem == &t.camera);
    CHECK(t.selectedNames() == Names{"Camera"}); // right-click selects what it opens a menu for
    CHECK(menuPos.y == doctest::Approx(t.camera.row().globalRect().center().y));
    t.move(100.0f, 290.0f);
    t.in.addMouseButton(MouseButton::Right, true);
    t.frame();
    t.in.addMouseButton(MouseButton::Right, false);
    t.frame();
    CHECK(menuItem == nullptr);
}

TEST_CASE("keyboard navigation moves the current item through visible rows") {
    TreeSim t;
    t.tree.setSelectionMode(TreeView::SelectionMode::Multiple);
    REQUIRE(t.tree.focus());
    t.key(Key::Down); // nothing current yet: the first row
    CHECK(t.selectedNames() == Names{"Scene"});
    t.key(Key::Down);
    t.key(Key::Down);
    CHECK(t.selectedNames() == Names{"Sphere"});
    t.key(Key::Left); // a leaf: to its parent
    CHECK(t.selectedNames() == Names{"Cube"});
    t.key(Key::Left); // expanded: collapse
    CHECK(!t.cube.expanded());
    CHECK(t.selectedNames() == Names{"Cube"});
    t.key(Key::Down); // Sphere is hidden now
    CHECK(t.selectedNames() == Names{"Light"});
    t.key(Key::Up);
    t.key(Key::Right); // collapsed: expand
    CHECK(t.cube.expanded());
    t.key(Key::Right); // expanded: first child
    CHECK(t.selectedNames() == Names{"Sphere"});
    t.key(Key::Down, true); // Shift extends
    t.key(Key::Down, true);
    CHECK(t.selectedNames() == Names{"Sphere", "Light", "Camera"});
    t.key(Key::Home);
    CHECK(t.selectedNames() == Names{"Scene"});
    t.key(Key::End);
    CHECK(t.selectedNames() == Names{"Camera"});
    t.key(Key::Space); // toggles in multiple mode
    CHECK(t.selectedNames().empty());
    CHECK(t.tree.currentItem() == &t.camera);

    // Collapsing a parent of the current item moves the cursor to it.
    t.tree.setCurrentItem(&t.sphere);
    t.scene.setExpanded(false);
    CHECK(t.tree.currentItem() == &t.scene);
}

TEST_CASE("dragging selected rows moves them before, after or into another row") {
    TreeSim t;
    t.tree.setDragEnabled(true);
    std::vector<TreeDrop> drops;

    // Into Camera (middle of its row): Light becomes Camera's child, keeps its selection.
    t.pressRow(t.light);
    t.drag(t.light, &t.camera, 0.5f);
    CHECK(t.light.parentItem() == &t.camera);
    CHECK(t.camera.expanded());
    CHECK(t.light.depth() == 1);
    CHECK(t.selectedNames() == Names{"Light"});
    CHECK(t.visibleNames() == Names{"Scene", "Cube", "Sphere", "Camera", "Light"});
    t.frame();
    CHECK(t.light.label().globalRect().min.x == doctest::Approx(t.camera.label().globalRect().min.x + 16.0f)); // re-indented
    CHECK(t.scene.itemCount() == 1);

    // Before Scene (top quarter of its row): to the top level, first.
    t.drag(t.light, &t.scene, 0.1f);
    CHECK(t.light.parentItem() == nullptr);
    CHECK(&t.tree.item(0) == &t.light);
    t.frame();
    CHECK(t.camera.hasClass("knit-tree-item--leaf")); // no children left

    // After Cube (bottom quarter): next to Cube inside Scene.
    t.drag(t.light, &t.cube, 0.9f);
    CHECK(t.light.parentItem() == &t.scene);
    CHECK(&t.scene.item(1) == &t.light);

    // Onto the empty space: end of the top level.
    t.drag(t.light, nullptr);
    CHECK(&t.tree.item(t.tree.itemCount() - 1) == &t.light);

    // Into its own child: refused.
    t.pressRow(t.cube);
    t.drag(t.cube, &t.sphere, 0.5f);
    CHECK(t.sphere.parentItem() == &t.cube);
    CHECK(t.cube.parentItem() == &t.scene);

    // Several at once, top-most only, in display order; the callback can take over.
    t.tree.setSelectionMode(TreeView::SelectionMode::Multiple);
    t.tree.setSelection({&t.sphere, &t.camera, &t.cube});
    t.frame();
    t.tree.onDrop([&](const TreeDrop& d) {
        drops.push_back(d);
        return false; // the app applies it to its data and rebuilds
    });
    t.drag(t.camera, &t.light, 0.5f);
    REQUIRE(drops.size() == 1);
    CHECK(drops[0].items == std::vector<TreeItem*>{&t.cube, &t.camera}); // Sphere moves with Cube
    CHECK(drops[0].target == &t.light);
    CHECK(drops[0].position == DropPosition::Inside);
    CHECK(t.camera.parentItem() == nullptr); // vetoed: nothing moved

    // A press on a selected row that does not move is a click: it selects just that row.
    t.pressRow(t.camera);
    CHECK(t.selectedNames() == Names{"Camera"});
    CHECK(drops.size() == 1);
}

TEST_CASE("rename in place: Enter commits through onRename, Escape cancels") {
    TreeSim t;
    std::vector<std::string> requests;
    bool accept = true;
    t.tree.onRename([&](TreeItem&, const std::string& text) {
        requests.push_back(text);
        return accept;
    });

    REQUIRE(t.tree.beginRename(t.cube));
    t.frame();
    CHECK(t.tree.renaming());
    auto* field = t.cube.row().find<TextField>();
    REQUIRE(field != nullptr);
    CHECK(field->focused());
    CHECK(field->value() == "Cube");
    CHECK(field->selectionEnd() - field->selectionStart() == 4); // all selected: typing replaces
    t.type("Box");
    t.key(Key::Enter);
    CHECK(!t.tree.renaming());
    CHECK(requests == Names{"Box"});
    CHECK(t.cube.text() == "Box");
    CHECK(t.cube.row().find<TextField>() == nullptr);
    CHECK(t.tree.focused()); // back to the tree for more keyboard work

    REQUIRE(t.tree.beginRename(t.cube));
    t.type("Nope");
    t.key(Key::Escape);
    CHECK(!t.tree.renaming());
    CHECK(t.cube.text() == "Box");
    CHECK(requests.size() == 1);

    // Clicking another row commits; a vetoed rename keeps the old text.
    accept = false;
    REQUIRE(t.tree.beginRename(t.light));
    t.type("Lamp");
    t.pressRow(t.camera);
    CHECK(!t.tree.renaming());
    CHECK(requests.back() == "Lamp");
    CHECK(t.light.text() == "Light");
    CHECK(t.selectedNames() == Names{"Camera"});
}

TEST_CASE("removed items leave the selection; clearItems empties the tree") {
    TreeSim t;
    t.tree.setSelectionMode(TreeView::SelectionMode::Multiple);
    t.tree.setSelection({&t.sphere, &t.camera});
    CHECK(t.tree.currentItem() == &t.camera);
    t.cube.removeFromParent(); // takes Sphere with it
    CHECK(t.selectedNames() == Names{"Camera"});
    t.camera.removeFromParent();
    CHECK(t.selectedNames().empty());
    CHECK(t.tree.currentItem() == nullptr);

    const int before = t.selectionChanges;
    t.tree.setSelection({&t.light});
    t.tree.clearItems();
    CHECK(t.tree.itemCount() == 0);
    CHECK(t.selectedNames().empty());
    CHECK(t.selectionChanges == before + 1); // only clearItems notified (setSelection without notify)
}

TEST_CASE("scrollToItem works for items not laid out yet") {
    // postLayout() runs before the global rects of new descendants are updated; scrolling must
    // use layout positions (regression: the view stayed at the top).
    test::Sim s;
    auto& tree = s.doc.root().add<TreeView>();
    tree.style().height = px(200);
    TreeItem* last = nullptr;
    for (int i = 0; i < 50; ++i) last = &tree.addItem("item " + std::to_string(i));
    tree.scrollToItem(*last); // before the first layout
    s.frame();
    s.frame();
    CHECK(tree.scrollOffset() == doctest::Approx(tree.maxScrollOffset()));

    TreeItem& parent = tree.item(3); // a nested item added later, inside a folded parent
    TreeItem& deep = parent.addItem("deep");
    tree.scrollToItem(deep); // reveals and scrolls up to it
    s.frame();
    CHECK(parent.expanded());
    const Rect view = tree.globalRect();
    CHECK(deep.row().globalRect().min.y >= view.min.y);
    CHECK(deep.row().globalRect().max.y <= view.max.y);
}
