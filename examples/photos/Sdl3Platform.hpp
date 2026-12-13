#pragma once

#include <SDL3/SDL.h>

#include <array>

#include "knit/Input.hpp"

namespace knit::retained {
class Document;
}

namespace knit::sdl3 {

/// (SDL3 platform layer for the Knit gallery; each example keeps its own copy.)
/// Translates SDL3 events into knit::Input and applies knit::FrameOutput (cursor, IME) back.
/// Positions are converted to framebuffer pixels, the space the UI draws in.
class Platform {
public:
    explicit Platform(SDL_Window* window);
    ~Platform();
    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;

    /// Feeds one SDL event. Returns true if it was consumed as UI input.
    bool processEvent(const SDL_Event& event);
    /// Updates time and modifiers. Call once per frame before Document::processInput.
    void newFrame();
    [[nodiscard]] Input& input() noexcept { return m_input; }
    /// Framebuffer size in pixels.
    [[nodiscard]] Vec2 displaySize() const;
    /// The UI scale SDL recommends for the window's display.
    [[nodiscard]] float displayScale() const;
    /// Cursor shape, text input and IME area.
    void applyOutput(const FrameOutput& out);
    /// Routes the document's clipboard through SDL.
    void installClipboard(retained::Document& doc);

private:
    SDL_Window* m_window;
    Input m_input;
    std::array<SDL_Cursor*, 7> m_cursors{};
    Cursor m_currentCursor = Cursor::Arrow;
    bool m_textInputOn = false;
};

} // namespace knit::sdl3
