// Input and events: hit-testing, hover/active state, pointer capture, focus and dispatch.

#include <algorithm>

#include "knit/retained/Document.hpp"
#include "knit/retained/StyleSheet.hpp"

namespace knit::retained {

namespace {

bool isAncestorOrSelf(const Widget* ancestor, const Widget* e) {
    for (; e; e = e->parent())
        if (e == ancestor) return true;
    return false;
}

/// Displayed and visible here and in every ancestor (can be seen, so can take input/focus).
bool shown(const Widget& e) {
    for (const Widget* a = &e; a; a = a->parent()) {
        const ComputedStyle& s = a->computedStyle();
        if (s.display == Display::None || s.visibility == Visibility::Hidden) return false;
    }
    return true;
}

Widget* pickIn(Widget& e, Vec2 p) {
    const ComputedStyle& s = e.computedStyle();
    if (s.display == Display::None || s.visibility == Visibility::Hidden) return nullptr;
    const bool inside = e.globalRect().contains(p);
    if (s.overflow == Overflow::Hidden && !inside) return nullptr; // clipped children can't be hit
    for (std::size_t i = e.childCount(); i-- > 0;) // later children are drawn on top
        if (Widget* hit = pickIn(e.child(i), p)) return hit;
    return inside && s.pointerEvents == PointerEvents::Auto && e.hitTest(p) ? &e : nullptr;
}

} // namespace

Vec2 PointerEvent::localPosition(const Widget& e) const { return position - e.globalRect().min; }

// ---- Dispatch ------------------------------------------------------------------------------------

void Document::dispatch(Widget& target, Event& e) {
    if (target.m_document != this || !target.enabledInHierarchy()) return;
    ++m_dispatchDepth;
    e.target = &target;

    // Handles: a callback may remove elements on the path.
    std::vector<WidgetHandle> path;
    for (Widget* a = &target; a; a = a->m_parent) path.push_back(a->handle());

    auto live = [this](const WidgetHandle& h) -> Widget* {
        Widget* el = h.get();
        return el && el->m_document == this ? el : nullptr;
    };
    // Runs the callbacks of one element for a phase. Copies them first: a callback may
    // register or remove callbacks.
    auto run = [&](Widget& el, Phase phase, bool trickle, bool bubble) {
        e.currentTarget = &el;
        e.phase = phase;
        std::vector<std::function<void(Event&)>> fns;
        for (const Widget::Callback& c : el.m_callbacks)
            if (c.type == e.type && ((trickle && c.phase == Phase::Capture) || (bubble && c.phase == Phase::Bubble)))
                fns.push_back(c.fn);
        for (auto& fn : fns) {
            fn(e);
            if (e.propagationStopped && phase != Phase::Target) break;
        }
    };

    // Capture: root → parent of the target.
    for (std::size_t i = path.size(); i-- > 1 && !e.propagationStopped;)
        if (Widget* el = live(path[i])) run(*el, Phase::Capture, true, false);

    // At the target: trickle callbacks, bubble callbacks, then the default action.
    if (!e.propagationStopped)
        if (Widget* el = live(path[0])) {
            run(*el, Phase::Target, true, false);
            run(*el, Phase::Target, false, true);
            if (!e.defaultPrevented && live(path[0])) el->defaultAction(e);
        }

    // Bubble: parent → root, callbacks then default action at each element.
    if (e.bubbles)
        for (std::size_t i = 1; i < path.size() && !e.propagationStopped; ++i)
            if (Widget* el = live(path[i])) {
                run(*el, Phase::Bubble, false, true);
                if (!e.defaultPrevented && live(path[i])) el->defaultAction(e);
            }

    e.currentTarget = nullptr;
    if (--m_dispatchDepth == 0) flushDestroyed();
}

void Document::deferDestroy(std::unique_ptr<Widget> e) { m_destroyLater.push_back(std::move(e)); }

void Document::flushDestroyed() {
    // Destroying may run destructors that remove more elements: loop until empty.
    while (!m_destroyLater.empty()) {
        auto batch = std::move(m_destroyLater);
        m_destroyLater.clear();
        batch.clear();
    }
}

void Document::forgetWidget(Widget& e, bool keepHover) {
    if (m_focus.get() == &e) {
        e.setPseudoState(PseudoState::Focus, false);
        m_focus = {};
    }
    if (m_capture.get() == &e) m_capture = {};
    if (m_pressed.get() == &e) m_pressed = {};
    if (!keepHover) {
        std::erase_if(m_hoverChain, [&](const WidgetHandle& h) { return h.get() == &e; });
        std::erase_if(m_activeChain, [&](const WidgetHandle& h) { return h.get() == &e; });
        e.setPseudoState(PseudoState::Hover | PseudoState::Active, false);
    } else {
        e.setPseudoState(PseudoState::Active, false);
    }
}

// ---- Picking, hover, capture ---------------------------------------------------------------------

Widget* Document::pick(Vec2 position) { return pickIn(m_root, position); }

Widget* Document::hoveredWidget() const noexcept {
    for (auto it = m_hoverChain.rbegin(); it != m_hoverChain.rend(); ++it)
        if (Widget* e = it->get(); e && e->m_document == this) return e;
    return nullptr;
}

void Document::capturePointer(Widget& e) {
    if (e.m_document == this) m_capture = e.handle();
}

void Document::updateHover(Vec2 position) {
    std::vector<Widget*> next; // root → deepest
    for (Widget* e = pick(position); e; e = e->m_parent) next.push_back(e);
    std::reverse(next.begin(), next.end());

    std::vector<Widget*> prev;
    for (const WidgetHandle& h : m_hoverChain)
        if (Widget* e = h.get(); e && e->m_document == this) prev.push_back(e);

    std::size_t common = 0;
    while (common < prev.size() && common < next.size() && prev[common] == next[common]) ++common;

    // Leave deepest first, then enter outermost first.
    std::vector<WidgetHandle> leaving, entering;
    for (std::size_t i = prev.size(); i-- > common;) leaving.push_back(prev[i]->handle());
    for (std::size_t i = common; i < next.size(); ++i) entering.push_back(next[i]->handle());
    m_hoverChain.clear();
    for (Widget* e : next) m_hoverChain.push_back(e->handle());

    for (const WidgetHandle& h : leaving)
        if (Widget* e = h.get()) {
            e->setPseudoState(PseudoState::Hover, false);
            PointerLeaveEvent ev;
            ev.position = position;
            ev.modifiers = m_modifiers;
            dispatch(*e, ev);
        }
    for (const WidgetHandle& h : entering)
        if (Widget* e = h.get()) {
            e->setPseudoState(PseudoState::Hover, true);
            PointerEnterEvent ev;
            ev.position = position;
            ev.modifiers = m_modifiers;
            dispatch(*e, ev);
        }
}

// ---- Input -----------------------------------------------------------------------------------------

void Document::processInput(const Input& input) {
    m_modifiers = input.mods;
    const bool outside = input.mousePos.x < -1e8f || input.mousePos.y < -1e8f;
    const Vec2 pos = outside ? input.mousePos : input.mousePos / m_scale;

    // Hover is computed even when the pointer didn't move: the tree under it may have changed.
    updateHover(pos);
    if (!m_pointerKnown || pos != m_pointer) {
        m_pointer = pos;
        m_pointerKnown = true;
        if (Widget* target = m_capture.get() ? m_capture.get() : hoveredWidget()) {
            PointerMoveEvent ev;
            ev.position = pos;
            ev.modifiers = m_modifiers;
            dispatch(*target, ev);
        }
    }

    for (const MouseButtonEvent& b : input.mouseEvents) pointerButton(b);

    if (input.wheel != Vec2{})
        if (Widget* target = m_capture.get() ? m_capture.get() : hoveredWidget()) {
            WheelEvent ev;
            ev.position = m_pointer;
            ev.delta = input.wheel;
            dispatch(*target, ev);
        }

    for (const knit::KeyEvent& k : input.keys) {
        Widget* target = m_focus.get() ? m_focus.get() : &m_root;
        KeyDownEvent ev;
        ev.key = k.key;
        ev.repeat = k.repeat;
        ev.modifiers = m_modifiers;
        dispatch(*target, ev);
        if (!ev.defaultPrevented && k.key == Key::Tab) focusNext(m_modifiers.shift);
    }

    if (!input.text.empty())
        if (Widget* target = m_focus.get()) {
            TextInputEvent ev;
            ev.text = input.text;
            dispatch(*target, ev);
        }

    bool anyDown = false;
    for (bool d : input.mouseDown) anyDown = anyDown || d;
    if (!anyDown) m_capture = {};
    flushDestroyed();
}

void Document::pointerButton(const MouseButtonEvent& b) {
    Widget* target = m_capture.get() ? m_capture.get() : hoveredWidget();
    if (b.down) {
        if (!target) return;
        if (b.button == MouseButton::Left) {
            m_pressed = target->handle();
            for (const WidgetHandle& h : m_activeChain)
                if (Widget* e = h.get()) e->setPseudoState(PseudoState::Active, false);
            m_activeChain.clear();
            for (Widget* e = target; e; e = e->m_parent) {
                if (!e->enabledInHierarchy()) continue;
                e->setPseudoState(PseudoState::Active, true);
                m_activeChain.push_back(e->handle());
            }
        }
        const WidgetHandle targetHandle = target->handle();
        PointerDownEvent ev;
        ev.position = m_pointer;
        ev.button = b.button;
        ev.clickCount = b.clicks;
        ev.modifiers = m_modifiers;
        dispatch(*target, ev);
        // Focus follows the press: the nearest focusable ancestor, or nothing.
        if (!ev.defaultPrevented && b.button == MouseButton::Left)
            if (Widget* t = targetHandle.get()) {
                Widget* f = t;
                while (f && !(f->focusable() && f->enabledInHierarchy())) f = f->m_parent;
                setFocus(f);
            }
        return;
    }

    if (target) {
        PointerUpEvent ev;
        ev.position = m_pointer;
        ev.button = b.button;
        ev.clickCount = b.clicks;
        ev.modifiers = m_modifiers;
        dispatch(*target, ev);
    }
    if (b.button == MouseButton::Left) {
        Widget* pressed = m_pressed.get();
        Widget* over = hoveredWidget();
        if (pressed && pressed->m_document == this && isAncestorOrSelf(pressed, over)) {
            ClickEvent ev;
            ev.position = m_pointer;
            ev.clickCount = b.clicks;
            ev.modifiers = m_modifiers;
            dispatch(*pressed, ev);
        }
        m_pressed = {};
        for (const WidgetHandle& h : m_activeChain)
            if (Widget* e = h.get()) e->setPseudoState(PseudoState::Active, false);
        m_activeChain.clear();
    }
}

// ---- Focus ---------------------------------------------------------------------------------------

bool Document::setFocus(Widget* e) {
    if (e && (e->m_document != this || !e->focusable() || !e->enabledInHierarchy() || !shown(*e))) return false;
    Widget* old = m_focus.get();
    if (old == e) return true;
    m_focus = e ? e->handle() : WidgetHandle{};
    const WidgetHandle oldHandle = old ? old->handle() : WidgetHandle{};
    const WidgetHandle newHandle = m_focus;
    if (old) {
        old->setPseudoState(PseudoState::Focus, false);
        FocusOutEvent ev;
        ev.relatedTarget = e;
        dispatch(*old, ev);
    }
    if (Widget* n = newHandle.get(); n && m_focus.get() == n) {
        n->setPseudoState(PseudoState::Focus, true);
        FocusInEvent ev;
        ev.relatedTarget = oldHandle.get();
        dispatch(*n, ev);
    }
    return true;
}

void Document::focusNext(bool backward) {
    std::vector<Widget*> order;
    m_root.forEach([&](Widget& e) {
        if (e.focusable() && e.enabledInHierarchy() && shown(e)) order.push_back(&e);
    });
    if (order.empty()) return;
    const auto it = std::find(order.begin(), order.end(), m_focus.get());
    std::size_t i = 0;
    if (it == order.end()) {
        i = backward ? order.size() - 1 : 0;
    } else {
        const std::size_t cur = static_cast<std::size_t>(it - order.begin());
        i = backward ? (cur + order.size() - 1) % order.size() : (cur + 1) % order.size();
    }
    setFocus(order[i]);
}

// ---- Output and clipboard --------------------------------------------------------------------------

FrameOutput Document::output() const {
    FrameOutput out;
    Widget* over = m_capture.get() ? m_capture.get() : hoveredWidget();
    for (Widget* e = over; e; e = e->m_parent)
        if (e->m_hasCursor) {
            out.cursor = e->m_cursor;
            break;
        }
    out.wantMouse = m_capture.get() != nullptr || (over && over != &m_root);
    if (Widget* f = m_focus.get()) {
        out.wantKeyboard = true;
        Rect caret;
        if (f->textInputCaret(caret)) {
            out.wantTextInput = true;
            out.textInputRect = {caret.min * m_scale, caret.max * m_scale};
        }
    }
    return out;
}

void Document::setClipboardHandlers(std::function<std::string()> get, std::function<void(std::string_view)> set) {
    m_clipboardGet = std::move(get);
    m_clipboardSet = std::move(set);
}

std::string Document::clipboardText() const { return m_clipboardGet ? m_clipboardGet() : m_clipboard; }

void Document::setClipboardText(std::string_view text) {
    if (m_clipboardSet) m_clipboardSet(text);
    else m_clipboard = text;
}

} // namespace knit::retained
