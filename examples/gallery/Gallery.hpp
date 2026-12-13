#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string_view>
#include <vector>

#include "knit/retained/Retained.hpp"

namespace gallery {

/// The gallery's behaviour: builds the UI from gallery.kui into the document and wires every
/// page by widget name. Owns the data the pages share (the binding page's model, counters).
class Gallery {
public:
    /// Loads `dir`/gallery.kui into `doc`. Problems (markup, style sheets, bind paths) are
    /// returned by diagnostics().
    Gallery(knit::retained::Document& doc, std::filesystem::path dir);
    ~Gallery();
    Gallery(const Gallery&) = delete;
    Gallery& operator=(const Gallery&) = delete;

    [[nodiscard]] const std::vector<knit::retained::Diagnostic>& diagnostics() const noexcept;

    /// Shows a page by id ("overview", "text", ...) or by 0-based index; false if unknown.
    bool showPage(std::string_view id);
    bool showPage(std::size_t index);
    void setLightTheme(bool light);

    /// After each frame: feeds the overview's tiles. Only frames that changed something count.
    void frameDone(const knit::retained::UpdateStats& stats, std::size_t vertices);

    struct State; ///< what the callbacks share (defined in Gallery.cpp)

private:
    std::shared_ptr<State> m_state;
};

} // namespace gallery
