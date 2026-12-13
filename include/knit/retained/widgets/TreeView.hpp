#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "knit/retained/Widget.hpp"
#include "knit/retained/widgets/Label.hpp"
#include "knit/retained/widgets/ScrollView.hpp"

namespace knit::retained {

class TreeView;
class TextField;

/// One row of a TreeView, with its child items under it. Child items go into
/// contentContainer() (markup nests them by itself):
///     auto& scene = tree.addItem("Scene");
///     scene.addItem("Cube", "").setData(entityId);
///
///     <TreeView> <TreeItem text="Scene" expanded="true"> <TreeItem text="Cube"/> </TreeItem> </TreeView>
///
/// Parts: `.knit-tree-item__row` (the line you see: `__indent`, `__arrow`, `__icon`, `__label`,
/// then anything added to row()) and `.knit-tree-item__children`. State classes on the item:
/// `--selected`, `--current` (keyboard cursor), `--expanded`, `--leaf` (no child items),
/// `--drop-target` (something is being dropped into it). Style a row through its item:
///     .knit-tree-item--selected > .knit-tree-item__row { background-color: #3f5a8f; }
class TreeItem : public WidgetT<TreeItem, Widget> {
public:
    explicit TreeItem(std::string text = {}, std::string icon = {});

    [[nodiscard]] std::string_view typeName() const override { return "TreeItem"; }
    [[nodiscard]] Widget& contentContainer() override { return *m_children; }

    [[nodiscard]] const std::string& text() const { return m_label->text(); }
    TreeItem& setText(std::string text);
    /// Text shown before the label in `.knit-tree-item__icon`, typically an icon-font glyph.
    [[nodiscard]] const std::string& icon() const { return m_icon->text(); }
    TreeItem& setIcon(std::string icon);
    /// A number the app keeps with the item (an entity or database id).
    [[nodiscard]] std::uint64_t data() const noexcept { return m_data; }
    TreeItem& setData(std::uint64_t data) { m_data = data; return *this; }

    /// Adds a child item at the end.
    TreeItem& addItem(std::string text, std::string icon = {});
    [[nodiscard]] std::size_t itemCount() const noexcept;
    [[nodiscard]] TreeItem& item(std::size_t i) const;
    /// The item this one is nested in (nullptr at the top level).
    [[nodiscard]] TreeItem* parentItem() const;
    [[nodiscard]] TreeView* treeView() const;
    /// 0 for top-level items.
    [[nodiscard]] int depth() const;
    /// True if `other` is this item or nested anywhere under it.
    [[nodiscard]] bool contains(const TreeItem& other) const;

    [[nodiscard]] bool expanded() const noexcept { return m_expanded; }
    /// Shows or hides the child items; calls the view's onExpand callback when it changes.
    TreeItem& setExpanded(bool expanded);
    /// Expands every item above this one, so it is visible.
    TreeItem& reveal();
    [[nodiscard]] bool selected() const noexcept { return m_selected; }

    /// The visible row, for extra widgets after the label (a visibility toggle, a badge).
    [[nodiscard]] Widget& row() const noexcept { return *m_row; }
    [[nodiscard]] Label& label() const noexcept { return *m_label; }

protected:
    void defaultAction(Event& e) override;
    void onAttach(Document& doc) override;
    void postLayout() override;

private:
    friend class TreeView;
    void setSelected(bool selected);
    void setCurrent(bool current);
    void updateIndent();
    void updateLeaf();

    Widget* m_row = nullptr;
    Widget* m_indent = nullptr;
    Widget* m_arrow = nullptr;
    Label* m_icon = nullptr;
    Label* m_label = nullptr;
    Widget* m_children = nullptr;
    std::uint64_t m_data = 0;
    bool m_expanded = false;
    bool m_selected = false;
    bool m_leaf = true;
    float m_indentApplied = -1.0f;
};

/// Where dragged items are dropped, relative to the target item.
enum class DropPosition : std::uint8_t { Before, Inside, After };

/// A drag-and-drop request (see TreeView::onDrop).
struct TreeDrop {
    std::vector<TreeItem*> items; ///< what is dragged, top-most first (no item inside another)
    TreeItem* target = nullptr;   ///< nullptr: the empty space below the rows (end of the top level)
    DropPosition position = DropPosition::After;
};

/// A scrolling hierarchy of TreeItems with selection, keyboard navigation, expand/collapse,
/// rename in place and drag-and-drop. A ScrollView, so it scrolls by itself.
///
/// Mouse: click selects (Ctrl toggles, Shift selects a range, in Multiple mode); the arrow or a
/// double-click on an item with children expands it; double-click or Enter activates
/// (onActivate); right-click selects and asks for a context menu (onContextMenu); dragging
/// selected rows moves them (setDragEnabled): before, after or into a row, or onto the empty
/// space below the rows. Keys (while the view has focus): Up/Down move the current item
/// (Shift extends the selection), Left collapses or goes to the parent, Right expands or goes
/// to the first child, Home/End, Space toggles selection in Multiple mode.
///
/// The view changes items only for what the user does through it; code that owns the data
/// (a scene) can veto drops and renames, apply them itself and rebuild the items.
class TreeView : public WidgetT<TreeView, ScrollView> {
public:
    enum class SelectionMode : std::uint8_t { None, Single, Multiple };
    /// How select() combines with the current selection.
    enum class SelectAction : std::uint8_t { Replace, Toggle, Add, Range };

    TreeView();
    [[nodiscard]] std::string_view typeName() const override { return "TreeView"; }

    /// Adds a top-level item at the end.
    TreeItem& addItem(std::string text, std::string icon = {});
    [[nodiscard]] std::size_t itemCount() const noexcept;
    [[nodiscard]] TreeItem& item(std::size_t i) const;
    /// Removes every item.
    void clearItems();
    /// The first item (depth-first) whose data() is `data`, or nullptr.
    [[nodiscard]] TreeItem* findByData(std::uint64_t data) const;
    /// Items in display order, skipping the children of collapsed items.
    [[nodiscard]] std::vector<TreeItem*> visibleItems() const;

    // ---- Selection ----------------------------------------------------------------------------
    TreeView& setSelectionMode(SelectionMode mode);
    [[nodiscard]] SelectionMode selectionMode() const noexcept { return m_mode; }
    /// Selected items in the order they were selected (the last one is the most recent).
    [[nodiscard]] std::vector<TreeItem*> selectedItems() const;
    /// The keyboard cursor and the anchor of Shift ranges (usually the last clicked item).
    [[nodiscard]] TreeItem* currentItem() const;
    /// Changes the selection as a click with modifiers would; calls onSelectionChange if
    /// `notify` and something changed. Range selects from the current item to `item`.
    void select(TreeItem& item, SelectAction action = SelectAction::Replace, bool notify = false);
    /// Replaces the selection (current item = the last one).
    void setSelection(const std::vector<TreeItem*>& items, bool notify = false);
    void clearSelection(bool notify = false);
    void setCurrentItem(TreeItem* item);
    /// Expands its parents and scrolls so the item is visible (after the next layout if needed).
    void scrollToItem(TreeItem& item);

    // ---- Behaviour ----------------------------------------------------------------------------
    /// Logical pixels each level is indented (default 16).
    TreeView& setIndent(float pixels);
    [[nodiscard]] float indent() const noexcept { return m_indent; }
    TreeView& setDragEnabled(bool enabled) { m_dragEnabled = enabled; return *this; }
    [[nodiscard]] bool dragEnabled() const noexcept { return m_dragEnabled; }

    /// Shows a text field over the item's label. Enter or clicking away commits (onRename),
    /// Escape cancels. Returns false if the item is not in this view.
    bool beginRename(TreeItem& item);
    [[nodiscard]] bool renaming() const noexcept { return m_renameField != nullptr; }

    // ---- Callbacks ----------------------------------------------------------------------------
    TreeView& onSelectionChange(std::function<void()> fn) { m_onSelectionChange = std::move(fn); return *this; }
    /// Double-click or Enter on an item.
    TreeView& onActivate(std::function<void(TreeItem&)> fn) { m_onActivate = std::move(fn); return *this; }
    /// Right-click on an item (nullptr: on the empty space), with the document position.
    TreeView& onContextMenu(std::function<void(TreeItem*, Vec2)> fn) { m_onContextMenu = std::move(fn); return *this; }
    /// An item was expanded or collapsed (fill children lazily here).
    TreeView& onExpand(std::function<void(TreeItem&, bool)> fn) { m_onExpand = std::move(fn); return *this; }
    /// A drop the user made. Return true to let the view move the items (also what happens
    /// without a callback); false if you apply it to your data yourself, or reject it.
    /// Drops of an item into itself or its own children are never offered.
    TreeView& onDrop(std::function<bool(const TreeDrop&)> fn) { m_onDrop = std::move(fn); return *this; }
    /// A rename the user committed. Return true to accept (the view sets the text), false to
    /// keep the old text (or set it yourself).
    TreeView& onRename(std::function<bool(TreeItem&, const std::string&)> fn) { m_onRename = std::move(fn); return *this; }

    /// What a drop at a document point would do now (target nullptr, position After: the
    /// empty space). Exposed for tests and custom drag feedback.
    [[nodiscard]] TreeDrop dropAt(Vec2 point) const;

protected:
    void defaultAction(Event& e) override;
    void postLayout() override;

private:
    friend class TreeItem;
    [[nodiscard]] TreeItem* itemAt(Vec2 point) const;
    void pressItem(TreeItem& item, const PointerEvent& p);
    void moveCurrent(TreeItem* to, bool extend);
    void handleKey(const KeyDownEvent& k, Event& e);
    void notifySelection();
    void updateDrag(Vec2 point);
    void finishDrag(Vec2 point);
    void endDragFeedback();
    void applyDrop(const TreeDrop& drop);
    void endRename(bool commit);
    void pruneSelection() const;

    SelectionMode m_mode = SelectionMode::Single;
    mutable std::vector<WidgetHandle> m_selection;
    WidgetHandle m_current;
    WidgetHandle m_anchor; ///< where Shift ranges start
    WidgetHandle m_scrollTarget;
    float m_indent = 16.0f;
    bool m_dragEnabled = false;

    // Pointer press on a row: click-select is deferred to release when it could start a drag.
    WidgetHandle m_pressItem;
    Vec2 m_pressPos;
    bool m_pressDeferred = false;
    bool m_dragging = false;
    Widget* m_dropIndicator = nullptr;
    WidgetHandle m_dropHighlight;

    TextField* m_renameField = nullptr;
    WidgetHandle m_renameItem;

    std::function<void()> m_onSelectionChange;
    std::function<void(TreeItem&)> m_onActivate;
    std::function<void(TreeItem*, Vec2)> m_onContextMenu;
    std::function<void(TreeItem&, bool)> m_onExpand;
    std::function<bool(const TreeDrop&)> m_onDrop;
    std::function<bool(TreeItem&, const std::string&)> m_onRename;
};

} // namespace knit::retained
