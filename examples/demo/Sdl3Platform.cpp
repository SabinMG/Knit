#include "Sdl3Platform.hpp"

#include <string>

#include "knit/retained/Document.hpp"

namespace knit::sdl3 {

namespace {

Key mapKey(SDL_Keycode k) {
    switch (k) {
    case SDLK_TAB: return Key::Tab;
    case SDLK_LEFT: return Key::Left;
    case SDLK_RIGHT: return Key::Right;
    case SDLK_UP: return Key::Up;
    case SDLK_DOWN: return Key::Down;
    case SDLK_PAGEUP: return Key::PageUp;
    case SDLK_PAGEDOWN: return Key::PageDown;
    case SDLK_HOME: return Key::Home;
    case SDLK_END: return Key::End;
    case SDLK_INSERT: return Key::Insert;
    case SDLK_DELETE: return Key::Delete;
    case SDLK_BACKSPACE: return Key::Backspace;
    case SDLK_SPACE: return Key::Space;
    case SDLK_RETURN:
    case SDLK_KP_ENTER: return Key::Enter;
    case SDLK_ESCAPE: return Key::Escape;
    case SDLK_A: return Key::A;
    case SDLK_C: return Key::C;
    case SDLK_V: return Key::V;
    case SDLK_X: return Key::X;
    case SDLK_Y: return Key::Y;
    case SDLK_Z: return Key::Z;
    default: return Key::None;
    }
}

bool mapButton(Uint8 b, MouseButton& out) {
    switch (b) {
    case SDL_BUTTON_LEFT: out = MouseButton::Left; return true;
    case SDL_BUTTON_RIGHT: out = MouseButton::Right; return true;
    case SDL_BUTTON_MIDDLE: out = MouseButton::Middle; return true;
    default: return false;
    }
}

} // namespace

Platform::Platform(SDL_Window* window) : m_window(window) {
    constexpr SDL_SystemCursor ids[] = {SDL_SYSTEM_CURSOR_DEFAULT, SDL_SYSTEM_CURSOR_TEXT,     SDL_SYSTEM_CURSOR_EW_RESIZE,
                                        SDL_SYSTEM_CURSOR_NS_RESIZE, SDL_SYSTEM_CURSOR_NWSE_RESIZE, SDL_SYSTEM_CURSOR_POINTER,
                                        SDL_SYSTEM_CURSOR_NOT_ALLOWED};
    for (std::size_t i = 0; i < m_cursors.size(); ++i) m_cursors[i] = SDL_CreateSystemCursor(ids[i]);
}

Platform::~Platform() {
    if (m_textInputOn) SDL_StopTextInput(m_window);
    for (SDL_Cursor* c : m_cursors)
        if (c) SDL_DestroyCursor(c);
}

bool Platform::processEvent(const SDL_Event& e) {
    const float density = SDL_GetWindowPixelDensity(m_window);
    switch (e.type) {
    case SDL_EVENT_MOUSE_MOTION:
        m_input.mousePos = {e.motion.x * density, e.motion.y * density};
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        MouseButton b;
        if (!mapButton(e.button.button, b)) return false;
        m_input.mousePos = {e.button.x * density, e.button.y * density};
        m_input.addMouseButton(b, e.type == SDL_EVENT_MOUSE_BUTTON_DOWN, e.button.clicks);
        return true;
    }
    case SDL_EVENT_MOUSE_WHEEL:
        m_input.wheel += {e.wheel.x, e.wheel.y};
        return true;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        m_input.mousePos = {-1e9f, -1e9f};
        return true;
    case SDL_EVENT_KEY_DOWN: {
        const Key k = mapKey(e.key.key);
        if (k == Key::None) return false;
        m_input.addKey(k, e.key.repeat);
        return true;
    }
    case SDL_EVENT_TEXT_INPUT:
        m_input.addText(e.text.text);
        return true;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        for (bool& d : m_input.mouseDown) d = false;
        return false;
    default: return false;
    }
}

void Platform::newFrame() {
    m_input.time = static_cast<double>(SDL_GetTicksNS()) * 1e-9;
    const SDL_Keymod mod = SDL_GetModState();
    m_input.mods.ctrl = (mod & SDL_KMOD_CTRL) != 0;
    m_input.mods.shift = (mod & SDL_KMOD_SHIFT) != 0;
    m_input.mods.alt = (mod & SDL_KMOD_ALT) != 0;
    m_input.mods.super = (mod & SDL_KMOD_GUI) != 0;
#if defined(__APPLE__)
    m_input.mods.shortcut = m_input.mods.super;
#else
    m_input.mods.shortcut = m_input.mods.ctrl;
#endif
}

Vec2 Platform::displaySize() const {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(m_window, &w, &h);
    return {static_cast<float>(w), static_cast<float>(h)};
}

float Platform::displayScale() const {
    const float s = SDL_GetWindowDisplayScale(m_window);
    return s > 0.0f ? s : 1.0f;
}

void Platform::applyOutput(const FrameOutput& out) {
    if (out.cursor != m_currentCursor) {
        m_currentCursor = out.cursor;
        if (SDL_Cursor* c = m_cursors[static_cast<std::size_t>(out.cursor)]) SDL_SetCursor(c);
    }
    if (out.wantTextInput) {
        const float density = SDL_GetWindowPixelDensity(m_window);
        const SDL_Rect area{static_cast<int>(out.textInputRect.min.x / density), static_cast<int>(out.textInputRect.min.y / density),
                            static_cast<int>(out.textInputRect.width() / density) + 1,
                            static_cast<int>(out.textInputRect.height() / density)};
        SDL_SetTextInputArea(m_window, &area, 0);
        if (!m_textInputOn) SDL_StartTextInput(m_window);
        m_textInputOn = true;
    } else if (m_textInputOn) {
        SDL_StopTextInput(m_window);
        m_textInputOn = false;
    }
}

void Platform::installClipboard(retained::Document& doc) {
    doc.setClipboardHandlers(
        [] {
            std::string text;
            if (char* s = SDL_GetClipboardText()) {
                text = s;
                SDL_free(s);
            }
            return text;
        },
        [](std::string_view text) { SDL_SetClipboardText(std::string(text).c_str()); });
}

} // namespace knit::sdl3
