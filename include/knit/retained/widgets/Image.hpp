#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "knit/DrawList.hpp"
#include "knit/Image.hpp"
#include "knit/retained/Widget.hpp"

namespace knit::retained {

/// One picture, shared by every Image widget that shows it: decoded pixels (until uploaded),
/// or a texture the application owns. Document::image() caches files; Image::setImage() and
/// Image::setTexture() make private ones. Size is in image pixels.
class ImageSource {
public:
    /// Decoded pixels (empty with an error if decoding failed).
    explicit ImageSource(ImageData pixels, std::filesystem::path path = {}, std::string error = {});
    /// A texture the application created and keeps alive (e.g. a 3D viewport render target).
    ImageSource(TextureId texture, Vec2 size);

    [[nodiscard]] Vec2 size() const noexcept { return m_size; }
    [[nodiscard]] bool empty() const noexcept { return m_size.x <= 0 || m_size.y <= 0; }
    /// Why the image is empty (file missing, not an image, …); empty when it loaded.
    [[nodiscard]] const std::string& error() const noexcept { return m_error; }
    [[nodiscard]] const std::filesystem::path& path() const noexcept { return m_path; }
    /// The application texture this source wraps (setTexture), if any.
    [[nodiscard]] std::optional<TextureId> externalTexture() const noexcept { return m_external; }

private:
    friend class Document;
    ImageData m_pixels;            ///< kept until uploaded; files are re-read for a new host
    std::filesystem::path m_path;
    std::string m_error;
    Vec2 m_size;
    std::optional<TextureId> m_external;  ///< application-owned texture: never uploaded or destroyed
    std::optional<TextureId> m_texture;   ///< uploaded by a document's texture host
    std::uint64_t m_generation = 0;       ///< the host generation m_texture belongs to
};

/// A picture: a file (`src`, PNG/JPEG/BMP/TGA/GIF), decoded pixels, or an application texture.
/// Its natural size is the image's size in logical pixels; with only a width or a height set
/// it keeps the aspect ratio. `object-fit` places it in the content box, and border-radius
/// rounds the picture's corners.
///     <Image src="icons/logo.png" style="width: 64px; border-radius: 32px"/>
///     viewport.add<Image>().setTexture(sceneTexture, {1280, 720}).addClass("viewport");
/// Needs Document::setTextureHost() to draw files and pixels.
class Image : public WidgetT<Image, Widget> {
public:
    Image() = default;
    explicit Image(std::filesystem::path src) { setSource(std::move(src)); }

    [[nodiscard]] std::string_view typeName() const override { return "Image"; }

    /// A file, loaded through the document's cache (relative paths are relative to the
    /// working directory; in markup, to the .kui file).
    Image& setSource(std::filesystem::path path);
    [[nodiscard]] const std::filesystem::path& sourcePath() const noexcept { return m_path; }
    /// Decoded pixels made in code.
    Image& setImage(ImageData pixels);
    /// A picture shared with other Image widgets: one decode, one texture, however many show it
    /// (thumbnails in a VirtualList, icons). Make one with std::make_shared<ImageSource>(pixels).
    Image& setSource(std::shared_ptr<ImageSource> source);
    /// A texture the application owns, drawn as is; `size` is its natural size in pixels.
    Image& setTexture(TextureId texture, Vec2 size);
    /// Shows nothing.
    Image& clear();

    /// The picture, once the widget is in a document (for files) or set in code.
    [[nodiscard]] const std::shared_ptr<ImageSource>& source() const noexcept { return m_source; }
    /// Why nothing shows: the file's load error, or empty.
    [[nodiscard]] std::string error() const;

    /// Where the picture goes inside `content` for an image of `natural` size (both in the same
    /// units), and which part of it shows (uv0–uv1). Public for tests and custom widgets.
    struct Placement {
        Rect rect;
        Vec2 uv0{0, 0}, uv1{1, 1};
    };
    [[nodiscard]] static Placement place(Rect content, Vec2 natural, ObjectFit fit);

    [[nodiscard]] bool hasMeasure() const override { return true; }
    [[nodiscard]] Vec2 measureContent(float width, MeasureMode widthMode, float height, MeasureMode heightMode) override;
    void paintContent(PaintContext& ctx) override;

protected:
    void onAttach(Document& doc) override;
    void onDetach(Document& doc) override;

private:
    void changed();

    std::filesystem::path m_path;
    std::shared_ptr<ImageSource> m_source;
};

} // namespace knit::retained
