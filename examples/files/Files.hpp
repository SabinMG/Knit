#pragma once

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "knit/Image.hpp"
#include "knit/retained/Retained.hpp"

namespace files {

namespace fs = std::filesystem;

// ---- The file model (no UI) ---------------------------------------------------------------------

enum class Kind : std::uint8_t { Folder, Image, Code, Text, Archive, Audio, Video, Document, Other };

/// What a file is, from its extension (folders are Folder).
[[nodiscard]] Kind kindOf(const fs::path& path, bool isFolder);
[[nodiscard]] const char* kindName(Kind kind);

struct Entry {
    fs::path path;
    std::string name;
    std::string key;              ///< name in lower case, for sorting and filtering (listFolder sets it)
    Kind kind = Kind::Other;
    bool folder = false;
    bool hidden = false;          ///< name starts with a dot
    std::uintmax_t size = 0;      ///< bytes; 0 for folders
    std::time_t modified = 0;
};

/// The folder's entries, unsorted. Unreadable entries are skipped; an unreadable folder gives
/// an empty list and `error`.
[[nodiscard]] std::vector<Entry> listFolder(const fs::path& folder, bool includeHidden, std::string* error = nullptr);

enum class SortKey : std::uint8_t { Name, Kind, Size, Modified };
/// Folders first, then by `key` (name breaks ties), names compared without case.
void sortEntries(std::vector<Entry>& entries, SortKey key, bool ascending);
/// Case-insensitive "contains" on the name; an empty filter keeps everything.
[[nodiscard]] bool matchesFilter(const Entry& entry, std::string_view filter);

[[nodiscard]] std::string formatSize(std::uintmax_t bytes); ///< "0 B", "12.4 KB", "3.1 MB"
[[nodiscard]] std::string formatTime(std::time_t time);     ///< local "2026-12-13 14:05"

/// `image` scaled down (box filter) to fit in max × max; smaller images are returned as is.
[[nodiscard]] knit::ImageData shrink(const knit::ImageData& image, int max);

// ---- FileIcon: a painted icon (folder, or a page with a folded corner and the extension) ------

class FileIcon : public knit::retained::WidgetT<FileIcon, knit::retained::Widget> {
public:
    FileIcon() = default;
    FileIcon(Kind kind, std::string extension) { set(kind, std::move(extension)); }
    [[nodiscard]] std::string_view typeName() const override { return "FileIcon"; }

    FileIcon& set(Kind kind, std::string extension);
    [[nodiscard]] Kind kind() const noexcept { return m_kind; }

protected:
    void paintContent(knit::retained::PaintContext& ctx) override;

private:
    Kind m_kind = Kind::Other;
    std::string m_extension; ///< upper case, without the dot, at most 4 characters
};

// ---- The browser --------------------------------------------------------------------------------

/// A file browser: folder tree, the current folder as a grid or a list (a VirtualList: only
/// the items in view are widgets, so folders of any size open fast), a details pane with a
/// preview, a path bar with back/forward/up, a filter box, sorting, hidden files, a context menu
/// and a name dialog (rename, new folder). The menu and the dialog are plain widgets placed
/// last in the root, so they draw over everything (Knit has no popup widget on purpose).
class FileBrowser {
public:
    struct Root {
        std::string label; ///< "Home"
        fs::path path;
    };
    enum class ViewMode : std::uint8_t { Grid, List };

    FileBrowser(knit::retained::Document& doc, const fs::path& uiDir, std::vector<Root> roots, const fs::path& start);
    ~FileBrowser();
    FileBrowser(const FileBrowser&) = delete;
    FileBrowser& operator=(const FileBrowser&) = delete;

    [[nodiscard]] const std::vector<knit::retained::Diagnostic>& diagnostics() const noexcept { return m_problems; }
    /// False when files.kui didn't give the widgets the browser needs (see diagnostics()); then
    /// every other call does nothing.
    [[nodiscard]] bool ok() const noexcept { return m_ok; }

    /// Call after Document::update: re-flows the grid when the view's width changed, loads a
    /// thumbnail that came into view. True if the document needs another update this frame.
    bool afterLayout();
    /// Thumbnails are still loading (keep drawing frames instead of waiting for events).
    [[nodiscard]] bool busy() const noexcept { return m_thumbsPending; }

    // Navigation.
    bool navigate(const fs::path& folder);
    bool back();
    bool forward();
    bool up();
    void refresh();
    [[nodiscard]] const fs::path& folder() const noexcept { return m_folder; }

    // What the view shows.
    void setViewMode(ViewMode mode);
    void setSort(SortKey key, bool ascending);
    void setFilter(std::string filter);
    void setShowHidden(bool show);
    [[nodiscard]] ViewMode viewMode() const noexcept { return m_mode; }
    [[nodiscard]] std::size_t gridColumns() const noexcept { return m_view ? m_view->columns() : 0; }
    /// The entries shown, in order (filtered and sorted).
    [[nodiscard]] const std::vector<Entry>& entries() const noexcept { return m_shown; }

    // Selection (indices into entries()).
    enum class Select : std::uint8_t { Replace, Toggle, Range };
    void select(std::size_t index, Select how = Select::Replace);
    void selectName(std::string_view name);
    void clearSelection();
    [[nodiscard]] const std::vector<std::size_t>& selection() const noexcept { return m_selected; }
    /// A folder: go into it. A file: select it (its preview shows in the details pane).
    void open(std::size_t index);

    // Context menu and dialog.
    void openMenu(std::optional<std::size_t> index, knit::Vec2 position);
    void closeMenu();
    [[nodiscard]] bool menuOpen() const noexcept;
    void beginRename(std::size_t index);
    void beginNewFolder();
    bool commitDialog();
    void cancelDialog();
    [[nodiscard]] bool dialogOpen() const noexcept;
    void copyPath(const fs::path& path);

private:
    enum class DialogKind : std::uint8_t { Rename, NewFolder };

    void wire();
    void load();         ///< reads the folder, then rebuild()
    void rebuild();      ///< filters, sorts and recreates the items
    void configureView(); ///< item size and widgets for the view mode
    std::unique_ptr<knit::retained::Widget> makeItem(bool grid);
    void bindItem(knit::retained::Widget& w, std::size_t index);
    void updateSelectionClasses();
    void updateDetails();
    void updateStatus();
    void updateCrumbs();
    void updateToolbar();
    void moveSelection(int delta, bool extend);
    void scrollToSelection();
    void message(std::string text);
    bool go(const fs::path& folder, bool record);

    // Folder tree.
    std::uint64_t treeId(const fs::path& path);
    void addTreeFolder(knit::retained::TreeItem* parent, const fs::path& path, std::string label);
    void fillTreeItem(knit::retained::TreeItem& item);
    void revealInTree();

    knit::retained::Document& m_doc;
    std::vector<knit::retained::Diagnostic> m_problems;
    bool m_ok = false;
    std::vector<Root> m_roots;

    fs::path m_folder;
    std::vector<fs::path> m_backStack, m_forwardStack;
    std::vector<Entry> m_all;   ///< the folder (hidden ones only when shown)
    std::vector<Entry> m_shown; ///< filtered and sorted
    std::size_t m_hiddenCount = 0;
    std::string m_filter;
    SortKey m_sortKey = SortKey::Name;
    bool m_ascending = true;
    bool m_showHidden = false;
    ViewMode m_mode = ViewMode::Grid;
    bool m_viewConfigured = false, m_configuredGrid = false;
    std::vector<std::size_t> m_selected;
    std::optional<std::size_t> m_anchor, m_cursor;
    bool m_thumbsPending = false;
    bool m_scrollPending = false;
    /// Thumbnails by path; nullptr = not decodable. Shared: one texture per picture.
    std::map<std::string, std::shared_ptr<knit::retained::ImageSource>> m_thumbs;

    std::vector<fs::path> m_treePaths; ///< TreeItem data = index here
    std::map<std::string, std::uint64_t> m_treeIds;
    std::set<std::uint64_t> m_treeFilled; ///< folders whose subfolders were read
    bool m_syncingTree = false;

    std::optional<std::size_t> m_menuIndex;
    knit::retained::WidgetHandle m_pendingFocus; ///< focused after the next layout (popups)
    DialogKind m_dialogKind = DialogKind::Rename;
    fs::path m_dialogTarget;
    std::size_t m_dialogSelectEnd = 0; ///< the name is selected up to here (not the extension)

    // Named widgets from files.kui.
    knit::retained::TreeView* m_tree = nullptr;
    knit::retained::VirtualList* m_view = nullptr;
    knit::retained::Widget* m_header = nullptr;
    knit::retained::Widget* m_crumbs = nullptr;
    knit::retained::Widget* m_menu = nullptr;
    knit::retained::Widget* m_dialog = nullptr;
    knit::retained::TextField* m_dialogField = nullptr;
    knit::retained::TextField* m_search = nullptr;
};

/// Registers FileIcon for markup (<FileIcon/>); safe to call more than once.
void registerWidgets();

} // namespace files
