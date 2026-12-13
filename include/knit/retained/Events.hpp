#pragma once

#include <cstdint>
#include <string>

#include "knit/Input.hpp"
#include "knit/Math.hpp"

namespace knit::retained {

class Widget;

enum class EventType : std::uint8_t {
    PointerDown, PointerUp, PointerMove,
    PointerEnter, PointerLeave, ///< sent to each element the pointer enters/leaves; no bubbling
    Click, Wheel,
    KeyDown, TextInput,
    FocusIn, FocusOut,          ///< no bubbling
    Change,                     ///< a control's value changed (ValueChangeEvent<T>)
};

/// Where an event is on its way: down from the root (Capture), at the target, or back up
/// (Bubble), as in the DOM.
enum class Phase : std::uint8_t { Capture, Target, Bubble };

/// Base of every event. Dispatch: Capture handlers root → parent of target, then the
/// target's handlers, then Bubble handlers and default actions target → root.
struct Event {
    explicit Event(EventType t) : type(t) {}
    virtual ~Event() = default;

    EventType type;
    Widget* target = nullptr;        ///< the element the event is for
    Widget* currentTarget = nullptr; ///< the element whose handler is running
    Phase phase = Phase::Target;
    bool bubbles = true;

    /// No element after the current one sees the event (handlers or default actions).
    void stopPropagation() noexcept { propagationStopped = true; }
    /// Skips the default actions (what the controls do: a button clicking, a field typing).
    void preventDefault() noexcept { defaultPrevented = true; }
    bool propagationStopped = false;
    bool defaultPrevented = false;
};

struct PointerEvent : Event {
    using Event::Event;
    Vec2 position;      ///< document coordinates (logical pixels)
    MouseButton button = MouseButton::Left;
    int clickCount = 1; ///< 2 for a double click
    Modifiers modifiers;
    /// `position` relative to `e`'s border box.
    [[nodiscard]] Vec2 localPosition(const Widget& e) const;
};
struct PointerDownEvent final : PointerEvent { static constexpr EventType kType = EventType::PointerDown; PointerDownEvent() : PointerEvent(kType) {} };
struct PointerUpEvent final : PointerEvent { static constexpr EventType kType = EventType::PointerUp; PointerUpEvent() : PointerEvent(kType) {} };
struct PointerMoveEvent final : PointerEvent { static constexpr EventType kType = EventType::PointerMove; PointerMoveEvent() : PointerEvent(kType) {} };
struct PointerEnterEvent final : PointerEvent {
    static constexpr EventType kType = EventType::PointerEnter;
    PointerEnterEvent() : PointerEvent(kType) { bubbles = false; }
};
struct PointerLeaveEvent final : PointerEvent {
    static constexpr EventType kType = EventType::PointerLeave;
    PointerLeaveEvent() : PointerEvent(kType) { bubbles = false; }
};
/// Press and release of the left button on the same element.
struct ClickEvent final : PointerEvent { static constexpr EventType kType = EventType::Click; ClickEvent() : PointerEvent(kType) {} };

struct WheelEvent final : Event {
    static constexpr EventType kType = EventType::Wheel;
    WheelEvent() : Event(kType) {}
    Vec2 position;
    Vec2 delta; ///< +y: wheel away from the user
};

/// A key press (or repeat), sent to the focused element (the root when nothing has focus).
struct KeyDownEvent final : Event {
    static constexpr EventType kType = EventType::KeyDown;
    KeyDownEvent() : Event(kType) {}
    Key key = Key::None;
    bool repeat = false;
    Modifiers modifiers;
};

/// Typed text (UTF-8), sent to the focused element.
struct TextInputEvent final : Event {
    static constexpr EventType kType = EventType::TextInput;
    TextInputEvent() : Event(kType) {}
    std::string text;
};

struct FocusEvent : Event {
    explicit FocusEvent(EventType t) : Event(t) { bubbles = false; }
    Widget* relatedTarget = nullptr; ///< the element losing (FocusIn) or gaining (FocusOut) focus
};
struct FocusInEvent final : FocusEvent { static constexpr EventType kType = EventType::FocusIn; FocusInEvent() : FocusEvent(kType) {} };
struct FocusOutEvent final : FocusEvent { static constexpr EventType kType = EventType::FocusOut; FocusOutEvent() : FocusEvent(kType) {} };

/// A control's value changed (by the user or by code through setValue).
template <class T>
struct ValueChangeEvent final : Event {
    static constexpr EventType kType = EventType::Change;
    ValueChangeEvent(T old_, T value_) : Event(kType), oldValue(std::move(old_)), value(std::move(value_)) {}
    T oldValue;
    T value;
};

/// Identifies a registered callback (Widget::off).
using CallbackId = std::uint32_t;

} // namespace knit::retained
