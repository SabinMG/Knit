#include "knit/retained/widgets/TreeView.hpp"

#include <algorithm>
#include <cmath>

#include "knit/retained/Document.hpp"
#include "knit/retained/Events.hpp"
#include "knit/retained/Paint.hpp"
#include "knit/retained/widgets/TextField.hpp"

namespace knit::retained {

namespace {

/// The expand/collapse chevron: points right when collapsed, down when expanded. Drawn in
/// its `color`; hidden on items without children.
class TreeArrow : public WidgetT<TreeArrow, Widget> {
public:
    explicit TreeArrow(const TreeItem& item) : m_item(item) {}
    [[nodiscard]] std::string_view typeName() const override { return "TreeArrow"; }

    void paintContent(PaintContext& ctx) override {
        const Rect r = ctx.contentBox;
        if (r.width() <= 0.0f || r.height() <= 0.0f) return;
        const Vec2 c = r.center();
        const float h = std::min(r.width(), r.height()) * 0.22f;
        const Color color = computedStyle().color;
        const float t = std::max(1.0f, ctx.px(1.25f));
        if (m_item.expanded()) {
            const Vec2 pts[] = {{c.x - h * 1.2f, c.y - h * 0.5f}, {c.x, c.y + h * 0.7f}, {c.x + h * 1.2f, c.y - h * 0.5f}};
            ctx.list.polyline(pts, color, t);
        } else {
            const Vec2 pts[] = {{c.x - h * 0.5f, c.y - h * 1.2f}, {c.x + h * 0.7f, c.y}, {c.x - h * 0.5f, c.y + h * 1.2f}};
            ctx.list.polyline(pts, color, t);
        }
    }

private:
    const TreeItem& m_item;
};

/// The TreeItem `w` belongs to (itself or its nearest TreeItem ancestor) below `view`.
TreeItem* owningItem(Widget* w, const Widget* view) {
    for (; w && w != view; w = w->parent())
        if (auto* item = dynamic_cast<TreeItem*>(w)) return item;
    return nullptr;
}

bool isInside(const Widget* w, const Widget* ancestor) {
    for (; w; w = w->parent())
        if (w == ancestor) return true;
    return false;
}

} // namespace

// ---- TreeItem -------------------------------------------------------------------------------

TreeItem::TreeItem(std::string text, std::string icon) {
    addClass("knit-tree-item");
    addClass("knit-tree-item--leaf");
    m_row = &add<Widget>().addClass("knit-tree-item__row");
    m_indent = &m_row->add<Widget>().addClass("knit-tree-item__indent");
    m_arrow = &m_row->add<TreeArrow>(*this).addClass("knit-tree-item__arrow");
    m_arrow->style().visibility = Visibility::Hidden;
    m_icon = &m_row->add<Label>().addClass("knit-tree-item__icon");
    m_label = &m_row->add<Label>().addClass("knit-tree-item__label");
    m_children = &add<Widget>().addClass("knit-tree-item__children");
    m_children->style().display = Display::None;
    setIcon(std::move(icon));
    setText(std::move(text));
}

TreeItem& TreeItem::setText(std::string text) {
    m_label->setText(std::move(text));
    return *this;
}

TreeItem& TreeItem::setIcon(std::string icon) {
    m_icon->style().display = icon.empty() ? Display::None : Display::Flex;
    m_icon->setText(std::move(icon));
    return *this;
}

TreeItem& TreeItem::addItem(std::string text, std::string icon) {
    TreeItem& child = m_children->add<TreeItem>(std::move(text), std::move(icon));
    updateLeaf();
    return child;
}

std::size_t TreeItem::itemCount() const noexcept {
    std::size_t n = 0;
    for (std::size_t i = 0; i < m_children->childCount(); ++i)
        if (dynamic_cast<const TreeItem*>(&m_children->child(i))) ++n;
    return n;
}

TreeItem& TreeItem::item(std::size_t i) const {
    for (std::size_t c = 0; c < m_children->childCount(); ++c)
        if (auto* it = dynamic_cast<TreeItem*>(&m_children->child(c)); it && i-- == 0) return *it;
    throw std::out_of_range("TreeItem::item: index out of range");
}

TreeItem* TreeItem::parentItem() const {
    // this → __children → parent item (or the view's content container)
    Widget* container = parent();
    return container ? dynamic_cast<TreeItem*>(container->parent()) : nullptr;
}

TreeView* TreeItem::treeView() const {
    for (Widget* w = parent(); w; w = w->parent())
        if (auto* view = dynamic_cast<TreeView*>(w)) return view;
    return nullptr;
}

int TreeItem::depth() const {
    int d = 0;
    for (const TreeItem* p = parentItem(); p; p = p->parentItem()) ++d;
    return d;
}

bool TreeItem::contains(const TreeItem& other) const {
    for (const TreeItem* p = &other; p; p = p->parentItem())
        if (p == this) return true;
    return false;
}

TreeItem& TreeItem::setExpanded(bool expanded) {
    if (expanded == m_expanded) return *this;
    m_expanded = expanded;
    m_children->style().display = expanded ? Display::Flex : Display::None;
    if (expanded) addClass("knit-tree-item--expanded");
    else removeClass("knit-tree-item--expanded");
    m_arrow->markRepaint();
    if (TreeView* view = treeView()) {
        // Collapsing hides the keyboard cursor's row: move it here.
        if (!expanded)
            if (TreeItem* current = view->currentItem(); current && current != this && contains(*current)) view->setCurrentItem(this);
        if (view->m_onExpand) view->m_onExpand(*this, expanded);
    }
    return *this;
}

TreeItem& TreeItem::reveal() {
    for (TreeItem* p = parentItem(); p; p = p->parentItem()) p->setExpanded(true);
    return *this;
}

void TreeItem::setSelected(bool selected) {
    if (selected == m_selected) return;
    m_selected = selected;
    if (selected) addClass("knit-tree-item--selected");
    else removeClass("knit-tree-item--selected");
}

void TreeItem::setCurrent(bool current) {
    if (current) addClass("knit-tree-item--current");
    else removeClass("knit-tree-item--current");
}

void TreeItem::updateIndent() {
    const TreeView* view = treeView();
    const float w = static_cast<float>(depth()) * (view ? view->indent() : 16.0f);
    if (w == m_indentApplied) return;
    m_indentApplied = w;
    m_indent->style().width = px(w);
}

void TreeItem::updateLeaf() {
    const bool leaf = itemCount() == 0;
    if (leaf == m_leaf) return;
    m_leaf = leaf;
    m_arrow->style().visibility = leaf ? Visibility::Hidden : Visibility::Visible;
    if (leaf) addClass("knit-tree-item--leaf");
    else removeClass("knit-tree-item--leaf");
}

void TreeItem::onAttach(Document&) {
    updateIndent(); // depth may have changed (new parent, moved by a drop)
    updateLeaf();
}

void TreeItem::postLayout() {
    // Child items added or removed directly in the container (markup, code, drops).
    updateLeaf();
    updateIndent();
}

void TreeItem::defaultAction(Event& e) {
    // The arrow toggles; the press must not also select or start a drag.
    if (e.type == EventType::PointerDown && e.target == m_arrow &&
        static_cast<const PointerEvent&>(e).button == MouseButton::Left && !m_leaf) {
        setExpanded(!m_expanded);
        e.stopPropagation();
    }
}

// ---- TreeView -------------------------------------------------------------------------------

TreeView::TreeView() {
    addClass("knit-tree-view");
    setFocusable(true);
    m_dropIndicator = &add<Widget>().addClass("knit-tree-view__drop-indicator");
    m_dropIndicator->style().position = Position::Absolute;
    m_dropIndicator->style().display = Display::None;
    m_dropIndicator->style().pointerEvents = PointerEvents::None;
}

TreeItem& TreeView::addItem(std::string text, std::string icon) {
    return contentContainer().add<TreeItem>(std::move(text), std::move(icon));
}

std::size_t TreeView::itemCount() const noexcept {
    Widget& c = const_cast<TreeView*>(this)->contentContainer();
    std::size_t n = 0;
    for (std::size_t i = 0; i < c.childCount(); ++i)
        if (dynamic_cast<const TreeItem*>(&c.child(i))) ++n;
    return n;
}

TreeItem& TreeView::item(std::size_t i) const {
    Widget& c = const_cast<TreeView*>(this)->contentContainer();
    for (std::size_t k = 0; k < c.childCount(); ++k)
        if (auto* it = dynamic_cast<TreeItem*>(&c.child(k)); it && i-- == 0) return *it;
    throw std::out_of_range("TreeView::item: index out of range");
}

void TreeView::clearItems() {
    if (renaming()) endRename(false);
    const bool had = !selectedItems().empty();
    contentContainer().clear();
    m_selection.clear();
    m_current = {};
    if (had) notifySelection();
}

TreeItem* TreeView::findByData(std::uint64_t data) const {
    TreeItem* found = nullptr;
    const_cast<TreeView*>(this)->contentContainer().forEach([&](Widget& w) {
        if (found) return;
        if (auto* it = dynamic_cast<TreeItem*>(&w); it && it->data() == data) found = it;
    });
    return found;
}

std::vector<TreeItem*> TreeView::visibleItems() const {
    std::vector<TreeItem*> out;
    auto visit = [&](auto&& self, Widget& container) -> void {
        for (std::size_t i = 0; i < container.childCount(); ++i) {
            auto* it = dynamic_cast<TreeItem*>(&container.child(i));
            if (!it) continue;
            out.push_back(it);
            if (it->expanded()) self(self, it->contentContainer());
        }
    };
    visit(visit, const_cast<TreeView*>(this)->contentContainer());
    return out;
}

// ---- Selection ------------------------------------------------------------------------------

TreeView& TreeView::setSelectionMode(SelectionMode mode) {
    m_mode = mode;
    if (mode == SelectionMode::None) clearSelection();
    else if (mode == SelectionMode::Single) {
        auto items = selectedItems();
        if (items.size() > 1) setSelection({items.back()});
    }
    return *this;
}

void TreeView::pruneSelection() const {
    std::erase_if(m_selection, [this](const WidgetHandle& h) {
        auto* it = h.as<TreeItem>();
        return !it || it->treeView() != this;
    });
}

std::vector<TreeItem*> TreeView::selectedItems() const {
    pruneSelection();
    std::vector<TreeItem*> out;
    out.reserve(m_selection.size());
    for (const WidgetHandle& h : m_selection) out.push_back(h.as<TreeItem>());
    return out;
}

TreeItem* TreeView::currentItem() const {
    auto* it = m_current.as<TreeItem>();
    return it && it->treeView() == this ? it : nullptr;
}

void TreeView::setCurrentItem(TreeItem* item) {
    if (TreeItem* old = currentItem()) old->setCurrent(false);
    m_current = item ? item->handle() : WidgetHandle{};
    if (item) item->setCurrent(true);
}

void TreeView::notifySelection() {
    if (m_onSelectionChange) m_onSelectionChange();
}

void TreeView::setSelection(const std::vector<TreeItem*>& items, bool notify) {
    const std::size_t remembered = m_selection.size(); // includes items removed since (a change too)
    const std::vector<TreeItem*> before = selectedItems();
    for (TreeItem* it : before) it->setSelected(false);
    m_selection.clear();
    if (m_mode != SelectionMode::None)
        for (TreeItem* it : items) {
            if (!it || it->treeView() != this || it->selected()) continue;
            if (m_mode == SelectionMode::Single && !m_selection.empty()) {
                m_selection.front().as<TreeItem>()->setSelected(false);
                m_selection.clear();
            }
            it->setSelected(true);
            m_selection.push_back(it->handle());
        }
    if (!items.empty() && items.back() && items.back()->treeView() == this) {
        setCurrentItem(items.back());
        m_anchor = items.back()->handle();
    }
    if (notify && (selectedItems() != before || remembered != before.size())) notifySelection();
}

void TreeView::clearSelection(bool notify) { setSelection({}, notify); }

void TreeView::select(TreeItem& item, SelectAction action, bool notify) {
    if (item.treeView() != this || m_mode == SelectionMode::None) return;
    if (m_mode == SelectionMode::Single) action = SelectAction::Replace;
    std::vector<TreeItem*> next = selectedItems();
    switch (action) {
    case SelectAction::Replace: next = {&item}; break;
    case SelectAction::Add:
        std::erase(next, &item);
        next.push_back(&item);
        break;
    case SelectAction::Toggle:
        if (item.selected()) std::erase(next, &item);
        else next.push_back(&item);
        break;
    case SelectAction::Range: {
        auto* anchor = m_anchor.as<TreeItem>();
        if (!anchor || anchor->treeView() != this) anchor = currentItem();
        const auto rows = visibleItems();
        const auto a = std::find(rows.begin(), rows.end(), anchor);
        const auto b = std::find(rows.begin(), rows.end(), &item);
        if (a == rows.end() || b == rows.end()) {
            next = {&item};
            break;
        }
        next.clear();
        // From the anchor towards the item, so the item ends up last (the most recent).
        const std::ptrdiff_t step = a <= b ? 1 : -1;
        for (auto i = a;; i += step) {
            next.push_back(*i);
            if (i == b) break;
        }
        const WidgetHandle keep = anchor->handle();
        setSelection(next, notify);
        m_anchor = keep; // the next Shift+click or Shift+arrow still ranges from here
        return;
    }
    }
    setSelection(next, notify);
    setCurrentItem(&item); // also after a Toggle that deselected it: the cursor stays where the user clicked
    m_anchor = item.handle();
}

void TreeView::scrollToItem(TreeItem& item) {
    if (item.treeView() != this) return;
    item.reveal();
    m_scrollTarget = item.handle(); // its rectangle is known after the next layout
    if (!item.layoutDirty() && !layoutDirty()) scrollIntoView(item.row());
}

TreeView& TreeView::setIndent(float pixels) {
    m_indent = std::max(0.0f, pixels);
    contentContainer().forEach([](Widget& w) {
        if (auto* it = dynamic_cast<TreeItem*>(&w)) it->updateIndent();
    });
    return *this;
}

// ---- Pointer --------------------------------------------------------------------------------

TreeItem* TreeView::itemAt(Vec2 point) const {
    for (TreeItem* it : visibleItems()) {
        const Rect& r = it->row().globalRect();
        if (point.y >= r.min.y && point.y < r.max.y) return it;
    }
    return nullptr;
}

TreeDrop TreeView::dropAt(Vec2 point) const {
    TreeDrop drop;
    for (TreeItem* it : selectedItems()) {
        // Top-most only: an item inside another dragged one moves with it.
        bool nested = false;
        for (TreeItem* other : selectedItems())
            if (other != it && other->contains(*it)) nested = true;
        if (!nested) drop.items.push_back(it);
    }
    // Keep display order, so the moved items keep theirs.
    const auto rows = visibleItems();
    std::stable_sort(drop.items.begin(), drop.items.end(), [&](TreeItem* a, TreeItem* b) {
        return std::find(rows.begin(), rows.end(), a) < std::find(rows.begin(), rows.end(), b);
    });
    TreeItem* target = itemAt(point);
    if (!target) return drop; // empty space: end of the top level
    const Rect& r = target->row().globalRect();
    const float f = r.height() > 0.0f ? (point.y - r.min.y) / r.height() : 0.5f;
    drop.target = target;
    drop.position = f < 0.25f ? DropPosition::Before : f > 0.75f ? DropPosition::After : DropPosition::Inside;
    return drop;
}

void TreeView::pressItem(TreeItem& item, const PointerEvent& p) {
    const bool multi = m_mode == SelectionMode::Multiple;
    if (multi && p.modifiers.shift) select(item, SelectAction::Range, true);
    else if (multi && (p.modifiers.ctrl || p.modifiers.shortcut)) select(item, SelectAction::Toggle, true);
    else select(item, SelectAction::Replace, true);
}

void TreeView::defaultAction(Event& e) {
    ScrollView::defaultAction(e); // wheel
    Document* doc = document();
    if (!doc) return;
    if (m_renameField && isInside(e.target, m_renameField)) return; // the field handles its own input

    switch (e.type) {
    case EventType::PointerDown: {
        const auto& p = static_cast<const PointerEvent&>(e);
        TreeItem* item = owningItem(e.target, this);
        if (item && !item->row().globalRect().contains(p.position)) item = nullptr; // below its row: its children
        if (p.button == MouseButton::Right) {
            if (item && !item->selected()) select(*item, SelectAction::Replace, true);
            if (m_onContextMenu) m_onContextMenu(item, p.position);
            e.stopPropagation();
            break;
        }
        if (p.button != MouseButton::Left) break;
        if (renaming()) endRename(true);
        if (!item) {
            if (!(p.modifiers.ctrl || p.modifiers.shortcut || p.modifiers.shift)) clearSelection(true);
            break;
        }
        if (p.clickCount == 2) {
            if (!item->selected()) select(*item, SelectAction::Replace, true);
            setCurrentItem(item);
            if (!item->m_leaf) item->setExpanded(!item->expanded());
            if (m_onActivate) m_onActivate(*item);
            e.stopPropagation();
            break;
        }
        const bool plain = !(p.modifiers.ctrl || p.modifiers.shortcut || p.modifiers.shift);
        // Pressing an already selected row may start dragging the whole selection: select on
        // release instead, if it turns out to be a click.
        m_pressDeferred = m_dragEnabled && plain && item->selected();
        if (!m_pressDeferred) pressItem(*item, p);
        if (m_dragEnabled && item->selected()) {
            m_pressItem = item->handle();
            m_pressPos = p.position;
            m_dragging = false;
            doc->capturePointer(*this);
        }
        e.stopPropagation();
        break;
    }
    case EventType::PointerMove: {
        if (doc->pointerCapture() != this || !m_pressItem) break;
        const auto& p = static_cast<const PointerEvent&>(e);
        const Vec2 d = p.position - m_pressPos;
        if (!m_dragging && d.x * d.x + d.y * d.y >= 16.0f) {
            m_dragging = true;
            m_pressDeferred = false;
        }
        if (m_dragging) updateDrag(p.position);
        break;
    }
    case EventType::PointerUp: {
        if (doc->pointerCapture() != this || !m_pressItem) break;
        const auto& p = static_cast<const PointerEvent&>(e);
        doc->releasePointer();
        if (m_dragging) finishDrag(p.position);
        else if (m_pressDeferred)
            if (auto* item = m_pressItem.as<TreeItem>()) select(*item, SelectAction::Replace, true);
        m_pressItem = {};
        m_pressDeferred = false;
        m_dragging = false;
        endDragFeedback();
        break;
    }
    case EventType::KeyDown:
        if (e.target == this) handleKey(static_cast<const KeyDownEvent&>(e), e);
        break;
    default: break;
    }
}

void TreeView::updateDrag(Vec2 point) {
    const TreeDrop drop = dropAt(point);
    bool valid = !drop.items.empty();
    for (TreeItem* it : drop.items)
        if (drop.target && it->contains(*drop.target)) valid = false;
    endDragFeedback();
    if (!valid) return;
    const Rect view = globalRect();
    Style& s = m_dropIndicator->style();
    if (drop.target && drop.position == DropPosition::Inside) {
        drop.target->addClass("knit-tree-item--drop-target");
        m_dropHighlight = drop.target->handle();
        return;
    }
    // A line between rows (or under the last row for the empty space).
    float y = 0.0f, x = 0.0f;
    if (drop.target) {
        const Rect& r = drop.target->row().globalRect();
        y = drop.position == DropPosition::Before ? r.min.y : r.max.y;
        x = static_cast<float>(drop.target->depth()) * m_indent;
    } else {
        const auto rows = visibleItems();
        y = rows.empty() ? view.min.y : rows.back()->row().globalRect().max.y;
    }
    s.display = Display::Flex;
    s.left = px(x);
    s.right = px(0.0f);
    s.top = px(std::round(y - view.min.y - 1.0f));
    s.height = px(2.0f);
}

void TreeView::endDragFeedback() {
    if (m_dropIndicator->inlineStyle().display != Display::None) m_dropIndicator->style().display = Display::None;
    if (auto* hl = m_dropHighlight.as<TreeItem>()) hl->removeClass("knit-tree-item--drop-target");
    m_dropHighlight = {};
}

void TreeView::finishDrag(Vec2 point) {
    const TreeDrop drop = dropAt(point);
    if (drop.items.empty()) return;
    for (TreeItem* it : drop.items)
        if (drop.target && it->contains(*drop.target)) return; // into itself
    if (!m_onDrop || m_onDrop(drop)) applyDrop(drop);
}

void TreeView::applyDrop(const TreeDrop& drop) {
    Widget* container = nullptr;
    TreeItem* after = nullptr; // insert after this item (nullptr: at the position computed below)
    std::size_t index = 0;
    for (TreeItem* it : drop.items) {
        if (drop.target == it) continue; // dropped onto itself: stays
        std::unique_ptr<Widget> owned = it->parent()->detach(*it);
        if (!container) {
            if (!drop.target) {
                container = &contentContainer();
                index = container->childCount();
            } else if (drop.position == DropPosition::Inside) {
                container = &drop.target->contentContainer();
                index = container->childCount();
                drop.target->setExpanded(true);
            } else {
                container = drop.target->parent();
                index = container->indexOf(*drop.target) + (drop.position == DropPosition::After ? 1 : 0);
            }
        } else if (after) {
            index = container->indexOf(*after) + 1;
        }
        container->insert(index, std::move(owned));
        after = it;
    }
    // Detaching dropped them from the selection's document: they are back, keep them selected.
    for (TreeItem* it : drop.items) it->reveal();
}

// ---- Keyboard -------------------------------------------------------------------------------

void TreeView::moveCurrent(TreeItem* to, bool extend) {
    if (!to) return;
    if (extend && m_mode == SelectionMode::Multiple) select(*to, SelectAction::Range, true);
    else if (m_mode != SelectionMode::None) select(*to, SelectAction::Replace, true);
    else setCurrentItem(to);
    scrollToItem(*to);
}

void TreeView::handleKey(const KeyDownEvent& k, Event& e) {
    const auto rows = visibleItems();
    if (rows.empty()) return;
    TreeItem* cur = currentItem();
    const auto at = std::find(rows.begin(), rows.end(), cur);
    const bool has = at != rows.end();
    const bool shift = k.modifiers.shift;
    switch (k.key) {
    case Key::Down: moveCurrent(has && at + 1 != rows.end() ? *(at + 1) : (has ? cur : rows.front()), shift); break;
    case Key::Up: moveCurrent(has && at != rows.begin() ? *(at - 1) : (has ? cur : rows.front()), shift); break;
    case Key::Home: moveCurrent(rows.front(), shift); break;
    case Key::End: moveCurrent(rows.back(), shift); break;
    case Key::Left:
        if (!cur) break;
        if (cur->expanded() && !cur->m_leaf) cur->setExpanded(false);
        else if (TreeItem* p = cur->parentItem()) moveCurrent(p, false);
        break;
    case Key::Right:
        if (!cur || cur->m_leaf) break;
        if (!cur->expanded()) cur->setExpanded(true);
        else moveCurrent(&cur->item(0), false);
        break;
    case Key::Space:
        if (cur && m_mode == SelectionMode::Multiple && !k.repeat) select(*cur, SelectAction::Toggle, true);
        break;
    case Key::Enter:
        if (cur && m_onActivate && !k.repeat) m_onActivate(*cur);
        break;
    default: return;
    }
    e.stopPropagation();
}

// ---- Rename ---------------------------------------------------------------------------------

bool TreeView::beginRename(TreeItem& item) {
    if (item.treeView() != this) return false;
    if (renaming()) endRename(true);
    item.reveal();
    Widget& row = item.row();
    auto& field = static_cast<TextField&>(row.insert(row.indexOf(item.label()) + 1, std::make_unique<TextField>(item.text())));
    field.addClass("knit-tree-item__rename");
    item.label().style().display = Display::None;
    m_renameField = &field;
    m_renameItem = item.handle();
    // Enter commits, Escape cancels; both return to the tree for more keyboard work.
    field.on<KeyDownEvent>([this](KeyDownEvent& k) {
        if (k.key != Key::Enter && k.key != Key::Escape) return;
        endRename(k.key == Key::Enter);
        focus();
        k.preventDefault();
    });
    field.on<FocusOutEvent>([this](FocusOutEvent&) { endRename(true); }); // clicked elsewhere
    field.focus();
    field.selectAll();
    scrollToItem(item);
    return true;
}

void TreeView::endRename(bool commit) {
    TextField* field = m_renameField;
    if (!field) return;
    m_renameField = nullptr; // re-entry (the field's FocusOut while it is removed)
    auto* item = m_renameItem.as<TreeItem>();
    m_renameItem = {};
    const std::string text = field->value();
    field->removeFromParent();
    if (!item) return;
    item->label().style().display = Display::Flex;
    if (commit && text != item->text() && (!m_onRename || m_onRename(*item, text))) item->setText(text);
}

void TreeView::postLayout() {
    ScrollView::postLayout();
    if (auto* target = m_scrollTarget.as<TreeItem>()) {
        m_scrollTarget = {};
        if (target->treeView() == this) scrollIntoView(target->row());
    }
}

} // namespace knit::retained
