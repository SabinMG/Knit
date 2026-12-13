#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <memory>
#include <string_view>
#include <vector>

#include "knit/DrawList.hpp"
#include "knit/Image.hpp"
#include "knit/Input.hpp"
#include "knit/Math.hpp"
#include "knit/retained/Widget.hpp"

namespace knit {
class Font;
class FontAtlas;
}

namespace knit::retained {

class LayoutEngine;
class StyleSheet;
class ImageSource;
struct PaintCache;

/// What the last Document::update() did: useful to check that idle frames do no work.
struct UpdateStats {
    std::size_t stylesResolved = 0; ///< elements whose computed style was recomputed
    std::size_t layoutsComputed = 0; ///< elements laid out (clean subtrees are skipped)
    std::size_t measures = 0;        ///< measure passes that missed the cache
    std::size_t widgetsRepainted = 0; ///< set by paint(): widgets whose geometry was recorded again
    std::size_t widgetsReused = 0;    ///< set by paint(): widgets whose cached geometry was copied
    std::size_t widgetsCulled = 0;    ///< set by paint(): widgets skipped as outside their clip
};

/// Picks the font for a logical size and style. Return a font created at exactly that size
/// (FontAtlas::addFontFromFile(path, size)) for crisp text; cache them, this is called often.
using FontResolver = std::function<Font*(float size, FontWeight weight, FontStyle style)>;

/// How Image widgets get their pixels onto the GPU: the library never calls the graphics API
/// itself, so the host uploads decoded images for it. With the bundled renderers:
///     doc.setTextureHost({[&](const ImageData& i) { return renderer.createTexture(i.pixels.data(), i.width, i.height); },
///                         [&](TextureId id) { renderer.destroyTexture(id); }});
/// Until a host is set, images take up their space but draw nothing.
struct TextureHost {
    std::function<TextureId(const ImageData&)> create;
    std::function<void(TextureId)> destroy; ///< optional
};

/// The root of a retained UI: owns the element tree and runs the per-frame pipeline.
///     Document doc;
///     doc.setFont(font);
///     doc.root().add<Label>("Hello");
///     doc.update({width, height});   // restyle + relayout what changed
///     doc.processInput(input);       // hover, clicks, keys → events and callbacks
///     renderer.render(doc.paint());   // geometry is rebuilt only when something changed
class Document {
public:
    Document();
    ~Document();
    Document(const Document&) = delete;
    Document& operator=(const Document&) = delete;

    [[nodiscard]] Widget& root() noexcept { return m_root; }
    [[nodiscard]] const Widget& root() const noexcept { return m_root; }

    /// The atlas the fonts live in (needed by paint()). Without one, paint() uses an empty
    /// atlas of its own and draws no text.
    void setFontAtlas(FontAtlas* atlas);
    [[nodiscard]] FontAtlas* fontAtlas() const noexcept { return m_atlas; }
    /// Default font, used when no resolver is set or it returns nullptr. Its metrics are scaled
    /// to each element's font-size for layout, but glyphs are drawn at its own size, so set a
    /// resolver when font sizes vary. Without any font, text is measured with a fixed
    /// approximation, which keeps headless tests deterministic.
    void setFont(Font* font);
    [[nodiscard]] Font* font() const noexcept { return m_font; }
    void setFontResolver(FontResolver resolver);
    /// The font for a logical size and style (resolver, then the default font; may be null).
    [[nodiscard]] Font* fontFor(float size, FontWeight weight = FontWeight::Normal, FontStyle style = FontStyle::Normal) const;
    /// Size of one line of `text` at `fontSize` logical pixels.
    [[nodiscard]] Vec2 measureText(std::string_view text, float fontSize, FontWeight weight = FontWeight::Normal,
                                   FontStyle style = FontStyle::Normal) const;

    /// Logical → physical pixels (DPI scale). Layout is in logical pixels; paint() multiplies
    /// by this. Fonts should be rasterised at the same scale (FontAtlas::setScale).
    void setScale(float scale);
    [[nodiscard]] float scale() const noexcept { return m_scale; }

    /// Resolves styles and lays out the tree for a viewport of `size` (logical pixels).
    /// Work is limited to elements marked dirty since the last call.
    void update(Vec2 size);
    [[nodiscard]] const UpdateStats& stats() const noexcept { return m_stats; }
    // ---- Input and events -------------------------------------------------------------------
    /// Turns one frame of input into events: hover (`:hover`, enter/leave), pointer down/up/
    /// move, clicks, wheel, keys and text. Positions are framebuffer pixels (as drawn), divided
    /// by scale() into document units. Uses the layout of the last update().
    void processInput(const Input& input);
    /// What the host should do after processInput(): cursor, whether the UI wants the mouse or
    /// keyboard, and text input (IME) with the caret rectangle (framebuffer pixels).
    [[nodiscard]] FrameOutput output() const;
    /// Sends `e` to `target`: Capture root → target, then Bubble target → root, with
    /// default actions while bubbling. Disabled targets get nothing.
    void dispatch(Widget& target, Event& e);
    [[nodiscard]] bool dispatching() const noexcept { return m_dispatchDepth > 0; }
    /// The topmost element at a document position that can be hit (or nullptr).
    [[nodiscard]] Widget* pick(Vec2 position);

    [[nodiscard]] Widget* focusedWidget() const noexcept { return m_focus.get(); }
    /// Moves focus (nullptr clears it). Returns false if `e` can't take focus.
    bool setFocus(Widget* e);
    /// Tab / Shift+Tab: the next focusable element in tree order (wraps around).
    void focusNext(bool backward = false);

    /// Sends every pointer event to `e` until releasePointer() (for drags). Released
    /// automatically when all mouse buttons are up.
    void capturePointer(Widget& e);
    void releasePointer() noexcept { m_capture = {}; }
    [[nodiscard]] Widget* pointerCapture() const noexcept { return m_capture.get(); }
    /// The deepest element under the pointer.
    [[nodiscard]] Widget* hoveredWidget() const noexcept;
    [[nodiscard]] Vec2 pointerPosition() const noexcept { return m_pointer; }
    [[nodiscard]] const Modifiers& modifiers() const noexcept { return m_modifiers; }

    /// Clipboard for text fields (the host routes it to the OS; by default it's internal).
    void setClipboardHandlers(std::function<std::string()> get, std::function<void(std::string_view)> set);
    [[nodiscard]] std::string clipboardText() const;
    void setClipboardText(std::string_view text);

    // ---- Theme --------------------------------------------------------------------------------
    /// The theme sheet: applied before every other sheet, so any sheet can override it. The
    /// default gives the built-in controls (Button, Toggle, Slider, TextField) their look.
    /// Pass nullptr to style everything yourself.
    void setTheme(std::shared_ptr<StyleSheet> theme);
    [[nodiscard]] const std::shared_ptr<StyleSheet>& theme() const noexcept { return m_theme; }
    /// The built-in dark theme (shared, parsed once).
    [[nodiscard]] static std::shared_ptr<StyleSheet> defaultTheme();

    /// Re-reads every attached style sheet file that changed on disk (hot reload); the next
    /// update() restyles what they apply to. Returns how many reloaded. Cheap enough to call a
    /// few times a second.
    std::size_t reloadChangedStyleSheets();

    /// Draws the tree (call after update()). Geometry is rebuilt only when something changed
    /// since the last call; otherwise the previous DrawData is returned as is.
    const DrawData& paint();
    /// Forces the next paint() to rebuild (e.g. after the font atlas was rebuilt).
    /// Forces every widget to be repainted on the next paint() (cached geometry is dropped).
    void invalidatePaint() noexcept {
        m_needsRepaint = true;
        ++m_paintEpoch;
    }

    // ---- Images ---------------------------------------------------------------------------------
    /// Sets how images are uploaded (see TextureHost). Textures made by the previous host are
    /// destroyed with it and images are uploaded again through the new one, so call
    /// setTextureHost({}) before destroying the renderer if the document outlives it.
    void setTextureHost(TextureHost host);
    [[nodiscard]] bool hasTextureHost() const noexcept { return static_cast<bool>(m_textureHost.create); }
    /// The image file at `path`, decoded once and shared by every widget that shows it (a
    /// failed load is cached too; see ImageSource::error()).
    [[nodiscard]] std::shared_ptr<ImageSource> image(const std::filesystem::path& path);
    /// Forgets cached image files no widget uses any more (their textures are destroyed on the
    /// next paint()). Returns how many were dropped.
    std::size_t releaseUnusedImages();
    /// The texture to draw `source` with, uploading it first if needed; nullopt when there is
    /// no texture host or the image is empty. Used by Image::paintContent().
    [[nodiscard]] std::optional<TextureId> textureFor(const std::shared_ptr<ImageSource>& source);

    /// Replaces the layout engine: makeFlexLayoutEngine() (built in), makeYogaLayoutEngine()
    /// (Knit::yoga) or your own. Engines' per-element state is dropped and the whole tree is laid
    /// out again on the next update(). nullptr restores the default engine.
    void setLayoutEngine(std::unique_ptr<LayoutEngine> engine);
    /// Makes the engine that documents created afterwards start with (and that
    /// setLayoutEngine(nullptr) restores). The built-in flexbox engine unless changed; an empty
    /// function restores that. Set it at startup, before making documents:
    ///     Document::setDefaultLayoutEngine([] { return makeYogaLayoutEngine(); });
    static void setDefaultLayoutEngine(std::function<std::unique_ptr<LayoutEngine>()> factory);
    /// An engine made by the current default (see setDefaultLayoutEngine).
    [[nodiscard]] static std::unique_ptr<LayoutEngine> makeDefaultLayoutEngine();
    [[nodiscard]] LayoutEngine& layoutEngine() noexcept { return *m_layoutEngine; }
    [[nodiscard]] Vec2 size() const noexcept { return m_size; }

private:
    friend class Widget;
    void resolveStyles(Widget& e, const ComputedStyle* parent, bool force);
    void cascade(Widget& e, Style& declared);
    void registerSheetOwner(Widget& e);
    void checkSheetVersions();
    static void updateGlobalRects(Widget& e, Vec2 origin, bool afterLayout);
    void paintWidget(Widget& e, float parentAlpha);
    void recordOwnGeometry(Widget& e, const ComputedStyle& s, const Rect& box, float alpha);
    void appendCached(const PaintCache& c, Vec2 offset);
    void deferDestroy(std::unique_ptr<Widget> e);
    void forgetWidget(Widget& e, bool keepHover = false);
    void updateHover(Vec2 position);
    void pointerButton(const MouseButtonEvent& b);
    void flushDestroyed();
    void destroyReleasedTextures();

    std::unique_ptr<LayoutEngine> m_layoutEngine;
    Widget m_root;
    FontAtlas* m_atlas = nullptr;
    std::unique_ptr<FontAtlas> m_ownAtlas;
    Font* m_font = nullptr;
    FontResolver m_fontResolver;
    float m_scale = 1.0f;
    Vec2 m_size{-1.0f, -1.0f};
    UpdateStats m_stats;
    bool m_needsRepaint = true;
    bool m_globalRectsDirty = false;
    std::uint64_t m_paintEpoch = 1; ///< bumped when every cached geometry must be re-recorded
    DrawList m_scratch;             ///< records one widget before it is cached
    std::vector<WidgetHandle> m_sheetOwners;
    std::shared_ptr<StyleSheet> m_theme;
    std::uint64_t m_themeSeenVersion = 0;

    // Input state.
    int m_dispatchDepth = 0;
    std::vector<std::unique_ptr<Widget>> m_destroyLater;
    WidgetHandle m_focus, m_capture, m_pressed;
    std::vector<WidgetHandle> m_hoverChain;  ///< root → deepest hovered
    std::vector<WidgetHandle> m_activeChain; ///< elements made :active by the current press
    Vec2 m_pointer{-1e9f, -1e9f};
    bool m_pointerKnown = false;
    Modifiers m_modifiers;
    std::function<std::string()> m_clipboardGet;
    std::function<void(std::string_view)> m_clipboardSet;
    std::string m_clipboard;
    std::uint64_t m_paintedAtlasVersion = 0;

    // Images.
    TextureHost m_textureHost;
    std::uint64_t m_textureGeneration = 1; ///< bumped with each new host: older uploads are stale
    std::map<std::string, std::shared_ptr<ImageSource>, std::less<>> m_images; ///< by normalised path
    struct Upload {
        std::weak_ptr<ImageSource> source;
        TextureId texture = 0;
    };
    std::vector<Upload> m_uploads; ///< textures this document made, destroyed when their source goes
    DrawList m_drawList;
    DrawData m_drawData;
};

} // namespace knit::retained
