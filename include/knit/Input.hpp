#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "knit/Math.hpp"

namespace knit {

/// Keys the toolkit reacts to. Hosts map their (layout-aware) key codes to these.
enum class Key : std::uint8_t {
    None,
    Tab, Left, Right, Up, Down, PageUp, PageDown, Home, End, Insert, Delete, Backspace,
    Space, Enter, Escape,
    A, C, V, X, Y, Z,
    Count
};

enum class MouseButton : std::uint8_t { Left, Right, Middle, Count };
inline constexpr int kMouseButtonCount = static_cast<int>(MouseButton::Count);

struct Modifiers {
    bool ctrl = false;
    bool shift = false;
    bool alt = false;
    bool super = false;    ///< Cmd on macOS, Windows key elsewhere
    bool shortcut = false; ///< the "command" modifier: Ctrl, or Cmd on macOS (the host decides)
};

struct KeyEvent {
    Key key = Key::None;
    bool repeat = false;
};

struct MouseButtonEvent {
    MouseButton button = MouseButton::Left;
    bool down = false;
    int clicks = 1; ///< 2 for a double click (from the OS)
};

/// Input for one frame. The host fills it from platform events, passes it to
/// Context::beginFrame, then calls clearFrameEvents() before collecting the next frame.
/// Positions are framebuffer pixels: the same space as drawing.
struct Input {
    Vec2 mousePos{-1e9f, -1e9f}; ///< far off-screen when the mouse is outside the window
    bool mouseDown[kMouseButtonCount] = {};
    std::vector<MouseButtonEvent> mouseEvents; ///< in order, so a click inside one frame is not lost
    Vec2 wheel;                                ///< +y scrolls content up (wheel away from the user)
    Modifiers mods;
    std::vector<KeyEvent> keys; ///< presses and repeats this frame
    std::string text;           ///< UTF-8 text typed this frame
    double time = 0.0;          ///< seconds, monotonic

    void addMouseButton(MouseButton b, bool down, int clicks = 1) {
        mouseDown[static_cast<int>(b)] = down;
        mouseEvents.push_back({b, down, clicks});
    }
    void addKey(Key key, bool repeat = false) { keys.push_back({key, repeat}); }
    void addText(std::string_view utf8) { text.append(utf8); }

    /// Clears the per-frame events; held buttons and the mouse position stay.
    void clearFrameEvents() {
        mouseEvents.clear();
        keys.clear();
        text.clear();
        wheel = {};
    }
};

enum class Cursor : std::uint8_t { Arrow, TextInput, ResizeH, ResizeV, ResizeNWSE, Hand, NotAllowed };

/// What the UI asks of the host after a frame.
struct FrameOutput {
    Cursor cursor = Cursor::Arrow;
    bool wantMouse = false;     ///< mouse is over UI or a widget holds it: don't route it to the app
    bool wantKeyboard = false;  ///< a widget has keyboard focus: don't run app shortcuts
    bool wantTextInput = false; ///< turn on OS text input / IME
    Rect textInputRect;         ///< caret rectangle, to place the IME candidate window
};

} // namespace knit
