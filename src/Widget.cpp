#include "knit/retained/Widget.hpp"

#include <algorithm>
#include <cassert>
#include <stdexcept>

#include "PaintCache.hpp"
#include "knit/retained/Binding.hpp"
#include "knit/retained/Document.hpp"
#include "knit/retained/LayoutEngine.hpp"
#include "knit/retained/Registry.hpp"
#include "knit/retained/StyleSheet.hpp"

namespace knit::retained {

/// A widget's live binding: which property, and the subscription that shows its changes.
struct BindingState {
    std::weak_ptr<detail::Signal> signal;
    Subscription subscription;
    bool writing = false; ///< the widget is writing: don't show the value back to it

    [[nodiscard]] PropertyBase* property() const {
        const auto s = signal.lock();
        return s ? s->owner : nullptr;
    }
};

Widget::Widget() = default;

Widget::~Widget() {
    if (m_handleSlot) *m_handleSlot = nullptr;
    // Children are destroyed by m_children; clear their parent link first so they don't
    // reach back into a half-destroyed parent.
    for (auto& c : m_children) c->m_parent = nullptr;
}

WidgetHandle Widget::handle() {
    if (!m_handleSlot) m_handleSlot = std::make_shared<Widget*>(this);
    return WidgetHandle(m_handleSlot);
}

// ---- Tree ------------------------------------------------------------------------------------

Widget& Widget::insert(std::size_t index, std::unique_ptr<Widget> child) {
    if (!child) throw std::invalid_argument("Widget::insert: null child");
    if (child->m_parent) throw std::invalid_argument("Widget::insert: child already has a parent");
    Widget& ref = *child;
    index = std::min(index, m_children.size());
    ref.m_parent = this;
    m_children.insert(m_children.begin() + static_cast<std::ptrdiff_t>(index), std::move(child));
    // The new subtree needs styling (new ancestors: inherited values and selectors) and layout.
    ref.markStyleDirtySubtree();
    ref.markLayoutDirty();
    if (m_document) ref.setDocument(m_document);
    return ref;
}

std::unique_ptr<Widget> Widget::detach(Widget& child) {
    const auto it = std::find_if(m_children.begin(), m_children.end(),
                                 [&](const auto& c) { return c.get() == &child; });
    if (it == m_children.end()) throw std::invalid_argument("Widget::detach: not a child of this element");
    std::unique_ptr<Widget> owned = std::move(*it);
    m_children.erase(it);
    owned->m_parent = nullptr;
    if (owned->m_document) owned->setDocument(nullptr);
    markLayoutDirty();
    return owned;
}

void Widget::remove(Widget& child) {
    Document* doc = m_document;
    std::unique_ptr<Widget> owned = detach(child);
    // During event dispatch a callback may remove an element whose code is still running (even
    // its own): keep it alive until dispatch ends.
    if (doc && doc->dispatching()) doc->deferDestroy(std::move(owned));
}

void Widget::clear() {
    while (!m_children.empty()) remove(*m_children.back());
}

void Widget::removeFromParent() {
    if (!m_parent) throw std::logic_error("Widget::removeFromParent: element has no parent");
    m_parent->remove(*this);
}

std::size_t Widget::indexOf(const Widget& child) const {
    for (std::size_t i = 0; i < m_children.size(); ++i)
        if (m_children[i].get() == &child) return i;
    return static_cast<std::size_t>(-1);
}

void Widget::setDocument(Document* doc) {
    if (m_document == doc) return;
    Document* old = m_document;
    if (old) {
        old->forgetWidget(*this); // focus, hover, capture
        onDetach(*old);
    }
    m_document = doc;
    // Layout state belongs to the old document's engine, which may be a different kind.
    m_layoutData.reset();
    m_layoutDirty = true;
    if (doc && !m_styleSheets.empty()) doc->registerSheetOwner(*this);
    for (auto& c : m_children) c->setDocument(doc);
    if (doc) onAttach(*doc);
}

// ---- Query -----------------------------------------------------------------------------------

Widget* Widget::find(std::string_view name) { return find(name, std::string_view{}); }

Widget* Widget::find(std::string_view name, std::string_view type) {
    Widget* found = nullptr;
    findIf([&](Widget& e) {
        if (!name.empty() && e.m_name != name) return false;
        if (!type.empty() && e.typeName() != type) return false;
        found = &e;
        return true;
    });
    return found;
}

std::vector<Widget*> Widget::query(std::string_view selector) {
    std::vector<Selector> selectors;
    std::size_t s = 0;
    while (s <= selector.size()) {
        std::size_t comma = selector.find(',', s);
        if (comma == std::string_view::npos) comma = selector.size();
        Selector sel;
        if (Selector::parse(selector.substr(s, comma - s), sel)) selectors.push_back(std::move(sel));
        else return {};
        s = comma + 1;
    }
    std::vector<Widget*> out;
    forEach([&](Widget& e) {
        for (const Selector& sel : selectors)
            if (sel.matches(e)) {
                out.push_back(&e);
                break;
            }
    });
    return out;
}

Widget* Widget::queryFirst(std::string_view selector) {
    auto all = query(selector);
    return all.empty() ? nullptr : all.front();
}

bool Widget::setAttribute(std::string_view name, std::string_view value, std::string* error) {
    return WidgetRegistry::global().setAttribute(*this, name, value, error);
}

// ---- Identity and classes --------------------------------------------------------------------

Widget& Widget::setName(std::string name) {
    if (m_name != name) {
        m_name = std::move(name);
        markStyleDirtySubtree(); // #name selectors, also in descendant selectors
    }
    return *this;
}

bool Widget::hasClass(std::string_view cls) const {
    return std::find(m_classes.begin(), m_classes.end(), cls) != m_classes.end();
}

Widget& Widget::addClass(std::string_view cls) {
    if (!cls.empty() && !hasClass(cls)) {
        m_classes.emplace_back(cls);
        markStyleDirtySubtree();
    }
    return *this;
}

Widget& Widget::removeClass(std::string_view cls) {
    const auto it = std::find(m_classes.begin(), m_classes.end(), cls);
    if (it != m_classes.end()) {
        m_classes.erase(it);
        markStyleDirtySubtree();
    }
    return *this;
}

Widget& Widget::toggleClass(std::string_view cls, bool on) { return on ? addClass(cls) : removeClass(cls); }

// ---- State -----------------------------------------------------------------------------------

void Widget::setPseudoState(PseudoState s, bool on) {
    const PseudoState next = on ? (m_pseudo | s) : (m_pseudo & ~s);
    if (next != m_pseudo) {
        m_pseudo = next;
        markStyleDirtySubtree();
    }
}

Widget& Widget::setEnabled(bool enabled) {
    setPseudoState(PseudoState::Disabled, !enabled);
    if (!enabled && m_document) m_document->forgetWidget(*this, /*keepHover=*/true);
    return *this;
}

bool Widget::enabledInHierarchy() const noexcept {
    for (const Widget* e = this; e; e = e->m_parent)
        if (!e->enabled()) return false;
    return true;
}

// ---- Events and focus ------------------------------------------------------------------------

CallbackId Widget::on(EventType type, std::function<void(Event&)> fn, Phase phase) {
    const CallbackId id = m_nextCallbackId++;
    m_callbacks.push_back({id, type, phase == Phase::Capture ? Phase::Capture : Phase::Bubble, std::move(fn)});
    return id;
}

void Widget::off(CallbackId id) {
    std::erase_if(m_callbacks, [id](const Callback& c) { return c.id == id; });
}

void Widget::sendEvent(Event& e) {
    if (m_document) m_document->dispatch(*this, e);
}

Widget& Widget::setFocusable(bool focusable) {
    m_focusable = focusable;
    if (!focusable) blur();
    return *this;
}

bool Widget::focus() { return m_document && m_document->setFocus(this); }

void Widget::blur() {
    if (focused() && m_document) m_document->setFocus(nullptr);
}

// ---- Style and layout ------------------------------------------------------------------------

Style& Widget::style() {
    markStyleDirty();
    return m_inlineStyle;
}

Rect Widget::contentRect() const {
    const ComputedStyle& s = m_computed;
    const float parentW = m_parent ? m_parent->m_layout.width() : m_layout.width();
    auto edge = [&](const Length& l) {
        const float v = l.resolve(parentW);
        return v == v ? v : 0.0f; // NaN → 0
    };
    const float l = edge(s.paddingLeft) + s.borderLeftWidth;
    const float t = edge(s.paddingTop) + s.borderTopWidth;
    const float r = edge(s.paddingRight) + s.borderRightWidth;
    const float b = edge(s.paddingBottom) + s.borderBottomWidth;
    return {{l, t}, {std::max(l, m_layout.width() - r), std::max(t, m_layout.height() - b)}};
}

Vec2 Widget::measureContent(float, MeasureMode, float, MeasureMode) { return {}; }

// Invariant for both flags: a flagged element's ancestors are flagged too (passes clear them
// top-down), so the upward walk can stop at the first ancestor that is already flagged.
void Widget::markLayoutDirty() {
    markRepaint();
    m_layoutDirty = true;
    if (m_layoutData) m_layoutData->invalidate();
    for (Widget* e = m_parent; e && !e->m_layoutDirty; e = e->m_parent) {
        e->m_layoutDirty = true;
        if (e->m_layoutData) e->m_layoutData->invalidate();
    }
}

void Widget::markStyleDirty() {
    m_styleDirty = true;
    markChildStyleDirty();
}

void Widget::markStyleDirtySubtree() {
    m_styleSubtreeDirty = true;
    markStyleDirty();
}

bool Widget::setStyleProperty(std::string_view name, std::string_view value, std::string* error) {
    Style next = m_inlineStyle;
    if (!knit::retained::setStyleProperty(next, name, value, error)) return false;
    style() = next;
    return true;
}

Widget& Widget::addStyleSheet(std::shared_ptr<StyleSheet> sheet) {
    if (!sheet) return *this;
    for (const SheetRef& r : m_styleSheets)
        if (r.sheet == sheet) return *this;
    m_styleSheets.push_back({sheet, sheet->version()});
    if (m_document) m_document->registerSheetOwner(*this);
    markStyleDirtySubtree();
    return *this;
}

void Widget::removeStyleSheet(const StyleSheet& sheet) {
    const auto it = std::find_if(m_styleSheets.begin(), m_styleSheets.end(), [&](const SheetRef& r) { return r.sheet.get() == &sheet; });
    if (it == m_styleSheets.end()) return;
    m_styleSheets.erase(it);
    markStyleDirtySubtree();
}

std::vector<std::shared_ptr<StyleSheet>> Widget::styleSheets() const {
    std::vector<std::shared_ptr<StyleSheet>> out;
    for (const SheetRef& r : m_styleSheets) out.push_back(r.sheet);
    return out;
}

void Widget::markChildStyleDirty() {
    m_childStyleDirty = true;
    for (Widget* e = m_parent; e && !e->m_childStyleDirty; e = e->m_parent) e->m_childStyleDirty = true;
}

void Widget::markRepaint() {
    m_paintDirty = true;
    if (m_document) m_document->m_needsRepaint = true;
}

void Widget::setChildrenOffset(Vec2 offset) {
    if (offset == m_childrenOffset) return;
    m_childrenOffset = offset;
    if (m_document) {
        m_document->m_globalRectsDirty = true; // no relayout: only positions below move
        m_document->m_needsRepaint = true;
    }
}

// ---- Data binding ------------------------------------------------------------------------------

bool Widget::bind(PropertyBase& property) {
    if (!canBind(property)) return false;
    unbind();
    m_binding = std::make_unique<BindingState>();
    m_binding->signal = property.signal();
    m_binding->subscription = property.subscribe([self = handle()] {
        Widget* w = self.get();
        if (!w || !w->m_binding || w->m_binding->writing) return;
        if (PropertyBase* p = w->m_binding->property()) w->showBoundValue(*p);
    });
    showBoundValue(property);
    return true;
}

void Widget::unbind() { m_binding.reset(); }

bool Widget::bound() const noexcept { return m_binding && m_binding->property() != nullptr; }

Widget& Widget::setBindPath(std::string path) {
    m_bindPath = std::move(path);
    return *this;
}

std::vector<std::string> Widget::bindTree(const Model& model) {
    std::vector<std::string> problems;
    forEach([&](Widget& w) {
        if (w.m_bindPath.empty()) return;
        PropertyBase* p = model.find(w.m_bindPath);
        if (!p) problems.push_back("no property '" + w.m_bindPath + "' for " + std::string(w.typeName()) +
                                   (w.m_name.empty() ? std::string() : " #" + w.m_name));
        else if (!w.bind(*p))
            problems.push_back(std::string(w.typeName()) + " can't bind to '" + w.m_bindPath + "'");
    });
    return problems;
}

void Widget::writeBound(const std::function<void(PropertyBase&)>& write) {
    if (!m_binding) return;
    PropertyBase* p = m_binding->property();
    if (!p) return;
    // The property may notify other widgets bound to it; this one already shows the value.
    BindingState* state = m_binding.get();
    state->writing = true;
    write(*p);
    if (m_binding.get() == state) state->writing = false; // the write may have rebound us
}

} // namespace knit::retained
