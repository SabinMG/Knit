#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "knit/Input.hpp"
#include "knit/Math.hpp"
#include "knit/retained/Events.hpp"
#include "knit/retained/Style.hpp"

namespace knit::retained {

class Document;
class Model;
class PropertyBase;
struct BindingState;
struct PaintCache;
class Widget;
class LayoutEngine;
struct LayoutData;
struct PaintContext;
class StyleSheet;

/// Interactive states that style-sheet selectors match (`Button:hover`). Bit flags.
enum class PseudoState : std::uint8_t {
    None = 0,
    Hover = 1 << 0,
    Active = 1 << 1,
    Focus = 1 << 2,
    Disabled = 1 << 3,
    Checked = 1 << 4,
};
[[nodiscard]] constexpr PseudoState operator|(PseudoState a, PseudoState b) noexcept {
    return static_cast<PseudoState>(static_cast<std::uint8_t>(a) | static_cast<std::uint8_t>(b));
}
[[nodiscard]] constexpr PseudoState operator&(PseudoState a, PseudoState b) noexcept {
    return static_cast<PseudoState>(static_cast<std::uint8_t>(a) & static_cast<std::uint8_t>(b));
}
[[nodiscard]] constexpr PseudoState operator~(PseudoState a) noexcept {
    return static_cast<PseudoState>(~static_cast<std::uint8_t>(a));
}

/// How a size constraint passed to Widget::measureContent is meant (as in Yoga / Android).
enum class MeasureMode : std::uint8_t {
    Undefined, ///< no constraint: report the natural size
    Exactly,   ///< the size will be exactly this
    AtMost,    ///< at most this (e.g. wrap text to fit)
};

/// A non-owning reference to an element that knows when the element is gone.
/// Elements are owned by their parent; keep a handle (not a raw pointer) wherever the element
/// may be removed while you still hold it: callbacks stored elsewhere, scripts, bindings.
class WidgetHandle {
public:
    WidgetHandle() = default;
    /// The element, or nullptr once it has been destroyed.
    [[nodiscard]] Widget* get() const noexcept { return m_slot ? *m_slot : nullptr; }
    template <class T>
    [[nodiscard]] T* as() const noexcept { return dynamic_cast<T*>(get()); }
    [[nodiscard]] bool alive() const noexcept { return get() != nullptr; }
    explicit operator bool() const noexcept { return alive(); }
    Widget* operator->() const noexcept { return get(); }

private:
    friend class Widget;
    explicit WidgetHandle(std::shared_ptr<Widget*> slot) : m_slot(std::move(slot)) {}
    std::shared_ptr<Widget*> m_slot;
};

/// The base class of everything in the UI tree, and itself the plain container (panels, rows,
/// columns, spacers: `<Widget class="row">` in markup). Owns its children, holds its inline
/// style, classes and pseudo-state, and gets a layout rectangle from Document::update().
///
/// Controls derive from it: Widget → TextWidget → Label, Button; Widget → Toggle, Slider,
/// TextField. Behaviour comes from the subclass; the look of a control's parts comes from
/// child widgets styled by CSS (e.g. `.knit-slider__dragger`). Subclasses override typeName()
/// so CSS type selectors (`Button`) and markup tags can name them.
///
/// Build trees in code with add<T>(), from markup (.kui files), or (later) from Python; all three use
/// this same API.
///     auto& row = root.add<Widget>().addClass("row");
///     row.add<Label>("Name");
class Widget {
public:
    Widget();
    virtual ~Widget();
    Widget(const Widget&) = delete;
    Widget& operator=(const Widget&) = delete;

    /// The type name selectors and markup use ("Widget", "Label", ...).
    [[nodiscard]] virtual std::string_view typeName() const { return "Widget"; }

    // ---- Tree -------------------------------------------------------------------------------
    /// Creates a child of type T at the end and returns it.
    template <class T, class... Args>
    T& add(Args&&... args) {
        static_assert(std::is_base_of_v<Widget, T>, "add<T>: T must derive from Widget");
        auto child = std::make_unique<T>(std::forward<Args>(args)...);
        T& ref = *child;
        insert(childCount(), std::move(child));
        return ref;
    }
    /// Adds an existing element (taking ownership) at `index` (clamped to [0, childCount()]).
    Widget& insert(std::size_t index, std::unique_ptr<Widget> child);
    Widget& append(std::unique_ptr<Widget> child) { return insert(childCount(), std::move(child)); }
    /// Removes `child` from this element and returns it (still alive, now unparented).
    std::unique_ptr<Widget> detach(Widget& child);
    /// Removes and destroys `child`.
    void remove(Widget& child);
    /// Removes and destroys every child.
    void clear();
    /// Removes and destroys this element. Must have a parent.
    void removeFromParent();

    /// Where markup puts this widget's children: itself, or an inner widget for composites
    /// (a ScrollView's content). Code adds to it directly: `scroll.contentContainer().add<...>()`.
    [[nodiscard]] virtual Widget& contentContainer() { return *this; }

    [[nodiscard]] Widget* parent() const noexcept { return m_parent; }
    [[nodiscard]] std::size_t childCount() const noexcept { return m_children.size(); }
    [[nodiscard]] Widget& child(std::size_t i) const { return *m_children.at(i); }
    [[nodiscard]] std::size_t indexOf(const Widget& child) const;
    /// The Document this element is attached to, or nullptr.
    [[nodiscard]] Document* document() const noexcept { return m_document; }
    [[nodiscard]] WidgetHandle handle();

    /// Visits this element and every descendant, depth-first, parents before children.
    template <class F>
    void forEach(F&& f) {
        f(*this);
        for (auto& c : m_children) c->forEach(f);
    }

    // ---- Query ------------------------------------------------------------------------------
    /// First element named `name` in this subtree (this one included), or nullptr.
    [[nodiscard]] Widget* find(std::string_view name);
    /// First element named `name` whose typeName() is `typeName` (empty: any type).
    [[nodiscard]] Widget* find(std::string_view name, std::string_view typeName);
    /// First element named `name` (empty: any name) of C++ type T: `root.find<Slider>("scale")`.
    template <class T = Widget>
    [[nodiscard]] T* find(std::string_view name = {}) {
        T* found = nullptr;
        findIf([&](Widget& e) {
            if (!name.empty() && e.name() != name) return false;
            found = dynamic_cast<T*>(&e);
            return found != nullptr;
        });
        return found;
    }

    /// Every element in this subtree (this one included) matching a CSS selector (comma lists
    /// allowed), in tree order: `panel.query(".item")`, `root.query("Button.primary, #save")`.
    /// An invalid selector matches nothing.
    [[nodiscard]] std::vector<Widget*> query(std::string_view selector);
    /// The first match of query(), or nullptr.
    [[nodiscard]] Widget* queryFirst(std::string_view selector);
    template <class T>
    [[nodiscard]] T* queryFirst(std::string_view selector) {
        for (Widget* e : query(selector))
            if (auto* t = dynamic_cast<T*>(e)) return t;
        return nullptr;
    }

    /// Sets an attribute by name, as markup does: ("text", "Save"), ("class", "a b"),
    /// ("style", "width: 10px"), ("value", "0.5"). Uses WidgetRegistry::global().
    bool setAttribute(std::string_view name, std::string_view value, std::string* error = nullptr);

    // ---- Identity and classes -----------------------------------------------------------------
    [[nodiscard]] const std::string& name() const noexcept { return m_name; }
    Widget& setName(std::string name);
    [[nodiscard]] const std::vector<std::string>& classes() const noexcept { return m_classes; }
    [[nodiscard]] bool hasClass(std::string_view cls) const;
    Widget& addClass(std::string_view cls);
    Widget& removeClass(std::string_view cls);
    Widget& toggleClass(std::string_view cls, bool on);

    // ---- State ------------------------------------------------------------------------------
    [[nodiscard]] PseudoState pseudoState() const noexcept { return m_pseudo; }
    [[nodiscard]] bool hasPseudoState(PseudoState s) const noexcept { return (m_pseudo & s) != PseudoState::None; }
    void setPseudoState(PseudoState s, bool on);
    /// Disabled elements get no input and match `:disabled`.
    Widget& setEnabled(bool enabled);
    [[nodiscard]] bool enabled() const noexcept { return !hasPseudoState(PseudoState::Disabled); }
    /// Enabled, and every ancestor too. Disabled elements and their subtrees get no events.
    [[nodiscard]] bool enabledInHierarchy() const noexcept;

    // ---- Events and focus -------------------------------------------------------------------
    /// Registers a callback for event type E:
    ///     button.on<ClickEvent>([](ClickEvent& e) { ... });
    ///     slider.on<ValueChangeEvent<float>>([](auto& e) { use(e.value); });
    /// Bubble callbacks run at the target and on the way up; Capture ones on the way
    /// down (and at the target), before any Bubble callback.
    template <class E>
    CallbackId on(std::function<void(E&)> fn, Phase phase = Phase::Bubble) {
        return on(E::kType, [fn = std::move(fn)](Event& e) {
            if (auto* typed = dynamic_cast<E*>(&e)) fn(*typed);
        }, phase);
    }
    /// The untyped form (used by bindings): the callback gets the base Event.
    CallbackId on(EventType type, std::function<void(Event&)> fn, Phase phase = Phase::Bubble);
    /// Removes a callback registered with on().
    void off(CallbackId id);
    /// Sends an event through the tree with this element as the target (needs a Document).
    void sendEvent(Event& e);

    [[nodiscard]] bool focusable() const noexcept { return m_focusable; }
    Widget& setFocusable(bool focusable);
    /// Gives this element keyboard focus. Returns false when it can't take focus (not
    /// focusable, disabled, hidden, or not in a document).
    bool focus();
    /// Removes focus from this element (if it has it).
    void blur();
    [[nodiscard]] bool focused() const noexcept { return hasPseudoState(PseudoState::Focus); }

    /// Elements that take typed text (TextField) return their caret rectangle in document
    /// coordinates; the host then enables text input / IME there (Document::output()).
    [[nodiscard]] virtual bool textInputCaret(Rect& caret) const { (void)caret; return false; }

    /// Mouse cursor while the pointer is over this element (inherited from the nearest ancestor
    /// that sets one).
    Widget& setCursor(Cursor cursor) { m_cursor = cursor; m_hasCursor = true; return *this; }

    // ---- Data binding -------------------------------------------------------------------------
    /// Two-way binds this widget's value to a property: Label shows it as text; Toggle,
    /// Slider and TextField show it and write user edits back. Types convert through text when
    /// they differ (a Label shows a float, a Slider drives an int). Replaces an earlier binding.
    /// Returns false if this widget type has no bindable value.
    bool bind(PropertyBase& property);
    void unbind();
    [[nodiscard]] bool bound() const noexcept;
    /// Path of the property to bind to (`bind="transform.scale"` in markup), used by bindTree().
    [[nodiscard]] const std::string& bindPath() const noexcept { return m_bindPath; }
    Widget& setBindPath(std::string path);
    /// Binds every widget in this subtree that has a bind path to the property at that path in
    /// `model`. Returns one message per path that is missing or can't be bound.
    std::vector<std::string> bindTree(const Model& model);

    // ---- Style ------------------------------------------------------------------------------
    /// The inline style, for editing (marks the element for restyle and relayout).
    Style& style();
    [[nodiscard]] const Style& inlineStyle() const noexcept { return m_inlineStyle; }
    /// Sets one inline style property by its CSS name: ("width", "50%"), ("margin", "4px 8px").
    /// Used by markup and scripts. Returns false (with `error`) for unknown names or bad values.
    bool setStyleProperty(std::string_view name, std::string_view value, std::string* error = nullptr);
    /// Attaches a style sheet: its rules apply to this element and its descendants.
    Widget& addStyleSheet(std::shared_ptr<StyleSheet> sheet);
    void removeStyleSheet(const StyleSheet& sheet);
    [[nodiscard]] std::vector<std::shared_ptr<StyleSheet>> styleSheets() const;
    /// Final values after the cascade; valid after Document::update().
    [[nodiscard]] const ComputedStyle& computedStyle() const noexcept { return m_computed; }

    // ---- Layout -----------------------------------------------------------------------------
    /// Border box relative to the parent's border box (valid after Document::update()).
    [[nodiscard]] const Rect& layout() const noexcept { return m_layout; }
    /// Border box in document coordinates.
    [[nodiscard]] const Rect& globalRect() const noexcept { return m_worldBound; }
    /// Content box (inside padding and border) relative to this element's border box.
    [[nodiscard]] Rect contentRect() const;
    /// Shifts where children are placed without relayout (scrolling): their document
    /// rectangles are their layout rectangles plus this widget's position minus `offset`.
    void setChildrenOffset(Vec2 offset);
    [[nodiscard]] Vec2 childrenOffset() const noexcept { return m_childrenOffset; }

    /// Elements with intrinsic content (text, images) override these two: `measureContent`
    /// returns the content-box size for the given constraints (see MeasureMode).
    [[nodiscard]] virtual bool hasMeasure() const { return false; }
    [[nodiscard]] virtual Vec2 measureContent(float width, MeasureMode widthMode, float height, MeasureMode heightMode);

    /// Whether a point (document coordinates) inside the border box hits this widget, for
    /// shapes that aren't rectangles or parts that are only sometimes there. Default: yes.
    [[nodiscard]] virtual bool hitTest(Vec2 point) const { (void)point; return true; }

    /// Draws what is inside the element (text, images, custom shapes). Background and border
    /// are drawn before it from the computed style; children are drawn after it.
    virtual void paintContent(PaintContext&) {}

    [[nodiscard]] bool layoutDirty() const noexcept { return m_layoutDirty; }
    [[nodiscard]] bool styleDirty() const noexcept { return m_styleDirty; }
    /// Call when something that changes the measured size changes (e.g. a label's text).
    void markLayoutDirty();
    void markStyleDirty();
    /// Restyle this element and every descendant (selectors like `.a .b` depend on ancestors).
    void markStyleDirtySubtree();
    /// Call when only the look changes (colour, text with the same size...).
    void markRepaint();

protected:
    /// What the element itself does with an event (a button clicking, a field typing), after
    /// the callbacks at this element unless one called preventDefault(). Runs for the target and
    /// then each ancestor as the event bubbles, so a control also reacts to events on its parts.
    virtual void defaultAction(Event&) {}
    /// Called after this element (and its subtree) joins or leaves a Document.
    virtual void onAttach(Document&) {}
    virtual void onDetach(Document&) {}
    /// Called after each layout pass in which this widget was laid out, before children's
    /// document rectangles are computed (a ScrollView clamps its offset here).
    virtual void postLayout() {}

    /// Binding hooks for widgets with a value. canBind: whether `property` can be shown;
    /// showBoundValue: display it (without sending change events); called on bind and on
    /// every change of the property.
    [[nodiscard]] virtual bool canBind(const PropertyBase&) const { return false; }
    virtual void showBoundValue(const PropertyBase&) {}
    /// Writes a user edit to the bound property (no-op when unbound): `write` gets the
    /// property, e.g. `writeBound([&](PropertyBase& p) { writeProperty(p, m_value); })`.
    /// The widget isn't asked to show its own write again.
    void writeBound(const std::function<void(PropertyBase&)>& write);

private:
    friend class Document;
    friend class LayoutEngine;

    template <class F>
    bool findIf(F&& f) {
        if (f(*this)) return true;
        for (auto& c : m_children)
            if (c->findIf(f)) return true;
        return false;
    }
    void setDocument(Document* doc);
    void markChildStyleDirty();

    Widget* m_parent = nullptr;
    Document* m_document = nullptr;
    std::vector<std::unique_ptr<Widget>> m_children;
    std::shared_ptr<Widget*> m_handleSlot;

    std::string m_name;
    std::vector<std::string> m_classes;
    PseudoState m_pseudo = PseudoState::None;

    Style m_inlineStyle;
    ComputedStyle m_computed;
    struct SheetRef {
        std::shared_ptr<StyleSheet> sheet;
        std::uint64_t seenVersion = 0;
    };
    std::vector<SheetRef> m_styleSheets;
    /// Custom properties (`--x`) visible here; shared with the parent when unchanged.
    std::shared_ptr<const std::map<std::string, std::string, std::less<>>> m_customProperties;

    Rect m_layout;
    Rect m_worldBound;
    Vec2 m_childrenOffset;

    bool m_styleDirty = true;
    bool m_childStyleDirty = true;
    bool m_styleSubtreeDirty = true;
    bool m_layoutDirty = true;
    bool m_paintDirty = true;

    /// State owned by the document's layout engine (see LayoutEngine::data).
    std::unique_ptr<LayoutData> m_layoutData;

    struct Callback {
        CallbackId id;
        EventType type;
        Phase phase;
        std::function<void(Event&)> fn;
    };
    std::vector<Callback> m_callbacks;
    CallbackId m_nextCallbackId = 1;
    bool m_focusable = false;
    bool m_hasCursor = false;
    Cursor m_cursor = Cursor::Arrow;

    std::string m_bindPath;
    std::unique_ptr<BindingState> m_binding;
    /// This widget's own recorded geometry (Document::paint), reused while it is unchanged.
    std::unique_ptr<PaintCache> m_paintCache;
};

/// Derive a control from `Base` (Widget or a subclass of it) through this helper:
///     class Toggle : public WidgetT<Toggle, Widget> { ... };      // Toggle is a Widget
///     class Button : public WidgetT<Button, TextWidget> { ... };  // Button is a TextWidget
/// It inherits Base and adds nothing but the fluent setters again, returning Self& instead of
/// Widget&, so chains keep their type:
///     panel.add<Toggle>("Visible").addClass("big").setValue(true);  // setValue is Toggle's
template <class Self, class Base>
class WidgetT : public Base {
public:
    using Base::Base;

    Self& setName(std::string name) { Base::setName(std::move(name)); return self(); }
    Self& addClass(std::string_view cls) { Base::addClass(cls); return self(); }
    Self& removeClass(std::string_view cls) { Base::removeClass(cls); return self(); }
    Self& toggleClass(std::string_view cls, bool on) { Base::toggleClass(cls, on); return self(); }
    Self& setEnabled(bool enabled) { Base::setEnabled(enabled); return self(); }
    Self& setFocusable(bool focusable) { Base::setFocusable(focusable); return self(); }
    Self& setCursor(Cursor cursor) { Base::setCursor(cursor); return self(); }
    /// Edits the inline style in place: `.withStyle([](Style& s) { s.flexGrow = 1; })`
    template <class F>
    Self& withStyle(F&& edit) { edit(this->style()); return self(); }

protected:
    Self& self() { return static_cast<Self&>(*this); }
};

} // namespace knit::retained
