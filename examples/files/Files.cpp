#include "Files.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>

#include "knit/Font.hpp"

namespace files {

using namespace knit::retained;
using knit::Color;
using knit::Rect;
using knit::Vec2;

// ---- File model ---------------------------------------------------------------------------------

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string extensionOf(const fs::path& p) {
    std::string e = lower(p.extension().string());
    if (!e.empty() && e[0] == '.') e.erase(0, 1);
    return e;
}

bool startsWith(const fs::path& path, const fs::path& prefix) {
    auto [a, b] = std::mismatch(prefix.begin(), prefix.end(), path.begin(), path.end());
    return a == prefix.end();
}

/// Without a trailing separator ("/home/me/" → "/home/me"), absolute.
fs::path normalised(const fs::path& p) {
    std::error_code ec;
    fs::path out = fs::absolute(p, ec).lexically_normal();
    if (out.has_relative_path() && !out.has_filename()) out = out.parent_path();
    return out;
}

bool hasSubfolder(const fs::path& folder, bool includeHidden) {
    std::error_code ec;
    int looked = 0;
    for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        if (++looked > 400) return true; // big folder: assume yes rather than read it all
        const std::string name = it->path().filename().string();
        if (!includeHidden && name.starts_with('.')) continue;
        std::error_code e2;
        if (it->is_directory(e2)) return true;
    }
    return false;
}

constexpr std::uint64_t kPlaceholder = ~0ull;
constexpr std::uintmax_t kMaxDecode = 64ull << 20;

} // namespace

Kind kindOf(const fs::path& path, bool isFolder) {
    if (isFolder) return Kind::Folder;
    static const std::map<std::string, Kind, std::less<>> kinds{
        {"png", Kind::Image}, {"jpg", Kind::Image}, {"jpeg", Kind::Image}, {"gif", Kind::Image}, {"bmp", Kind::Image},
        {"tga", Kind::Image}, {"webp", Kind::Image}, {"svg", Kind::Image}, {"psd", Kind::Image}, {"hdr", Kind::Image},
        {"exr", Kind::Image}, {"ktx2", Kind::Image}, {"dds", Kind::Image},
        {"cpp", Kind::Code}, {"hpp", Kind::Code}, {"c", Kind::Code}, {"h", Kind::Code}, {"cc", Kind::Code},
        {"inl", Kind::Code}, {"py", Kind::Code}, {"js", Kind::Code}, {"ts", Kind::Code}, {"rs", Kind::Code},
        {"go", Kind::Code}, {"java", Kind::Code}, {"cs", Kind::Code}, {"sh", Kind::Code}, {"glsl", Kind::Code},
        {"hlsl", Kind::Code}, {"vert", Kind::Code}, {"frag", Kind::Code}, {"comp", Kind::Code}, {"lua", Kind::Code},
        {"cmake", Kind::Code},
        {"txt", Kind::Text}, {"md", Kind::Text}, {"json", Kind::Text}, {"xml", Kind::Text}, {"yml", Kind::Text},
        {"yaml", Kind::Text}, {"toml", Kind::Text}, {"ini", Kind::Text}, {"css", Kind::Text}, {"kui", Kind::Text},
        {"html", Kind::Text}, {"csv", Kind::Text}, {"log", Kind::Text}, {"cfg", Kind::Text},
        {"zip", Kind::Archive}, {"tar", Kind::Archive}, {"gz", Kind::Archive}, {"xz", Kind::Archive},
        {"7z", Kind::Archive}, {"rar", Kind::Archive}, {"zst", Kind::Archive}, {"bz2", Kind::Archive},
        {"mp3", Kind::Audio}, {"wav", Kind::Audio}, {"ogg", Kind::Audio}, {"flac", Kind::Audio},
        {"mp4", Kind::Video}, {"mkv", Kind::Video}, {"mov", Kind::Video}, {"webm", Kind::Video}, {"avi", Kind::Video},
        {"pdf", Kind::Document}, {"doc", Kind::Document}, {"docx", Kind::Document}, {"odt", Kind::Document},
        {"xlsx", Kind::Document}, {"pptx", Kind::Document},
    };
    const std::string name = path.filename().string();
    if (name == "CMakeLists.txt" || name == "Makefile" || name == "Dockerfile") return Kind::Code;
    if (name == "LICENSE" || name == "README") return Kind::Text;
    const std::string ext = extensionOf(path);
    if (auto it = kinds.find(ext); it != kinds.end()) return it->second;
    return Kind::Other;
}

const char* kindName(Kind kind) {
    switch (kind) {
    case Kind::Folder: return "Folder";
    case Kind::Image: return "Image";
    case Kind::Code: return "Source code";
    case Kind::Text: return "Text";
    case Kind::Archive: return "Archive";
    case Kind::Audio: return "Audio";
    case Kind::Video: return "Video";
    case Kind::Document: return "Document";
    case Kind::Other: break;
    }
    return "File";
}

std::vector<Entry> listFolder(const fs::path& folder, bool includeHidden, std::string* error) {
    std::vector<Entry> out;
    std::error_code ec;
    fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec);
    if (ec) {
        if (error) *error = ec.message();
        return out;
    }
    for (fs::directory_iterator end; it != end; it.increment(ec)) {
        if (ec) break;
        Entry e;
        e.path = it->path();
        e.name = e.path.filename().string();
        e.key = lower(e.name);
        e.hidden = e.name.starts_with('.');
        if (e.hidden && !includeHidden) continue;
        std::error_code e2;
        e.folder = it->is_directory(e2);
        e.kind = kindOf(e.path, e.folder);
        if (!e.folder) {
            const auto size = it->file_size(e2);
            e.size = e2 ? 0 : size;
        }
        const auto time = it->last_write_time(e2);
        if (!e2) e.modified = std::chrono::system_clock::to_time_t(std::chrono::clock_cast<std::chrono::system_clock>(time));
        out.push_back(std::move(e));
    }
    return out;
}

void sortEntries(std::vector<Entry>& entries, SortKey key, bool ascending) {
    for (Entry& e : entries)
        if (e.key.empty() && !e.name.empty()) e.key = lower(e.name); // entries not made by listFolder
    std::stable_sort(entries.begin(), entries.end(), [&](const Entry& a, const Entry& b) {
        if (a.folder != b.folder) return a.folder; // folders first, whatever the order
        auto byName = [&] { return a.key != b.key ? a.key < b.key : a.name < b.name; };
        auto less = [&](auto x, auto y) { return x != y ? (ascending ? x < y : x > y) : (ascending ? byName() : !byName()); };
        switch (key) {
        case SortKey::Kind: return less(std::string_view(kindName(a.kind)), std::string_view(kindName(b.kind)));
        case SortKey::Size: return less(a.size, b.size);
        case SortKey::Modified: return less(a.modified, b.modified);
        case SortKey::Name: break;
        }
        return ascending ? byName() : !byName();
    });
}

bool matchesFilter(const Entry& entry, std::string_view filter) {
    if (filter.empty()) return true;
    const std::string f = lower(filter);
    return (entry.key.empty() ? lower(entry.name) : entry.key).find(f) != std::string::npos;
}

std::string formatSize(std::uintmax_t bytes) {
    if (bytes < 1024) return std::format("{} B", bytes);
    static constexpr std::array<const char*, 4> kUnits{"KB", "MB", "GB", "TB"};
    double v = static_cast<double>(bytes) / 1024.0;
    std::size_t u = 0;
    while (v >= 1024.0 && u + 1 < kUnits.size()) {
        v /= 1024.0;
        ++u;
    }
    return v < 10.0 ? std::format("{:.1f} {}", v, kUnits[u]) : std::format("{:.0f} {}", v, kUnits[u]);
}

std::string formatTime(std::time_t time) {
    if (time == 0) return "";
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &time);
#else
    localtime_r(&time, &tm);
#endif
    return std::format("{:04}-{:02}-{:02} {:02}:{:02}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
}

knit::ImageData shrink(const knit::ImageData& image, int max) {
    if (image.width <= max && image.height <= max) return image;
    const float scale = static_cast<float>(max) / static_cast<float>(std::max(image.width, image.height));
    knit::ImageData out;
    out.width = std::max(1, static_cast<int>(std::lround(static_cast<float>(image.width) * scale)));
    out.height = std::max(1, static_cast<int>(std::lround(static_cast<float>(image.height) * scale)));
    out.pixels.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4);
    // Box filter: each output pixel averages the source pixels it covers.
    for (int y = 0; y < out.height; ++y) {
        const int y0 = y * image.height / out.height, y1 = std::max(y0 + 1, (y + 1) * image.height / out.height);
        for (int x = 0; x < out.width; ++x) {
            const int x0 = x * image.width / out.width, x1 = std::max(x0 + 1, (x + 1) * image.width / out.width);
            std::array<std::uint32_t, 4> sum{};
            for (int sy = y0; sy < y1; ++sy)
                for (int sx = x0; sx < x1; ++sx) {
                    const std::uint8_t* p = &image.pixels[(static_cast<std::size_t>(sy) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(sx)) * 4];
                    for (int c = 0; c < 4; ++c) sum[static_cast<std::size_t>(c)] += p[c];
                }
            const auto n = static_cast<std::uint32_t>((y1 - y0) * (x1 - x0));
            std::uint8_t* d = &out.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(out.width) + static_cast<std::size_t>(x)) * 4];
            for (int c = 0; c < 4; ++c) d[c] = static_cast<std::uint8_t>(sum[static_cast<std::size_t>(c)] / n);
        }
    }
    return out;
}

// ---- FileIcon -----------------------------------------------------------------------------------

namespace {

Color kindColor(Kind kind) {
    switch (kind) {
    case Kind::Folder: return Color::hex(0xe8b04a);
    case Kind::Image: return Color::hex(0x9b6bf2);
    case Kind::Code: return Color::hex(0x4a8fe2);
    case Kind::Text: return Color::hex(0x8a93a3);
    case Kind::Archive: return Color::hex(0xc08a46);
    case Kind::Audio: return Color::hex(0xe0567d);
    case Kind::Video: return Color::hex(0xe0773a);
    case Kind::Document: return Color::hex(0xd94a4a);
    case Kind::Other: break;
    }
    return Color::hex(0x687080);
}

Color lighter(Color c, float t) {
    auto f = [t](std::uint8_t v) { return static_cast<std::uint8_t>(std::lround(v + (255.0f - v) * t)); };
    return {f(c.r), f(c.g), f(c.b), c.a};
}

Color darker(Color c, float t) {
    auto f = [t](std::uint8_t v) { return static_cast<std::uint8_t>(std::lround(v * (1.0f - t))); };
    return {f(c.r), f(c.g), f(c.b), c.a};
}

} // namespace

FileIcon& FileIcon::set(Kind kind, std::string extension) {
    for (char& c : extension) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (extension.size() > 4) extension.resize(4);
    if (kind != m_kind || extension != m_extension) {
        m_kind = kind;
        m_extension = std::move(extension);
        markRepaint();
    }
    return *this;
}

void FileIcon::paintContent(PaintContext& ctx) {
    const Rect& box = ctx.contentBox;
    const float s = std::min(box.width(), box.height());
    if (s <= 0.0f) return;
    const Vec2 o{box.min.x + (box.width() - s) * 0.5f, box.min.y + (box.height() - s) * 0.5f};
    const Color base = kindColor(m_kind);
    auto r = [&](float x, float y, float w, float h) { return Rect::xywh(o.x + x * s, o.y + y * s, w * s, h * s); };

    if (m_kind == Kind::Folder) {
        // Tab, back, then the lighter front flap.
        ctx.list.rectFilled(r(0.04f, 0.14f, 0.42f, 0.2f), darker(base, 0.18f), s * 0.06f);
        ctx.list.rectFilled(r(0.04f, 0.22f, 0.92f, 0.64f), darker(base, 0.18f), s * 0.07f);
        ctx.list.rectFilled(r(0.04f, 0.33f, 0.92f, 0.53f), base, s * 0.07f);
        return;
    }
    // A page with a folded top-right corner; the extension on a darker band for larger icons.
    const float w = 0.72f, h = 0.9f, x = (1.0f - w) * 0.5f, y = 0.05f, fold = 0.24f;
    const float round = s * 0.06f;
    ctx.list.rectFilled(r(x, y + fold, w, h - fold), base, round, knit::CornerBottom);
    ctx.list.rectFilled(r(x, y, w - fold, fold), base, round, knit::CornerTopLeft);
    ctx.list.rectFilled(r(x + w - fold, y, fold, fold), lighter(base, 0.45f), round, knit::CornerBottomLeft);
    if (m_extension.empty() || s < ctx.px(40.0f)) return;
    knit::Font* font = ctx.font(computedStyle());
    if (!font) return;
    const float tw = font->measure(m_extension);
    const Rect band = r(x, y + h * 0.58f, w, h * 0.24f);
    ctx.list.rectFilled(band, darker(base, 0.22f));
    ctx.list.text(*font, {band.center().x - tw * 0.5f, band.center().y - font->lineHeight() * 0.5f}, {255, 255, 255, 235},
                  m_extension);
}

void registerWidgets() {
    auto& registry = WidgetRegistry::global();
    if (registry.find("FileIcon") == nullptr) registry.add<FileIcon>("FileIcon");
}

// ---- FileBrowser: setup -------------------------------------------------------------------------

FileBrowser::FileBrowser(Document& doc, const fs::path& uiDir, std::vector<Root> roots, const fs::path& start)
    : m_doc(doc), m_roots(std::move(roots)) {
    registerWidgets();
    for (Root& r : m_roots) r.path = normalised(r.path);
    const auto ui = Template::fromFile(uiDir / "files.kui");
    m_problems = ui->diagnostics();
    for (const Diagnostic& d : ui->instantiate(doc.root())) m_problems.push_back(d);
    for (const auto& sheet : doc.root().styleSheets())
        for (const Diagnostic& d : sheet->diagnostics()) m_problems.push_back({d.line, d.column, sheet->path().filename().string() + ": " + d.message});

    Widget& root = doc.root();
    m_tree = root.find<TreeView>("folders");
    m_view = root.find<VirtualList>("view");
    m_header = root.find("list-header");
    m_crumbs = root.find("crumbs");
    m_menu = root.find("menu");
    m_dialog = root.find("dialog");
    m_dialogField = root.find<TextField>("dialog-field");
    m_search = root.find<TextField>("search");
    if (!m_tree || !m_view || !m_header || !m_crumbs || !m_menu || !m_dialog || !m_dialogField || !m_search) {
        m_problems.push_back({0, 0, "files.kui is missing a named widget the browser needs"});
        return;
    }
    m_ok = true;
    wire();
    for (const Root& r : m_roots) addTreeFolder(nullptr, r.path, r.label);
    if (!go(start, false) && !m_roots.empty()) go(m_roots.front().path, false);
}

FileBrowser::~FileBrowser() = default;

void FileBrowser::wire() {
    Widget& root = m_doc.root();
    auto button = [&](const char* name, auto fn) {
        if (auto* b = root.find<Button>(name)) b->onClick(fn);
    };
    button("back", [this] { back(); });
    button("forward", [this] { forward(); });
    button("up", [this] { up(); });
    button("reload", [this] { refresh(); });
    button("view-grid", [this] { setViewMode(ViewMode::Grid); });
    button("view-list", [this] { setViewMode(ViewMode::List); });
    auto sortBy = [this](SortKey key) {
        return [this, key] { setSort(key, m_sortKey == key ? !m_ascending : key != SortKey::Modified && key != SortKey::Size); };
    };
    button("sort-name", sortBy(SortKey::Name));
    button("sort-kind", sortBy(SortKey::Kind));
    button("sort-size", sortBy(SortKey::Size));
    button("sort-modified", sortBy(SortKey::Modified));
    if (auto* t = root.find<Toggle>("show-hidden")) t->onChange([this](bool on) { setShowHidden(on); });
    m_search->onChange([this](const std::string& text) { setFilter(text); });
    m_search->on<KeyDownEvent>([this](KeyDownEvent& k) { // Down/Enter go to the results, Escape clears
        if (k.key == knit::Key::Down || k.key == knit::Key::Enter) {
            m_view->focus();
            if (m_selected.empty() && !m_shown.empty()) select(0);
            k.stopPropagation();
        } else if (k.key == knit::Key::Escape) {
            m_search->setValue("");
            m_view->focus();
            k.stopPropagation();
        }
    });

    // Folder tree: lazily filled; choosing a folder opens it.
    m_tree->onExpand([this](TreeItem& item, bool expanded) {
        if (expanded) fillTreeItem(item);
    });
    m_tree->onSelectionChange([this] {
        if (m_syncingTree) return;
        const auto sel = m_tree->selectedItems();
        if (sel.size() == 1 && sel.front()->data() < m_treePaths.size()) navigate(m_treePaths[sel.front()->data()]);
    });

    // The view: keys, and clicks beside the items.
    m_view->setFocusable(true);
    m_view->on<KeyDownEvent>([this](KeyDownEvent& k) {
        using knit::Key;
        const bool grid = m_mode == ViewMode::Grid;
        const int row = grid ? static_cast<int>(m_view->columns()) : 1;
        const bool shift = k.modifiers.shift;
        switch (k.key) {
        case Key::Left:
            if (k.modifiers.alt) back();
            else if (grid) moveSelection(-1, shift);
            break;
        case Key::Right:
            if (k.modifiers.alt) forward();
            else if (grid) moveSelection(1, shift);
            break;
        case Key::Up:
            if (k.modifiers.alt) up();
            else moveSelection(-row, shift);
            break;
        case Key::Down: moveSelection(row, shift); break;
        case Key::PageUp: moveSelection(-row * 6, shift); break;
        case Key::PageDown: moveSelection(row * 6, shift); break;
        case Key::Home: moveSelection(-static_cast<int>(m_shown.size()), shift); break;
        case Key::End: moveSelection(static_cast<int>(m_shown.size()), shift); break;
        case Key::Enter:
            if (m_cursor) open(*m_cursor);
            break;
        case Key::Backspace: up(); break;
        case Key::Escape: clearSelection(); break;
        case Key::A:
            if (!k.modifiers.shortcut) return;
            m_selected.clear();
            for (std::size_t i = 0; i < m_shown.size(); ++i) m_selected.push_back(i);
            updateSelectionClasses();
            updateDetails();
            updateStatus();
            break;
        default: return;
        }
        k.stopPropagation();
    });
    m_view->on<PointerDownEvent>([this](PointerDownEvent& e) {
        const Widget* t = e.target;
        const bool empty = t == m_view || t == &m_view->contentContainer() || t == m_view->contentContainer().parent();
        if (!empty) return;
        m_view->focus();
        if (e.button == knit::MouseButton::Right) openMenu(std::nullopt, e.position);
        else clearSelection();
    });

    // Menu: any press outside closes it (capture phase, so it sees presses before the widgets
    // do); Escape too. A popup is just a widget placed last in the root.
    root.on<PointerDownEvent>([this](PointerDownEvent& e) {
        if (!menuOpen()) return;
        for (const Widget* w = e.target; w; w = w->parent())
            if (w == m_menu) return;
        closeMenu();
    }, Phase::Capture);
    m_menu->setFocusable(true);
    m_menu->on<KeyDownEvent>([this](KeyDownEvent& k) {
        if (k.key == knit::Key::Escape) {
            closeMenu();
            k.stopPropagation();
        }
    });

    // Dialog: modal (its backdrop covers the window), Enter commits, Escape cancels.
    m_dialogField->onSubmit([this](const std::string&) { commitDialog(); });
    m_dialog->on<KeyDownEvent>([this](KeyDownEvent& k) {
        if (k.key == knit::Key::Escape) {
            cancelDialog();
            k.stopPropagation();
        }
    }, Phase::Capture);
    button("dialog-ok", [this] { commitDialog(); });
    button("dialog-cancel", [this] { cancelDialog(); });
}

// ---- Navigation ---------------------------------------------------------------------------------

bool FileBrowser::go(const fs::path& target, bool record) {
    const fs::path folder = normalised(target);
    std::error_code ec;
    if (!fs::is_directory(folder, ec)) {
        message("Not a folder: " + folder.string());
        return false;
    }
    fs::directory_iterator probe(folder, ec);
    if (ec) {
        message("Can't open " + folder.filename().string() + ": " + ec.message());
        return false;
    }
    if (record && !m_folder.empty() && folder != m_folder) {
        m_backStack.push_back(m_folder);
        m_forwardStack.clear();
    }
    const fs::path previous = m_folder;
    m_folder = folder;
    m_selected.clear();
    m_anchor.reset();
    m_cursor.reset();
    if (!m_filter.empty()) {
        m_filter.clear();
        m_search->setValue("", false);
    }
    message("");
    load();
    // Coming up out of a folder: select the one we came from.
    if (!previous.empty() && previous.parent_path() == m_folder) selectName(previous.filename().string());
    updateCrumbs();
    revealInTree();
    updateToolbar();
    m_view->setScrollOffset(0.0f);
    return true;
}

bool FileBrowser::navigate(const fs::path& folder) { return m_ok && go(folder, true); }

bool FileBrowser::back() {
    if (!m_ok || m_backStack.empty()) return false;
    const fs::path to = m_backStack.back();
    m_backStack.pop_back();
    m_forwardStack.push_back(m_folder);
    if (!go(to, false)) {
        m_forwardStack.pop_back();
        return false;
    }
    updateToolbar();
    return true;
}

bool FileBrowser::forward() {
    if (!m_ok || m_forwardStack.empty()) return false;
    const fs::path to = m_forwardStack.back();
    m_forwardStack.pop_back();
    m_backStack.push_back(m_folder);
    if (!go(to, false)) {
        m_backStack.pop_back();
        return false;
    }
    updateToolbar();
    return true;
}

bool FileBrowser::up() {
    if (!m_ok) return false;
    const fs::path parent = m_folder.parent_path();
    if (parent.empty() || parent == m_folder) return false;
    return navigate(parent);
}

void FileBrowser::refresh() {
    if (!m_ok) return;
    load();
    // The tree may have changed too: re-read the open folders' children next time they open.
    message("Reloaded");
}

void FileBrowser::load() {
    std::string error;
    std::vector<Entry> all = listFolder(m_folder, true, &error);
    m_hiddenCount = static_cast<std::size_t>(std::count_if(all.begin(), all.end(), [](const Entry& e) { return e.hidden; }));
    if (!m_showHidden) std::erase_if(all, [](const Entry& e) { return e.hidden; });
    m_all = std::move(all);
    if (!error.empty()) message(error);
    rebuild();
}

// ---- View ---------------------------------------------------------------------------------------

void FileBrowser::setViewMode(ViewMode mode) {
    if (!m_ok || mode == m_mode) return;
    m_mode = mode;
    // Same data, other item widgets: no re-filtering or re-sorting.
    configureView();
    m_view->setItemCount(m_shown.size());
    m_header->toggleClass("hidden", m_mode != ViewMode::List);
    updateToolbar();
    scrollToSelection();
}

void FileBrowser::setSort(SortKey key, bool ascending) {
    if (!m_ok) return;
    m_sortKey = key;
    m_ascending = ascending;
    rebuild();
    updateToolbar();
}

void FileBrowser::setFilter(std::string filter) {
    if (!m_ok) return;
    if (filter == m_filter) return;
    m_filter = std::move(filter);
    if (m_search->value() != m_filter) m_search->setValue(m_filter, false);
    rebuild();
}

void FileBrowser::setShowHidden(bool show) {
    if (!m_ok) return;
    if (show == m_showHidden) return;
    m_showHidden = show;
    if (auto* t = m_doc.root().find<Toggle>("show-hidden"); t && t->value() != show) t->setValue(show, false);
    load();
}

void FileBrowser::rebuild() {
    // Keep the selection by name across re-sorting and filtering.
    std::vector<std::string> selectedNames;
    for (std::size_t i : m_selected) selectedNames.push_back(m_shown[i].name);
    const std::string cursorName = m_cursor && *m_cursor < m_shown.size() ? m_shown[*m_cursor].name : std::string();

    m_shown.clear();
    for (const Entry& e : m_all)
        if (matchesFilter(e, m_filter)) m_shown.push_back(e);
    sortEntries(m_shown, m_sortKey, m_ascending);

    m_selected.clear();
    m_cursor.reset();
    m_anchor.reset();
    for (std::size_t i = 0; i < m_shown.size(); ++i) {
        if (std::find(selectedNames.begin(), selectedNames.end(), m_shown[i].name) != selectedNames.end()) m_selected.push_back(i);
        if (m_shown[i].name == cursorName) m_cursor = m_anchor = i;
    }

    configureView();
    m_view->setItemCount(m_shown.size()); // binds what is in view; the rest exists only as data
    if (auto* note = m_doc.root().find<Label>("empty-note")) {
        note->setText(m_all.empty() ? "This folder is empty" : "Nothing matches \"" + m_filter + "\"");
        note->toggleClass("hidden", !m_shown.empty());
    }
    m_header->toggleClass("hidden", m_mode != ViewMode::List);
    updateDetails();
    updateStatus();
}

void FileBrowser::configureView() {
    // One VirtualList shows both modes: only the items in view are widgets, reused while
    // scrolling. Sizes match files.css (.file-tile, .file-row).
    const bool grid = m_mode == ViewMode::Grid;
    if (m_viewConfigured && m_configuredGrid == grid) return;
    m_viewConfigured = true;
    m_configuredGrid = grid;
    m_view->toggleClass("view--grid", grid);
    m_view->toggleClass("view--list", !grid);
    if (grid) m_view->setItemWidth(112).setItemHeight(134).setGap(8);
    else m_view->setItemWidth(0).setItemHeight(26).setGap(0);
    m_view->setItems([this, grid] { return makeItem(grid); },
                     [this](Widget& w, std::size_t i) { bindItem(w, i); });
}

std::unique_ptr<Widget> FileBrowser::makeItem(bool grid) {
    auto item = std::make_unique<Widget>();
    if (grid) {
        item->addClass("file-tile");
        auto& art = item->add<Widget>().addClass("file-tile__art");
        art.add<FileIcon>().addClass("file-icon").addClass("file-icon--large");
        art.add<Image>().addClass("file-thumb").addClass("hidden");
        item->add<Label>().addClass("file-tile__name");
    } else {
        item->addClass("file-row");
        item->add<FileIcon>().addClass("file-icon").addClass("file-icon--small");
        item->add<Label>().addClass("col-name");
        item->add<Label>().addClass("col-kind");
        item->add<Label>().addClass("col-size");
        item->add<Label>().addClass("col-modified");
    }
    // The widget shows different entries over time: ask the list which one it is now.
    Widget* self = item.get();
    item->on<PointerDownEvent>([this, self](PointerDownEvent& e) {
        e.stopPropagation();
        const auto index = m_view->indexOf(*self);
        if (!index) return;
        m_view->focus();
        if (e.button == knit::MouseButton::Right) {
            if (std::find(m_selected.begin(), m_selected.end(), *index) == m_selected.end()) select(*index);
            openMenu(*index, e.position);
            return;
        }
        if (e.button != knit::MouseButton::Left) return;
        if (e.clickCount >= 2) {
            open(*index);
            return;
        }
        select(*index, e.modifiers.shift ? Select::Range : e.modifiers.shortcut ? Select::Toggle : Select::Replace);
    });
    return item;
}

void FileBrowser::bindItem(Widget& w, std::size_t i) {
    const Entry& e = m_shown[i];
    w.toggleClass("selected", std::find(m_selected.begin(), m_selected.end(), i) != m_selected.end());
    w.toggleClass("cursor", m_cursor == i);
    w.toggleClass("is-hidden", e.hidden);
    if (w.hasClass("file-tile")) {
        Widget& art = w.child(0);
        auto& icon = static_cast<FileIcon&>(art.child(0));
        auto& thumb = static_cast<Image&>(art.child(1));
        icon.set(e.kind, extensionOf(e.path));
        static_cast<Label&>(w.child(1)).setText(e.name);
        const auto it = m_thumbs.find(e.path.string());
        const bool hasThumb = it != m_thumbs.end() && it->second;
        if (hasThumb) thumb.setSource(it->second);
        else thumb.clear();
        thumb.toggleClass("hidden", !hasThumb);
        icon.toggleClass("hidden", hasThumb);
    } else {
        static_cast<FileIcon&>(w.child(0)).set(e.kind, extensionOf(e.path));
        static_cast<Label&>(w.child(1)).setText(e.name);
        static_cast<Label&>(w.child(2)).setText(kindName(e.kind));
        static_cast<Label&>(w.child(3)).setText(e.folder ? "" : formatSize(e.size));
        static_cast<Label&>(w.child(4)).setText(formatTime(e.modified));
    }
}

bool FileBrowser::afterLayout() {
    if (!m_ok) return false;
    bool again = false;
    // A popup that was just shown can take focus now that its style says it is visible.
    if (Widget* w = m_pendingFocus.get()) {
        m_pendingFocus = {};
        w->focus();
        if (w == m_dialogField) { // focusing puts the caret at the end: select the name part again
            m_dialogField->setCaret(0);
            m_dialogField->setCaret(m_dialogSelectEnd, true);
        }
        again = true;
    }
    if (m_scrollPending) {
        m_scrollPending = false;
        scrollToSelection();
        again = true;
    }
    // Thumbnails of the pictures in view: decode one per frame, so the UI stays responsive.
    // Decoded once per path (a shared ImageSource: one texture, whichever widget shows it).
    m_thumbsPending = false;
    if (m_mode != ViewMode::Grid) return again;
    std::optional<std::size_t> todo;
    std::size_t waiting = 0;
    m_view->forEachItem([&](Widget& w, std::size_t i) {
        const Entry& e = m_shown[i];
        if (e.kind != Kind::Image || e.size == 0 || e.size > kMaxDecode || m_thumbs.contains(e.path.string())) return;
        const Rect r = w.globalRect(), view = m_view->globalRect();
        if (r.max.y < view.min.y || r.min.y > view.max.y) return; // overscan: not yet
        ++waiting;
        if (!todo || i < *todo) todo = i;
    });
    if (todo && !again) {
        const Entry& e = m_shown[*todo];
        knit::ImageData img = knit::ImageData::fromFile(e.path);
        if (m_thumbs.size() > 600) m_thumbs.clear(); // widgets keep theirs alive meanwhile
        // Undecodable (webp, svg, ...): remembered as empty, the icon stays.
        m_thumbs[e.path.string()] = img.pixels.empty() ? nullptr : std::make_shared<ImageSource>(shrink(img, 192));
        m_view->refreshItem(*todo);
        again = true;
        --waiting;
    }
    m_thumbsPending = waiting > 0;
    return again;
}

// ---- Selection ----------------------------------------------------------------------------------

void FileBrowser::select(std::size_t index, Select how) {
    if (!m_ok || index >= m_shown.size()) return;
    switch (how) {
    case Select::Replace:
        m_selected = {index};
        m_anchor = index;
        break;
    case Select::Toggle:
        if (auto it = std::find(m_selected.begin(), m_selected.end(), index); it != m_selected.end()) m_selected.erase(it);
        else m_selected.push_back(index);
        m_anchor = index;
        break;
    case Select::Range: {
        const std::size_t from = m_anchor.value_or(index);
        m_selected.clear();
        for (std::size_t i = std::min(from, index); i <= std::max(from, index); ++i) m_selected.push_back(i);
        if (!m_anchor) m_anchor = index;
        break;
    }
    }
    m_cursor = index;
    updateSelectionClasses();
    updateDetails();
    updateStatus();
}

void FileBrowser::selectName(std::string_view name) {
    if (!m_ok) return;
    for (std::size_t i = 0; i < m_shown.size(); ++i)
        if (m_shown[i].name == name) {
            select(i);
            m_scrollPending = true;
            return;
        }
}

void FileBrowser::clearSelection() {
    if (!m_ok) return;
    if (m_selected.empty()) return;
    m_selected.clear();
    m_anchor.reset();
    updateSelectionClasses();
    updateDetails();
    updateStatus();
}

void FileBrowser::moveSelection(int delta, bool extend) {
    if (m_shown.empty()) return;
    const auto last = static_cast<int>(m_shown.size()) - 1;
    const int from = m_cursor ? static_cast<int>(*m_cursor) : (delta > 0 ? -1 : last + 1);
    const int to = std::clamp(from + delta, 0, last);
    select(static_cast<std::size_t>(to), extend ? Select::Range : Select::Replace);
    scrollToSelection();
}

void FileBrowser::scrollToSelection() {
    if (m_cursor) m_view->scrollToIndex(*m_cursor);
}

void FileBrowser::open(std::size_t index) {
    if (!m_ok) return;
    if (index >= m_shown.size()) return;
    const Entry e = m_shown[index]; // copied: navigating replaces m_shown
    if (e.folder) navigate(e.path);
    else select(index);
}

void FileBrowser::updateSelectionClasses() {
    m_view->forEachItem([this](Widget& w, std::size_t i) { // only the items in view are widgets
        w.toggleClass("selected", std::find(m_selected.begin(), m_selected.end(), i) != m_selected.end());
        w.toggleClass("cursor", m_cursor == i);
    });
}

// ---- Details, status, path bar ------------------------------------------------------------------

void FileBrowser::updateDetails() {
    Widget& root = m_doc.root();
    auto* image = root.find<Image>("preview-image");
    auto* icon = root.find<FileIcon>("preview-icon");
    auto* name = root.find<Label>("detail-name");
    auto* rows = root.find("detail-rows");
    auto* text = root.find<Label>("detail-text");
    if (!image || !icon || !name || !rows || !text) return;
    rows->clear();
    auto row = [&](const std::string& key, const std::string& value) {
        if (value.empty()) return;
        auto& r = rows->add<Widget>().addClass("detail-row");
        r.add<Label>(key).addClass("detail-key");
        r.add<Label>(value).addClass("detail-value");
    };
    image->addClass("hidden");
    icon->removeClass("hidden");
    text->addClass("hidden");

    if (m_selected.size() > 1) {
        std::uintmax_t total = 0;
        std::size_t folders = 0;
        for (std::size_t i : m_selected) {
            total += m_shown[i].size;
            folders += m_shown[i].folder ? 1u : 0u;
        }
        icon->set(Kind::Other, "");
        name->setText(std::format("{} items", m_selected.size()));
        row("Folders", folders ? std::to_string(folders) : "");
        row("Files", std::to_string(m_selected.size() - folders));
        row("Total size", formatSize(total));
        return;
    }
    if (m_selected.empty()) {
        icon->set(Kind::Folder, "");
        name->setText(m_folder.has_filename() ? m_folder.filename().string() : m_folder.string());
        row("Items", std::to_string(m_all.size()));
        row("Hidden", m_showHidden || m_hiddenCount == 0 ? "" : std::to_string(m_hiddenCount));
        row("Location", m_folder.parent_path().string());
        return;
    }
    const Entry& e = m_shown[m_selected.front()];
    icon->set(e.kind, extensionOf(e.path));
    name->setText(e.name);
    row("Kind", e.kind == Kind::Other && !extensionOf(e.path).empty() ? extensionOf(e.path) + " file" : kindName(e.kind));
    if (e.folder) {
        std::error_code ec;
        std::size_t n = 0;
        for (fs::directory_iterator it(e.path, ec), end; !ec && it != end && n < 10000; it.increment(ec)) ++n;
        row("Items", ec ? "can't read" : n >= 10000 ? "10000+" : std::to_string(n));
    } else {
        row("Size", formatSize(e.size) + (e.size >= 1024 ? std::format(" ({} bytes)", e.size) : ""));
    }
    row("Modified", formatTime(e.modified));
    row("Location", m_folder.string());

    if (e.kind == Kind::Image && e.size <= kMaxDecode) {
        std::string error;
        const knit::ImageData img = knit::ImageData::fromFile(e.path, &error);
        if (!img.pixels.empty()) {
            row("Dimensions", std::format("{} × {}", img.width, img.height));
            image->setImage(shrink(img, 640));
            image->removeClass("hidden");
            icon->addClass("hidden");
        }
    } else if ((e.kind == Kind::Code || e.kind == Kind::Text) && e.size <= (512u << 10)) {
        // First lines of a text file (binary content is not shown).
        std::ifstream in(e.path, std::ios::binary);
        std::string preview, line;
        int lines = 0;
        bool binary = false;
        while (lines < 40 && std::getline(in, line)) {
            if (line.find('\0') != std::string::npos) {
                binary = true;
                break;
            }
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::string clean;
            for (char c : line) clean += c == '\t' ? std::string("    ") : std::string(1, c);
            if (clean.size() > 160) clean = clean.substr(0, 160) + "…";
            preview += clean + '\n';
            ++lines;
        }
        if (!binary && !preview.empty()) {
            preview.pop_back();
            text->setText(preview);
            text->removeClass("hidden");
        }
    }
}

void FileBrowser::updateStatus() {
    auto* status = m_doc.root().find<Label>("status");
    if (!status) return;
    std::string s = m_filter.empty() ? std::format("{} items", m_all.size()) : std::format("{} of {} items", m_shown.size(), m_all.size());
    if (!m_showHidden && m_hiddenCount > 0) s += std::format(" · {} hidden", m_hiddenCount);
    if (!m_selected.empty()) {
        std::uintmax_t total = 0;
        for (std::size_t i : m_selected) total += m_shown[i].size;
        s += std::format(" · {} selected", m_selected.size());
        if (total > 0) s += " (" + formatSize(total) + ")";
    }
    status->setText(s);
}

void FileBrowser::message(std::string text) {
    if (auto* m = m_doc.root().find<Label>("message")) m->setText(std::move(text));
}

void FileBrowser::updateCrumbs() {
    m_crumbs->clear();
    // Start at the deepest root that holds the folder ("Home › Projects"), else at "/".
    const Root* base = nullptr;
    for (const Root& r : m_roots)
        if (startsWith(m_folder, r.path) && (!base || std::distance(r.path.begin(), r.path.end()) > std::distance(base->path.begin(), base->path.end())))
            base = &r;
    std::vector<std::pair<std::string, fs::path>> parts;
    fs::path at;
    auto it = m_folder.begin();
    if (base) {
        parts.emplace_back(base->label, base->path);
        at = base->path;
        std::advance(it, std::distance(base->path.begin(), base->path.end()));
    } else {
        at = m_folder.root_path();
        parts.emplace_back(at.string(), at);
        std::advance(it, std::distance(at.begin(), at.end()));
    }
    for (; it != m_folder.end(); ++it) {
        if (it->empty()) continue;
        at /= *it;
        parts.emplace_back(it->string(), at);
    }
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) m_crumbs->add<Label>("›").addClass("crumb-sep");
        auto& b = m_crumbs->add<Button>(parts[i].first).addClass("crumb");
        b.setName("crumb-" + std::to_string(i));
        if (i + 1 == parts.size()) b.addClass("current");
        b.onClick([this, path = parts[i].second] { navigate(path); });
    }
}

void FileBrowser::updateToolbar() {
    Widget& root = m_doc.root();
    if (auto* b = root.find<Button>("back")) b->setEnabled(!m_backStack.empty());
    if (auto* b = root.find<Button>("forward")) b->setEnabled(!m_forwardStack.empty());
    if (auto* b = root.find<Button>("up")) b->setEnabled(m_folder.has_relative_path());
    if (auto* b = root.find("view-grid")) b->toggleClass("active", m_mode == ViewMode::Grid);
    if (auto* b = root.find("view-list")) b->toggleClass("active", m_mode == ViewMode::List);
    const std::array<std::pair<const char*, SortKey>, 4> sorts{{{"sort-name", SortKey::Name}, {"sort-kind", SortKey::Kind},
                                                                {"sort-size", SortKey::Size}, {"sort-modified", SortKey::Modified}}};
    static const std::map<SortKey, const char*> titles{{SortKey::Name, "Name"}, {SortKey::Kind, "Kind"}, {SortKey::Size, "Size"}, {SortKey::Modified, "Modified"}};
    for (const auto& [name, key] : sorts)
        if (auto* b = root.find<Button>(name)) {
            b->setText(std::string(titles.at(key)) + (key == m_sortKey ? (m_ascending ? "  ↑" : "  ↓") : ""));
            b->toggleClass("active", key == m_sortKey);
        }
}

// ---- Folder tree --------------------------------------------------------------------------------

std::uint64_t FileBrowser::treeId(const fs::path& path) {
    const std::string key = path.string();
    if (auto it = m_treeIds.find(key); it != m_treeIds.end()) return it->second;
    m_treePaths.push_back(path);
    return m_treeIds[key] = m_treePaths.size() - 1;
}

void FileBrowser::addTreeFolder(TreeItem* parent, const fs::path& path, std::string label) {
    TreeItem& item = parent ? parent->addItem(std::move(label)) : m_tree->addItem(std::move(label));
    item.setData(treeId(path));
    // A small folder icon before the label.
    Widget& row = item.row();
    for (std::size_t i = 0; i < row.childCount(); ++i)
        if (&row.child(i) == &item.label()) {
            auto icon = std::make_unique<FileIcon>(Kind::Folder, "");
            icon->addClass("file-icon").addClass("file-icon--tree");
            row.insert(i, std::move(icon));
            break;
        }
    if (!parent) { // the roots start open
        fillTreeItem(item);
        item.setExpanded(true);
        return;
    }
    if (hasSubfolder(path, m_showHidden)) item.addItem("…").setData(kPlaceholder); // filled when opened
    item.setExpanded(false);
}

void FileBrowser::fillTreeItem(TreeItem& item) {
    const std::uint64_t id = item.data();
    if (id >= m_treePaths.size() || m_treeFilled.contains(id)) return;
    m_treeFilled.insert(id);
    const fs::path path = m_treePaths[id];
    if (item.itemCount() > 0 && item.item(0).data() == kPlaceholder) item.item(0).removeFromParent();
    std::vector<Entry> sub = listFolder(path, m_showHidden);
    std::erase_if(sub, [](const Entry& e) { return !e.folder; });
    sortEntries(sub, SortKey::Name, true);
    for (const Entry& e : sub) addTreeFolder(&item, e.path, e.name);
}

void FileBrowser::revealInTree() {
    const Root* base = nullptr;
    for (const Root& r : m_roots)
        if (startsWith(m_folder, r.path) && (!base || std::distance(r.path.begin(), r.path.end()) > std::distance(base->path.begin(), base->path.end())))
            base = &r;
    m_syncingTree = true;
    TreeItem* item = base ? m_tree->findByData(treeId(base->path)) : nullptr;
    if (item) {
        fs::path at = base->path;
        auto it = m_folder.begin();
        std::advance(it, std::distance(base->path.begin(), base->path.end()));
        for (; it != m_folder.end() && item; ++it) {
            if (it->empty()) continue;
            at /= *it;
            fillTreeItem(*item);
            item->setExpanded(true);
            TreeItem* next = nullptr;
            for (std::size_t i = 0; i < item->itemCount() && !next; ++i)
                if (item->item(i).data() < m_treePaths.size() && m_treePaths[item->item(i).data()] == at) next = &item->item(i);
            item = next;
        }
    }
    if (item) {
        m_tree->setSelection({item});
        m_tree->scrollToItem(*item);
    } else {
        m_tree->clearSelection();
    }
    m_syncingTree = false;
}

// ---- Context menu -------------------------------------------------------------------------------

bool FileBrowser::menuOpen() const noexcept { return m_menu && !m_menu->hasClass("hidden"); }

void FileBrowser::openMenu(std::optional<std::size_t> index, Vec2 position) {
    if (!m_ok) return;
    m_menu->clear();
    m_menuIndex = index;
    auto item = [&](const char* text, auto fn, bool enabled = true) {
        auto& b = m_menu->add<Button>(text).addClass("menu-item");
        b.setEnabled(enabled);
        b.onClick([this, fn] {
            closeMenu();
            fn();
        });
    };
    auto separator = [&] { m_menu->add<Widget>().addClass("menu-separator"); };
    int rows = 0, separators = 0;
    if (index && *index < m_shown.size()) {
        const Entry e = m_shown[*index];
        const std::size_t i = *index;
        item(e.folder ? "Open" : "Show details", [this, i] { open(i); });
        ++rows;
        separator();
        ++separators;
        item("Copy path", [this, p = e.path] { copyPath(p); });
        item("Rename…", [this, i] { beginRename(i); }, m_selected.size() <= 1);
        rows += 2;
    } else {
        item("New folder…", [this] { beginNewFolder(); });
        item("Copy folder path", [this] { copyPath(m_folder); });
        rows += 2;
        separator();
        ++separators;
        item(m_showHidden ? "Hide hidden files" : "Show hidden files", [this] { setShowHidden(!m_showHidden); });
        item("Reload", [this] { refresh(); });
        rows += 2;
    }
    // Place it at the pointer, kept inside the window (sizes from files.css: .menu-item 28 px
    // tall, .menu 200 px wide with 4 px padding, separators 9 px).
    const Rect window = m_doc.root().globalRect();
    const float width = 200.0f, height = 8.0f + 28.0f * static_cast<float>(rows) + 9.0f * static_cast<float>(separators);
    const float x = std::min(position.x, window.max.x - width - 4.0f);
    const float y = position.y + height > window.max.y - 4.0f ? std::max(4.0f, position.y - height) : position.y;
    m_menu->style().left = knit::retained::px(std::max(4.0f, x));
    m_menu->style().top = knit::retained::px(y);
    m_menu->removeClass("hidden");
    m_pendingFocus = m_menu->handle(); // focusable once styled as shown: see afterLayout
}

void FileBrowser::closeMenu() {
    if (!menuOpen()) return;
    m_menu->addClass("hidden");
    m_menuIndex.reset();
    m_view->focus();
}

void FileBrowser::copyPath(const fs::path& path) {
    m_doc.setClipboardText(path.string());
    message("Copied " + path.string());
}

// ---- Name dialog --------------------------------------------------------------------------------

bool FileBrowser::dialogOpen() const noexcept { return m_dialog && !m_dialog->hasClass("hidden"); }

void FileBrowser::beginRename(std::size_t index) {
    if (!m_ok) return;
    if (index >= m_shown.size()) return;
    m_dialogKind = DialogKind::Rename;
    m_dialogTarget = m_shown[index].path;
    if (auto* t = m_doc.root().find<Label>("dialog-title")) t->setText("Rename");
    if (auto* b = m_doc.root().find<Button>("dialog-ok")) b->setText("Rename");
    const std::string name = m_shown[index].name;
    m_dialogField->setValue(name, false);
    m_dialog->removeClass("hidden");
    m_pendingFocus = m_dialogField->handle();
    // Select the name without its extension, as file managers do.
    const auto dot = m_shown[index].folder ? std::string::npos : name.rfind('.');
    m_dialogSelectEnd = dot == std::string::npos || dot == 0 ? name.size() : dot;
    if (auto* err = m_doc.root().find<Label>("dialog-error")) err->setText("");
}

void FileBrowser::beginNewFolder() {
    if (!m_ok) return;
    m_dialogKind = DialogKind::NewFolder;
    m_dialogTarget = m_folder;
    if (auto* t = m_doc.root().find<Label>("dialog-title")) t->setText("New folder");
    if (auto* b = m_doc.root().find<Button>("dialog-ok")) b->setText("Create");
    m_dialogField->setValue("New folder", false);
    m_dialog->removeClass("hidden");
    m_pendingFocus = m_dialogField->handle();
    m_dialogSelectEnd = m_dialogField->value().size();
    if (auto* err = m_doc.root().find<Label>("dialog-error")) err->setText("");
}

bool FileBrowser::commitDialog() {
    if (!dialogOpen()) return false;
    auto fail = [&](const std::string& why) {
        if (auto* err = m_doc.root().find<Label>("dialog-error")) err->setText(why);
        return false;
    };
    const std::string name = m_dialogField->value();
    if (name.empty() || name == "." || name == "..") return fail("Enter a name.");
    if (name.find('/') != std::string::npos || name.find('\\') != std::string::npos) return fail("A name can't contain / or \\.");
    const fs::path folder = m_dialogKind == DialogKind::Rename ? m_dialogTarget.parent_path() : m_dialogTarget;
    const fs::path target = folder / name;
    if (m_dialogKind == DialogKind::Rename && target == m_dialogTarget) {
        cancelDialog();
        return true;
    }
    std::error_code ec;
    if (fs::exists(target, ec)) return fail("\"" + name + "\" already exists here.");
    if (m_dialogKind == DialogKind::Rename) fs::rename(m_dialogTarget, target, ec);
    else fs::create_directory(target, ec);
    if (ec) return fail(ec.message());

    m_dialog->addClass("hidden");
    m_view->focus();
    message(m_dialogKind == DialogKind::Rename ? "Renamed to " + name : "Created " + name);
    // The tree shows folders: read this folder's subfolders again when it is next opened.
    if (auto it = m_treeIds.find(folder.string()); it != m_treeIds.end()) {
        if (TreeItem* t = m_tree->findByData(it->second)) {
            m_treeFilled.erase(it->second);
            while (t->itemCount() > 0) t->item(0).removeFromParent();
            if (hasSubfolder(folder, m_showHidden)) t->addItem("…").setData(kPlaceholder);
            if (t->expanded()) fillTreeItem(*t);
        }
    }
    load();
    selectName(name);
    return true;
}

void FileBrowser::cancelDialog() {
    if (!dialogOpen()) return;
    m_dialog->addClass("hidden");
    m_view->focus();
}

} // namespace files
