#include "knit/retained/widgets/Image.hpp"

#include <algorithm>
#include <cmath>

#include "knit/retained/Document.hpp"
#include "knit/retained/Paint.hpp"

namespace knit::retained {

// ---- ImageSource --------------------------------------------------------------------------------

ImageSource::ImageSource(ImageData pixels, std::filesystem::path path, std::string error)
    : m_pixels(std::move(pixels)), m_path(std::move(path)), m_error(std::move(error)),
      m_size{static_cast<float>(m_pixels.width), static_cast<float>(m_pixels.height)} {
    if (m_pixels.empty()) m_size = {};
}

ImageSource::ImageSource(TextureId texture, Vec2 size) : m_size(size), m_external(texture) {}

// ---- Image --------------------------------------------------------------------------------------

void Image::changed() {
    markLayoutDirty();
    markRepaint();
}

Image& Image::setSource(std::filesystem::path path) {
    if (path == m_path && (m_source || path.empty())) return *this;
    m_path = std::move(path);
    m_source.reset();
    if (Document* doc = document(); doc && !m_path.empty()) m_source = doc->image(m_path);
    changed();
    return *this;
}

Image& Image::setImage(ImageData pixels) {
    m_path.clear();
    m_source = std::make_shared<ImageSource>(std::move(pixels));
    changed();
    return *this;
}

Image& Image::setSource(std::shared_ptr<ImageSource> source) {
    if (source == m_source && m_path.empty()) return *this;
    m_path.clear();
    m_source = std::move(source);
    changed();
    return *this;
}

Image& Image::setTexture(TextureId texture, Vec2 size) {
    if (m_source && m_source->externalTexture() == texture && m_source->size() == size && m_path.empty()) return *this;
    m_path.clear();
    m_source = std::make_shared<ImageSource>(texture, size);
    changed();
    return *this;
}

Image& Image::clear() {
    m_path.clear();
    m_source.reset();
    changed();
    return *this;
}

std::string Image::error() const { return m_source ? m_source->error() : std::string(); }

void Image::onAttach(Document& doc) {
    if (!m_path.empty()) m_source = doc.image(m_path);
}

void Image::onDetach(Document&) {
    if (!m_path.empty()) m_source.reset(); // reloaded through the next document's cache
}

Vec2 Image::measureContent(float width, MeasureMode widthMode, float height, MeasureMode heightMode) {
    if (!m_source || m_source->empty()) return {};
    const Vec2 n = m_source->size();
    const float aspect = n.x / n.y;
    const bool w = widthMode != MeasureMode::Undefined, h = heightMode != MeasureMode::Undefined;
    if (widthMode == MeasureMode::Exactly && heightMode == MeasureMode::Exactly) return {width, height};
    // The width decides: exact, or at most the space there is (never wider than natural).
    if (widthMode == MeasureMode::Exactly) return {width, width / aspect};
    if (heightMode == MeasureMode::Exactly) return {height * aspect, height};
    Vec2 size = n;
    if (w && size.x > width) size = {width, width / aspect};
    if (h && size.y > height) size = {height * aspect, height};
    return size;
}

Image::Placement Image::place(Rect content, Vec2 natural, ObjectFit fit) {
    Placement p{content};
    const Vec2 box = content.size();
    if (natural.x <= 0 || natural.y <= 0 || box.x <= 0 || box.y <= 0 || fit == ObjectFit::Fill) return p;
    const float contain = std::min(box.x / natural.x, box.y / natural.y);
    float scale = 1.0f;
    switch (fit) {
    case ObjectFit::Contain: scale = contain; break;
    case ObjectFit::Cover: scale = std::max(box.x / natural.x, box.y / natural.y); break;
    case ObjectFit::None: scale = 1.0f; break;
    case ObjectFit::ScaleDown: scale = std::min(1.0f, contain); break;
    case ObjectFit::Fill: break;
    }
    const Vec2 drawn = natural * scale;
    const Vec2 center = content.min + box * 0.5f;
    const Rect full{center - drawn * 0.5f, center + drawn * 0.5f};
    // Crop to the content box, moving the uvs by the same fraction.
    p.rect = {{std::max(full.min.x, content.min.x), std::max(full.min.y, content.min.y)},
              {std::min(full.max.x, content.max.x), std::min(full.max.y, content.max.y)}};
    p.uv0 = {(p.rect.min.x - full.min.x) / drawn.x, (p.rect.min.y - full.min.y) / drawn.y};
    p.uv1 = {(p.rect.max.x - full.min.x) / drawn.x, (p.rect.max.y - full.min.y) / drawn.y};
    return p;
}

void Image::paintContent(PaintContext& ctx) {
    if (!m_source || m_source->empty()) return;
    const std::optional<TextureId> texture = ctx.document.textureFor(m_source);
    if (!texture) return;
    const ComputedStyle& s = computedStyle();
    // The natural size in physical pixels, so `none` shows the image at its logical size.
    const Placement p = place(ctx.contentBox, m_source->size() * ctx.scale, s.objectFit);
    if (p.rect.empty()) return;
    // border-radius rounds the picture: each corner's radius, less how far the picture sits
    // inside the border box there (padding, border, letterboxing).
    const Rect& b = ctx.borderBox;
    auto inset = [](float r, float dx, float dy) { return std::max(0.0f, r - std::max(dx, dy)); };
    const CornerRadii radii{inset(ctx.px(s.borderTopLeftRadius), p.rect.min.x - b.min.x, p.rect.min.y - b.min.y),
                            inset(ctx.px(s.borderTopRightRadius), b.max.x - p.rect.max.x, p.rect.min.y - b.min.y),
                            inset(ctx.px(s.borderBottomRightRadius), b.max.x - p.rect.max.x, b.max.y - p.rect.max.y),
                            inset(ctx.px(s.borderBottomLeftRadius), p.rect.min.x - b.min.x, b.max.y - p.rect.max.y)};
    ctx.list.roundedImage(p.rect, *texture, radii, p.uv0, p.uv1);
}

} // namespace knit::retained
