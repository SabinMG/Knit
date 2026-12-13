#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "knit/Image.hpp"
#include "knit/retained/Retained.hpp"

namespace photos {

/// One picture: a file, or pixels made in code.
struct Photo {
    std::string title;
    std::filesystem::path path; ///< empty for generated pictures
    knit::ImageData pixels;     ///< generated pictures only
    knit::Vec2 size;            ///< in pixels
};

/// Generated landscapes in assorted shapes (portrait, square, wide), so the app runs without
/// any image files. The same `count` always gives the same pictures.
[[nodiscard]] std::vector<Photo> samplePhotos(int count = 24);
/// Every PNG/JPEG/BMP/TGA/GIF file in `folder`, by name; sizes come from `doc`'s image cache.
[[nodiscard]] std::vector<Photo> photosFromFolder(const std::filesystem::path& folder, knit::retained::Document& doc);

/// The photo app's behaviour: builds photos.kui into the document, lays the thumbnails out as a
/// staggered (masonry) grid, and opens a full view with previous / next.
///
/// Grid: as many columns as fit (each at least `minColumnWidth`); each picture goes into the
/// column that is shortest so far, so columns end up about the same height. Full view: click a
/// picture; ‹ › buttons or Left/Right move, Escape or a click beside the picture closes.
class PhotosApp {
public:
    PhotosApp(knit::retained::Document& doc, const std::filesystem::path& uiDir, std::vector<Photo> photos);
    ~PhotosApp();
    PhotosApp(const PhotosApp&) = delete;
    PhotosApp& operator=(const PhotosApp&) = delete;

    [[nodiscard]] const std::vector<knit::retained::Diagnostic>& diagnostics() const noexcept { return m_problems; }

    /// Call before Document::update with the same logical width: re-flows the columns when
    /// the number that fits changes.
    void layoutFor(float width);
    [[nodiscard]] std::size_t columnCount() const noexcept { return m_columns; }
    [[nodiscard]] std::size_t photoCount() const noexcept { return m_photos.size(); }

    /// Full view.
    void open(std::size_t index);
    void close();
    bool next();
    bool previous();
    /// The picture shown in the full view, if it is open.
    [[nodiscard]] std::optional<std::size_t> current() const noexcept { return m_current; }

    static constexpr float minColumnWidth = 220.0f;

private:
    void buildTiles();
    void reflow(std::size_t columns);
    void showCurrent();
    void setPicture(knit::retained::Image& image, const Photo& photo);

    knit::retained::Document& m_doc;
    std::vector<Photo> m_photos;
    std::vector<knit::retained::Diagnostic> m_problems;
    knit::retained::Widget* m_grid = nullptr;
    knit::retained::Widget* m_viewer = nullptr;
    knit::retained::Image* m_viewerImage = nullptr;
    std::vector<std::unique_ptr<knit::retained::Widget>> m_detached; ///< tiles between two reflows
    std::vector<knit::retained::Widget*> m_tiles;                    ///< one per photo, in order
    std::size_t m_columns = 0;
    std::optional<std::size_t> m_current;
};

} // namespace photos
