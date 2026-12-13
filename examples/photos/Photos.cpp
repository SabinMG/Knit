#include "Photos.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>

namespace photos {

using namespace knit::retained;
using knit::Color;

// ---- Pictures -----------------------------------------------------------------------------------

namespace {

struct Rgb {
    float r, g, b;
};

Rgb mix(Rgb a, Rgb b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }

Rgb hex(std::uint32_t v) {
    return {static_cast<float>((v >> 16) & 0xFF) / 255.0f, static_cast<float>((v >> 8) & 0xFF) / 255.0f,
            static_cast<float>(v & 0xFF) / 255.0f};
}

/// Sky top, sky horizon, sun, near hills, far hills.
struct Palette {
    Rgb skyTop, skyLow, sun, near, far;
};

const std::array<Palette, 6> kPalettes{{
    {hex(0x1d2b53), hex(0xff9e6d), hex(0xffe6a8), hex(0x2a1f3d), hex(0x7a4e7a)}, // dusk
    {hex(0x5aa9e6), hex(0xd8f0ff), hex(0xfffbe6), hex(0x2f5d3a), hex(0x7fb08a)}, // spring day
    {hex(0x0b1026), hex(0x3a4a8c), hex(0xe8ecff), hex(0x080b18), hex(0x25305e)}, // moonlight
    {hex(0xf2b880), hex(0xfbe3b8), hex(0xffffff), hex(0x9b5b34), hex(0xd49a6a)}, // desert
    {hex(0x3d1c4f), hex(0xe96f8f), hex(0xffd1a1), hex(0x1f2a44), hex(0x5a4a78)}, // violet evening
    {hex(0x9ad1d4), hex(0xeaf6f6), hex(0xffffff), hex(0x3f6e73), hex(0x8fbfc2)}, // cold coast
}};

const std::array<const char*, 12> kPlaces{"Harbour", "Ridge", "Lowlands", "Dunes", "Summit", "Valley",
                                          "Coast", "Meadow", "Canyon", "Fjord", "Plateau", "Lagoon"};

/// A landscape: sky gradient, sun, two hill layers. Small LCG so a seed always gives the same picture.
knit::ImageData landscape(int width, int height, unsigned seed) {
    auto random = [&seed] {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>(seed >> 8) / static_cast<float>(1u << 24);
    };
    const Palette& p = kPalettes[static_cast<std::size_t>(random() * kPalettes.size()) % kPalettes.size()];
    const float sunX = 0.2f + random() * 0.6f, sunY = 0.2f + random() * 0.3f, sunR = 0.05f + random() * 0.06f;
    const float farBase = 0.5f + random() * 0.15f, nearBase = 0.68f + random() * 0.15f;
    const float f1 = 3.0f + random() * 5.0f, f2 = 7.0f + random() * 9.0f, ph1 = random() * 6.28f, ph2 = random() * 6.28f;

    knit::ImageData img;
    img.width = width;
    img.height = height;
    img.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    for (int y = 0; y < height; ++y) {
        const float v = static_cast<float>(y) / static_cast<float>(height);
        for (int x = 0; x < width; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(width);
            Rgb c = mix(p.skyTop, p.skyLow, std::pow(v, 0.8f));
            // Sun with a soft glow (round in pixels, whatever the shape of the picture).
            const float dx = (u - sunX) * aspect, dy = v - sunY;
            const float d = std::sqrt(dx * dx + dy * dy);
            c = mix(c, p.sun, std::clamp(0.35f * (1.0f - d / (sunR * 4.0f)), 0.0f, 1.0f));
            if (d < sunR) c = p.sun;
            // Far and near hills: sums of sines along x (scaled by aspect so hills keep their size).
            const float wx = u * aspect;
            const float far = farBase + 0.05f * std::sin(wx * f1 + ph1) + 0.025f * std::sin(wx * f2 + ph2);
            const float near = nearBase + 0.06f * std::sin(wx * f1 * 0.7f + ph2) + 0.02f * std::sin(wx * f2 * 1.3f + ph1);
            if (v > far) c = mix(p.far, p.skyLow, std::clamp((far + 0.25f - v) * 0.8f, 0.0f, 0.4f));
            if (v > near) c = mix(p.near, p.far, std::clamp((v - near) * -1.5f + 0.25f, 0.0f, 0.25f));
            std::uint8_t* px = &img.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4];
            px[0] = static_cast<std::uint8_t>(std::lround(std::clamp(c.r, 0.0f, 1.0f) * 255.0f));
            px[1] = static_cast<std::uint8_t>(std::lround(std::clamp(c.g, 0.0f, 1.0f) * 255.0f));
            px[2] = static_cast<std::uint8_t>(std::lround(std::clamp(c.b, 0.0f, 1.0f) * 255.0f));
            px[3] = 255;
        }
    }
    return img;
}

bool isImageFile(const std::filesystem::path& p) {
    std::string ext = p.extension().string();
    for (char& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga" || ext == ".gif";
}

} // namespace

std::vector<Photo> samplePhotos(int count) {
    // Shapes in a loose rotation: portrait, wide, square, tall, landscape, panorama.
    static constexpr std::array<std::pair<int, int>, 6> kShapes{{{540, 720}, {720, 480}, {600, 600}, {480, 800}, {720, 540}, {800, 400}}};
    std::vector<Photo> out;
    out.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        const auto [w, h] = kShapes[static_cast<std::size_t>(i * 5 + i / 6) % kShapes.size()];
        Photo p;
        p.title = std::string(kPlaces[static_cast<std::size_t>(i) % kPlaces.size()]) + " " + std::to_string(i / 12 + 1);
        p.pixels = landscape(w, h, 7919u * static_cast<unsigned>(i + 1));
        p.size = {static_cast<float>(w), static_cast<float>(h)};
        out.push_back(std::move(p));
    }
    return out;
}

std::vector<Photo> photosFromFolder(const std::filesystem::path& folder, Document& doc) {
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(folder, ec))
        if (entry.is_regular_file() && isImageFile(entry.path())) files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    std::vector<Photo> out;
    for (const auto& f : files) {
        const auto source = doc.image(f); // decoded once, shared by the thumbnail and the full view
        if (!source || source->empty()) continue;
        out.push_back({f.stem().string(), f, {}, source->size()});
    }
    return out;
}

// ---- App ----------------------------------------------------------------------------------------

PhotosApp::PhotosApp(Document& doc, const std::filesystem::path& uiDir, std::vector<Photo> photos)
    : m_doc(doc), m_photos(std::move(photos)) {
    const auto ui = Template::fromFile(uiDir / "photos.kui");
    m_problems = ui->diagnostics();
    for (const Diagnostic& d : ui->instantiate(doc.root())) m_problems.push_back(d);
    for (const auto& sheet : doc.root().styleSheets())
        for (const Diagnostic& d : sheet->diagnostics()) m_problems.push_back({d.line, d.column, sheet->path().filename().string() + ": " + d.message});

    Widget& root = doc.root();
    m_grid = root.find("grid");
    m_viewer = root.find("viewer");
    m_viewerImage = root.find<Image>("viewer-image");
    if (!m_grid || !m_viewer || !m_viewerImage) {
        m_problems.push_back({0, 0, "photos.kui must have widgets named grid, viewer and viewer-image"});
        return;
    }
    if (auto* count = root.find<Label>("count"))
        count->setText(std::to_string(m_photos.size()) + (m_photos.size() == 1 ? " picture" : " pictures"));
    if (auto* empty = root.find("empty")) empty->toggleClass("hidden", !m_photos.empty());

    // Full view: keys while it has focus, buttons, and a click beside the picture closes it.
    m_viewer->setFocusable(true);
    m_viewer->on<KeyDownEvent>([this](KeyDownEvent& k) {
        switch (k.key) {
        case knit::Key::Right: next(); break;
        case knit::Key::Left: previous(); break;
        case knit::Key::Home: open(0); break;
        case knit::Key::End: open(m_photos.size() - 1); break;
        case knit::Key::Escape: close(); break;
        default: return;
        }
        k.stopPropagation();
    });
    m_viewer->on<ClickEvent>([this](ClickEvent& e) {
        const Widget* t = e.target;
        if (t == m_viewer || (t && t->hasClass("viewer-stage"))) close();
    });
    if (auto* b = root.find<Button>("viewer-next")) b->onClick([this] { next(); });
    if (auto* b = root.find<Button>("viewer-prev")) b->onClick([this] { previous(); });
    if (auto* b = root.find<Button>("viewer-close")) b->onClick([this] { close(); });

    buildTiles();
}

PhotosApp::~PhotosApp() = default;

void PhotosApp::setPicture(Image& image, const Photo& photo) {
    if (!photo.path.empty()) image.setSource(photo.path); // the document's cache: one decode, one texture
    else image.setImage(photo.pixels);
}

void PhotosApp::buildTiles() {
    for (std::size_t i = 0; i < m_photos.size(); ++i) {
        auto tile = std::make_unique<Widget>();
        tile->addClass("tile");
        tile->setName("tile-" + std::to_string(i));
        tile->setCursor(knit::Cursor::Hand);
        auto& thumb = tile->add<Image>().addClass("thumb");
        setPicture(thumb, m_photos[i]);
        auto& caption = tile->add<Widget>().addClass("caption");
        caption.add<Label>(m_photos[i].title).addClass("caption-title");
        tile->on<ClickEvent>([this, i](ClickEvent&) { open(i); });
        m_tiles.push_back(tile.get());
        m_detached.push_back(std::move(tile));
    }
}

void PhotosApp::layoutFor(float width) {
    if (!m_grid) return;
    // Columns of at least minColumnWidth, with the grid's padding and gaps taken out. The values
    // are photos.css's (.grid): this runs before the first styling, so it can't ask the grid.
    constexpr float kGridPadding = 24.0f, kGap = 14.0f;
    const float inner = width - 2.0f * kGridPadding;
    const auto fit = static_cast<std::size_t>(std::max(1.0f, std::floor((inner + kGap) / (minColumnWidth + kGap))));
    const std::size_t columns = std::clamp<std::size_t>(fit, 1, 6);
    if (columns != m_columns) reflow(columns);
}

void PhotosApp::reflow(std::size_t columns) {
    m_columns = columns;
    // Take the tiles out of the old columns (keeping them, and their textures), then refill.
    for (Widget* tile : m_tiles)
        if (Widget* column = tile->parent()) m_detached.push_back(column->detach(*tile));
    m_grid->clear();
    std::vector<Widget*> cols;
    std::vector<float> heights(columns, 0.0f);
    for (std::size_t c = 0; c < columns; ++c) cols.push_back(&m_grid->add<Widget>().addClass("column"));
    // Shortest column first, measured in "height per unit of width" (+ a little for the gap).
    std::vector<std::unique_ptr<Widget>> pending = std::move(m_detached);
    m_detached.clear();
    std::sort(pending.begin(), pending.end(), [this](const auto& a, const auto& b) {
        return std::find(m_tiles.begin(), m_tiles.end(), a.get()) < std::find(m_tiles.begin(), m_tiles.end(), b.get());
    });
    for (auto& tile : pending) {
        const auto index = static_cast<std::size_t>(std::find(m_tiles.begin(), m_tiles.end(), tile.get()) - m_tiles.begin());
        const knit::Vec2 size = m_photos[index].size;
        const std::size_t c = static_cast<std::size_t>(std::min_element(heights.begin(), heights.end()) - heights.begin());
        heights[c] += (size.x > 0.0f ? size.y / size.x : 1.0f) + 0.05f;
        cols[c]->append(std::move(tile));
    }
}

void PhotosApp::open(std::size_t index) {
    if (index >= m_photos.size() || !m_viewer) return;
    m_current = index;
    m_viewer->removeClass("hidden");
    m_viewer->focus();
    showCurrent();
}

void PhotosApp::close() {
    if (!m_current || !m_viewer) return;
    const std::size_t was = *m_current;
    m_current.reset();
    m_viewer->addClass("hidden");
    m_viewerImage->clear(); // releases the full-size copy of generated pictures
    if (auto* view = m_doc.root().find<ScrollView>("grid-view")) view->scrollIntoView(*m_tiles[was]);
}

bool PhotosApp::next() {
    if (!m_current || *m_current + 1 >= m_photos.size()) return false;
    ++*m_current;
    showCurrent();
    return true;
}

bool PhotosApp::previous() {
    if (!m_current || *m_current == 0) return false;
    --*m_current;
    showCurrent();
    return true;
}

void PhotosApp::showCurrent() {
    const std::size_t i = *m_current;
    const Photo& photo = m_photos[i];
    setPicture(*m_viewerImage, photo);
    Widget& root = m_doc.root();
    if (auto* l = root.find<Label>("viewer-title")) l->setText(photo.title);
    if (auto* l = root.find<Label>("viewer-index")) l->setText(std::to_string(i + 1) + " / " + std::to_string(m_photos.size()));
    if (auto* l = root.find<Label>("viewer-size"))
        l->setText(std::to_string(static_cast<int>(photo.size.x)) + " × " + std::to_string(static_cast<int>(photo.size.y)));
    if (auto* b = root.find<Button>("viewer-prev")) b->setEnabled(i > 0);
    if (auto* b = root.find<Button>("viewer-next")) b->setEnabled(i + 1 < m_photos.size());
}

} // namespace photos
