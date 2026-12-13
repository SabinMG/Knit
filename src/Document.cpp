#include "knit/retained/Document.hpp"
#include "knit/retained/widgets/Image.hpp"

#include "knit/Font.hpp"
#include "knit/detail/Utf8.hpp"
#include "knit/retained/LayoutEngine.hpp"
#include "knit/retained/StyleSheet.hpp"

#include <algorithm>

namespace knit::retained {

Document::Document() : m_layoutEngine(makeDefaultLayoutEngine()), m_theme(defaultTheme()) {
    m_themeSeenVersion = m_theme->version();
    m_root.setDocument(this);
}

void Document::setTheme(std::shared_ptr<StyleSheet> theme) {
    m_theme = std::move(theme);
    m_themeSeenVersion = m_theme ? m_theme->version() : 0;
    m_root.markStyleDirtySubtree();
}

Document::~Document() {
    // Detach before members go away so onDetach hooks still see a valid document.
    m_root.setDocument(nullptr);
    if (m_textureHost.destroy)
        for (const Upload& u : m_uploads) m_textureHost.destroy(u.texture);
}

// ---- Images ---------------------------------------------------------------------------------------

void Document::setTextureHost(TextureHost host) {
    if (m_textureHost.destroy)
        for (const Upload& u : m_uploads) m_textureHost.destroy(u.texture);
    m_uploads.clear();
    m_textureHost = std::move(host);
    ++m_textureGeneration; // every source uploads again, through the new host
    invalidatePaint();
}

std::shared_ptr<ImageSource> Document::image(const std::filesystem::path& path) {
    std::error_code ec;
    std::filesystem::path key = std::filesystem::absolute(path, ec);
    if (ec) key = path;
    key = key.lexically_normal();
    if (const auto it = m_images.find(key.string()); it != m_images.end()) return it->second;
    std::string error;
    ImageData pixels = ImageData::fromFile(key, &error);
    auto source = std::make_shared<ImageSource>(std::move(pixels), key, std::move(error));
    m_images.emplace(key.string(), source);
    return source;
}

std::size_t Document::releaseUnusedImages() {
    return std::erase_if(m_images, [](const auto& entry) { return entry.second.use_count() == 1; });
}

std::optional<TextureId> Document::textureFor(const std::shared_ptr<ImageSource>& source) {
    if (!source) return std::nullopt;
    ImageSource& src = *source;
    if (src.m_external) return src.m_external;
    if (src.empty() || !m_textureHost.create) return std::nullopt;
    if (src.m_texture && src.m_generation == m_textureGeneration) return src.m_texture;
    if (src.m_pixels.empty() && !src.m_path.empty()) // uploaded to an earlier host: read it again
        src.m_pixels = ImageData::fromFile(src.m_path);
    if (src.m_pixels.empty()) return std::nullopt;
    const TextureId id = m_textureHost.create(src.m_pixels);
    src.m_texture = id;
    src.m_generation = m_textureGeneration;
    if (!src.m_path.empty()) src.m_pixels = {}; // files can be read again; pixels made in code are kept
    m_uploads.push_back({source, id});            // destroyed once no widget or cache holds the source
    return id;
}

void Document::destroyReleasedTextures() {
    std::erase_if(m_uploads, [this](const Upload& u) {
        if (!u.source.expired()) return false;
        if (m_textureHost.destroy) m_textureHost.destroy(u.texture);
        return true;
    });
}

namespace {
std::function<std::unique_ptr<LayoutEngine>()>& defaultEngineFactory() {
    static std::function<std::unique_ptr<LayoutEngine>()> factory;
    return factory;
}
} // namespace

void Document::setDefaultLayoutEngine(std::function<std::unique_ptr<LayoutEngine>()> factory) {
    defaultEngineFactory() = std::move(factory);
}

std::unique_ptr<LayoutEngine> Document::makeDefaultLayoutEngine() {
    if (const auto& factory = defaultEngineFactory())
        if (auto engine = factory()) return engine;
    return makeFlexLayoutEngine();
}

void Document::setLayoutEngine(std::unique_ptr<LayoutEngine> engine) {
    if (!engine) engine = makeDefaultLayoutEngine();
    m_layoutEngine = std::move(engine);
    m_root.forEach([](Widget& e) {
        e.m_layoutData.reset();
        e.m_layoutDirty = true;
    });
}

void Document::update(Vec2 size) {
    m_stats = {};
    checkSheetVersions();
    if (size != m_size) {
        m_size = size;
        m_root.markLayoutDirty();
    }
    // A postLayout() hook may change the tree (a VirtualList adding the rows that came into
    // view, a SplitView applying weights): style and lay out again, a few times at most, so
    // the frame shows the settled result.
    for (int pass = 0; pass < 4; ++pass) {
        if (m_root.m_childStyleDirty || m_root.m_styleDirty) resolveStyles(m_root, nullptr, false);
        if (!m_root.m_layoutDirty) break;
        m_root.m_layout = Rect::xywh(0, 0, size.x, size.y);
        m_layoutEngine->layout(m_root, size, m_stats);
        m_root.forEach([](Widget& e) { e.m_layoutDirty = false; }); // whatever the engine skipped
        updateGlobalRects(m_root, {}, true);
        m_globalRectsDirty = false;
        m_needsRepaint = true;
    }
    if (m_globalRectsDirty) { // a children offset changed (scrolling): move, don't relayout
        updateGlobalRects(m_root, {}, false);
        m_globalRectsDirty = false;
        m_needsRepaint = true;
    }
}

void Document::setFontAtlas(FontAtlas* atlas) {
    m_atlas = atlas;
    invalidatePaint(); // cached glyph coordinates belong to the old atlas
}

void Document::setFontResolver(FontResolver resolver) {
    m_fontResolver = std::move(resolver);
    m_root.forEach([](Widget& e) { if (e.hasMeasure()) e.markLayoutDirty(); });
    invalidatePaint();
}

void Document::setScale(float scale) {
    if (scale <= 0.0f || scale == m_scale) return;
    m_scale = scale;
    // Fonts are usually re-rasterised at the new scale: re-measure text, and repaint.
    m_root.forEach([](Widget& e) { if (e.hasMeasure()) e.markLayoutDirty(); });
    invalidatePaint();
}

Font* Document::fontFor(float size, FontWeight weight, FontStyle style) const {
    if (m_fontResolver)
        if (Font* f = m_fontResolver(size, weight, style)) return f;
    return m_font;
}

void Document::setFont(Font* font) {
    if (m_font == font) return;
    m_font = font;
    m_root.forEach([](Widget& e) { if (e.hasMeasure()) e.markLayoutDirty(); });
    invalidatePaint();
}

Vec2 Document::measureText(std::string_view text, float fontSize, FontWeight weight, FontStyle style) const {
    Font* font = fontFor(fontSize, weight, style);
    if (font && font->size() > 0.0f) {
        const float scale = fontSize / font->size(); // font metrics are physical pixels
        return {font->measure(text) * scale, font->lineHeight() * scale};
    }
    // No font: a fixed advance per code point (deterministic for headless tests).
    std::size_t count = 0;
    for (std::size_t i = 0; i < text.size(); ++count) (void)utf8::decode(text, i);
    return {static_cast<float>(count) * fontSize * 0.5f, fontSize * 1.25f};
}

void Document::registerSheetOwner(Widget& e) {
    for (const WidgetHandle& h : m_sheetOwners)
        if (h.get() == &e) return;
    m_sheetOwners.push_back(e.handle());
}

void Document::checkSheetVersions() {
    if (m_theme && m_theme->version() != m_themeSeenVersion) {
        m_themeSeenVersion = m_theme->version();
        m_root.markStyleDirtySubtree();
    }
    std::erase_if(m_sheetOwners, [this](const WidgetHandle& h) { return !h.alive() || h.get()->document() != this; });
    for (const WidgetHandle& h : m_sheetOwners) {
        Widget& owner = *h.get();
        for (Widget::SheetRef& r : owner.m_styleSheets) {
            if (r.seenVersion != r.sheet->version()) {
                r.seenVersion = r.sheet->version();
                owner.markStyleDirtySubtree();
            }
        }
    }
}

std::size_t Document::reloadChangedStyleSheets() {
    std::size_t n = 0;
    for (const WidgetHandle& h : m_sheetOwners)
        if (Widget* owner = h.get())
            for (Widget::SheetRef& r : owner->m_styleSheets)
                if (r.sheet->reloadIfChanged()) ++n;
    return n;
}

void Document::cascade(Widget& e, Style& declared) {
    // Sheets that apply: those on the element and its ancestors, outermost first.
    std::vector<const StyleSheet*> sheets;
    for (const Widget* a = &e; a; a = a->m_parent)
        for (auto it = a->m_styleSheets.rbegin(); it != a->m_styleSheets.rend(); ++it) sheets.push_back(it->sheet.get());
    if (m_theme) sheets.push_back(m_theme.get()); // reversed below: the theme comes first
    std::reverse(sheets.begin(), sheets.end());

    struct Match {
        const StyleRule* rule;
        int specificity;
        std::size_t sheet, order;
    };
    std::vector<Match> matches;
    for (std::size_t si = 0; si < sheets.size(); ++si)
        for (const StyleRule& r : sheets[si]->rules())
            if (r.selector.matches(e)) matches.push_back({&r, r.specificity, si, r.order});
    std::stable_sort(matches.begin(), matches.end(), [](const Match& a, const Match& b) {
        if (a.specificity != b.specificity) return a.specificity < b.specificity;
        if (a.sheet != b.sheet) return a.sheet < b.sheet;
        return a.order < b.order;
    });

    // Custom properties: inherited, then overridden by matching rules (in cascade order).
    std::shared_ptr<const CustomProperties> vars = e.m_parent ? e.m_parent->m_customProperties : nullptr;
    std::shared_ptr<CustomProperties> own; // copied from the parent's only when a rule sets one
    for (const Match& m : matches) {
        if (m.rule->customProperties.empty()) continue;
        if (!own) own = std::make_shared<CustomProperties>(vars ? *vars : CustomProperties{});
        for (const auto& [k, v] : m.rule->customProperties) (*own)[k] = v;
    }
    if (own) vars = own;
    e.m_customProperties = vars;

    for (const Match& m : matches) {
        declared.merge(m.rule->declarations);
        for (const auto& [name, value] : m.rule->deferred) (void)setStyleProperty(declared, name, value, nullptr, vars.get());
    }
    declared.merge(e.m_inlineStyle); // inline style wins
}

void Document::resolveStyles(Widget& e, const ComputedStyle* parent, bool force) {
    bool childrenForced = force || e.m_styleSubtreeDirty;
    if (force || e.m_styleDirty || e.m_styleSubtreeDirty) {
        ++m_stats.stylesResolved;
        const auto oldVars = e.m_customProperties;
        Style declared;
        cascade(e, declared);
        ComputedStyle next = ComputedStyle::resolve(declared, parent);
        if (!(next == e.m_computed)) {
            if (next.layoutDiffers(e.m_computed)) e.markLayoutDirty();
            e.markRepaint();
            e.m_computed = next;
            childrenForced = true; // inherited values may have changed
        }
        if (oldVars != e.m_customProperties && !(oldVars && e.m_customProperties && *oldVars == *e.m_customProperties))
            childrenForced = true; // variables are inherited
        e.m_styleDirty = false;
        e.m_styleSubtreeDirty = false;
    }
    if (childrenForced || e.m_childStyleDirty) {
        for (auto& c : e.m_children) resolveStyles(*c, &e.m_computed, childrenForced);
    }
    e.m_childStyleDirty = false;
}

void Document::updateGlobalRects(Widget& e, Vec2 origin, bool afterLayout) {
    e.m_worldBound = e.m_layout.translate(origin);
    if (afterLayout) e.postLayout(); // may change the children offset
    const Vec2 childOrigin = e.m_worldBound.min - e.m_childrenOffset;
    for (auto& c : e.m_children) updateGlobalRects(*c, childOrigin, afterLayout);
}

} // namespace knit::retained
