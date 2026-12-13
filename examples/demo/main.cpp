// knit_demo: a retained UI built in C++ code, drawn with Knit::opengl in an SDL3 window.
//
//   knit_demo [--scale S] [--ui file.kui] [--focus name] [--scroll px] [--capture out.png] [--frames N]
//
// The structure comes from demo.kui and the look from demo.css (by default the copies in the
// source tree, so editing the style sheet reloads the running demo; problems are printed).
// Each frame: Document::update() restyles/relayouts what changed, Document::paint() rebuilds
// geometry only if something changed, and the renderer draws the DrawData. The window title
// shows what the last frame did.

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include "DemoUi.hpp"
#include "Sdl3Platform.hpp"
#include "knit/Font.hpp"
#include "knit/opengl/Renderer.hpp"
#include "knit/retained/Retained.hpp"

namespace {

using GLenumT = unsigned int;
struct AppGl {
    void (*ClearColor)(float, float, float, float) = nullptr;
    void (*Clear)(unsigned int) = nullptr;
    void (*Viewport)(int, int, int, int) = nullptr;
    void (*PixelStorei)(GLenumT, int) = nullptr;
    void (*ReadPixels)(int, int, int, int, GLenumT, GLenumT, void*) = nullptr;

    bool load() {
        ClearColor = reinterpret_cast<decltype(ClearColor)>(SDL_GL_GetProcAddress("glClearColor"));
        Clear = reinterpret_cast<decltype(Clear)>(SDL_GL_GetProcAddress("glClear"));
        Viewport = reinterpret_cast<decltype(Viewport)>(SDL_GL_GetProcAddress("glViewport"));
        PixelStorei = reinterpret_cast<decltype(PixelStorei)>(SDL_GL_GetProcAddress("glPixelStorei"));
        ReadPixels = reinterpret_cast<decltype(ReadPixels)>(SDL_GL_GetProcAddress("glReadPixels"));
        return ClearColor && Clear && Viewport && PixelStorei && ReadPixels;
    }
};
constexpr GLenumT kColorBufferBit = 0x4000, kRgba = 0x1908, kUnsignedByte = 0x1401, kPackAlignment = 0x0D05;

bool saveScreenshot(const AppGl& gl, int w, int h, const char* path) {
    std::vector<unsigned char> px(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
    gl.PixelStorei(kPackAlignment, 1);
    gl.ReadPixels(0, 0, w, h, kRgba, kUnsignedByte, px.data());
    const std::size_t row = static_cast<std::size_t>(w) * 4;
    for (int y = 0; y < h / 2; ++y)
        std::swap_ranges(px.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y) * row),
                         px.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y + 1) * row),
                         px.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(h - 1 - y) * row));
    SDL_Surface* s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, px.data(), static_cast<int>(row));
    const bool ok = s && SDL_SavePNG(s, path);
    if (!ok) std::fprintf(stderr, "screenshot failed: %s\n", SDL_GetError());
    SDL_DestroySurface(s);
    return ok;
}

/// Fonts by (size, style), created on first use at exactly that size so text stays crisp.
class FontCache {
public:
    FontCache(knit::FontAtlas& atlas, std::filesystem::path dir) : m_atlas(atlas), m_dir(std::move(dir)) {}

    knit::Font* get(float size, knit::retained::FontWeight weight) {
        const bool bold = weight >= knit::retained::FontWeight::SemiBold; // the demo ships Regular and SemiBold
        const auto key = std::make_pair(static_cast<int>(size * 4.0f + 0.5f), bold);
        auto it = m_fonts.find(key);
        if (it != m_fonts.end()) return it->second;
        knit::Font* f = m_atlas.addFontFromFile(m_dir / (bold ? "Inter-SemiBold.ttf" : "Inter-Regular.ttf"), size);
        if (!f) throw std::runtime_error(m_atlas.lastError());
        m_fonts.emplace(key, f);
        return f;
    }

private:
    knit::FontAtlas& m_atlas;
    std::filesystem::path m_dir;
    std::map<std::pair<int, bool>, knit::Font*> m_fonts;
};

} // namespace

int main(int argc, char** argv) {
    float scaleArg = 0.0f;
    const char* capture = nullptr;
    std::filesystem::path uiPath = std::filesystem::path(KNIT_DEMO_DIR) / "demo.kui";
    const char* focusName = nullptr; // focus this element at start (for screenshots)
    float scrollInspector = 0.0f;    // scroll the inspector at start (for screenshots)
    int frames = 3;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--scale" && i + 1 < argc) scaleArg = std::stof(argv[++i]);
        else if (a == "--capture" && i + 1 < argc) capture = argv[++i];
        else if (a == "--ui" && i + 1 < argc) uiPath = argv[++i];
        else if (a == "--focus" && i + 1 < argc) focusName = argv[++i];
        else if (a == "--scroll" && i + 1 < argc) scrollInspector = std::stof(argv[++i]);
        else if (a == "--frames" && i + 1 < argc) frames = std::stoi(argv[++i]);
        else std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
    }

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window* window = SDL_CreateWindow("Knit", 1100, 720,
                                          SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    SDL_GLContext glContext = window ? SDL_GL_CreateContext(window) : nullptr;
    AppGl gl;
    if (!glContext || !gl.load()) {
        std::fprintf(stderr, "window/GL context creation failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_MakeCurrent(window, glContext);
    SDL_GL_SetSwapInterval(1);

    int status = 0;
    try { // the renderer is destroyed at the end of this scope, while the context is current
        knit::opengl::Renderer renderer({.loader = SDL_GL_GetProcAddress});
        knit::sdl3::Platform platform(window);
        const float scale = scaleArg > 0.0f ? scaleArg : std::max(1.0f, SDL_GetWindowDisplayScale(window));

        knit::FontAtlas atlas;
        atlas.setScale(scale);
        FontCache fonts(atlas, std::filesystem::path(SDL_GetBasePath()) / "fonts");

        knit::retained::Document doc;
        doc.setScale(scale);
        doc.setFontAtlas(&atlas);
        doc.setFontResolver([&](float size, knit::retained::FontWeight weight, knit::retained::FontStyle) { return fonts.get(size, weight); });
        for (const auto& d : demo::build(doc, uiPath))
            std::fprintf(stderr, "%s:%d:%d: %s\n", uiPath.filename().string().c_str(), d.line, d.column, d.message.c_str());
        auto printSheetDiagnostics = [&] {
            for (const auto& sheet : doc.root().styleSheets())
                for (const auto& d : sheet->diagnostics())
                    std::fprintf(stderr, "%s:%d:%d: %s\n", sheet->path().string().c_str(), d.line, d.column, d.message.c_str());
        };
        platform.installClipboard(doc);
        std::uint64_t lastReloadCheck = 0;
        bool focusPending = focusName != nullptr;

        bool running = true;
        int frame = 0;
        std::size_t idleFrames = 0;
        while (running) {
            SDL_Event e;
            auto handle = [&](const SDL_Event& ev) {
                if (ev.type == SDL_EVENT_QUIT || ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) running = false;
                platform.processEvent(ev);
            };
            const bool waitForEvents = !capture;
            if (waitForEvents && SDL_WaitEventTimeout(&e, 500)) handle(e); // retained UI: sleep until something happens
            while (SDL_PollEvent(&e)) handle(e);

            // Input → events → callbacks (uses the layout of the previous frame).
            platform.newFrame();
            doc.processInput(platform.input());
            platform.input().clearFrameEvents();
            if (frame == 1 && scrollInspector > 0.0f)
                if (auto* view = doc.root().queryFirst<knit::retained::ScrollView>("#inspector")) view->setScrollOffset(scrollInspector);
            if (focusPending && frame > 0) {
                focusPending = false;
                if (knit::retained::Widget* el = doc.root().find(focusName)) el->focus();
            }

            // Hot reload: check the style sheet twice a second.
            if (const std::uint64_t now = SDL_GetTicks(); now - lastReloadCheck > 500) {
                lastReloadCheck = now;
                if (doc.reloadChangedStyleSheets() > 0) {
                    std::printf("reloaded style sheet\n");
                    printSheetDiagnostics();
                }
            }

            int lw = 0, lh = 0, pw = 0, ph = 0;
            SDL_GetWindowSize(window, &lw, &lh);
            SDL_GetWindowSizeInPixels(window, &pw, &ph);
            // Logical size in document units: physical pixels / our scale.
            doc.update({static_cast<float>(pw) / scale, static_cast<float>(ph) / scale});
            const knit::DrawData& draw = doc.paint();
            const knit::retained::UpdateStats& st = doc.stats();

            if (st.layoutsComputed == 0 && st.widgetsRepainted == 0) ++idleFrames;
            else {
                const std::string title = "Knit  |  last change: " + std::to_string(st.stylesResolved) + " styled, " +
                                          std::to_string(st.layoutsComputed) + " laid out, " + std::to_string(st.widgetsRepainted) +
                                          " painted, " + std::to_string(draw.totalVertices()) + " vertices";
                SDL_SetWindowTitle(window, title.c_str());
                idleFrames = 0;
            }

            gl.Viewport(0, 0, pw, ph);
            gl.ClearColor(0.1f, 0.1f, 0.1f, 1.0f);
            gl.Clear(kColorBufferBit);
            renderer.render(draw);
            platform.applyOutput(doc.output());

            ++frame;
            if (capture && frame >= frames) {
                saveScreenshot(gl, pw, ph, capture);
                std::printf("captured %dx%d to %s (%zu vertices)\n", pw, ph, capture, draw.totalVertices());
                running = false;
            }
            SDL_GL_SwapWindow(window);
        }
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "error: %s\n", ex.what());
        status = 1;
    }
    SDL_GL_DestroyContext(glContext);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return status;
}
