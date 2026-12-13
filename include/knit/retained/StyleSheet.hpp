#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "knit/retained/Widget.hpp"
#include "knit/retained/Style.hpp"

namespace knit::retained {

/// A problem found while parsing a style sheet. Parsing never throws: bad declarations and rules are
/// skipped and reported here.
struct Diagnostic {
    int line = 0;   ///< 1-based (0 when not from a file/string position)
    int column = 0; ///< 1-based
    std::string message;
};

/// One compound selector: `Button#save.primary:hover` (any part optional; `*` = any type).
struct SimpleSelector {
    std::string type;                 ///< empty or "*": any type
    std::string name;                 ///< `#name`
    std::vector<std::string> classes; ///< `.class`
    PseudoState states = PseudoState::None;
    bool root = false;                ///< `:root`: the document root
};

/// A complex selector: compound selectors joined by descendant (` `) or child (`>`) combinators.
struct Selector {
    enum class Combinator : std::uint8_t { Descendant, Child };
    /// Left to right; `combinators[i]` joins `parts[i]` and `parts[i + 1]`.
    std::vector<SimpleSelector> parts;
    std::vector<Combinator> combinators;

    /// CSS specificity packed as ids × 10000 + (classes + pseudo-classes) × 100 + types.
    [[nodiscard]] int specificity() const;
    [[nodiscard]] bool matches(const Widget& e) const;
    /// Parses one selector (no commas). Returns false and sets `error` when invalid.
    static bool parse(std::string_view text, Selector& out, std::string* error = nullptr);
};

/// A rule: one selector and its declarations (`a, b { }` becomes one rule per selector).
struct StyleRule {
    Selector selector;
    int specificity = 0;
    std::size_t order = 0;  ///< position in the sheet (later wins at equal specificity)
    Style declarations;     ///< typed values, parsed once
    /// Declarations whose value uses var(): resolved per element during the cascade.
    std::vector<std::pair<std::string, std::string>> deferred;
    /// Custom properties (`--accent: #3d6ee8`), inherited by descendants.
    std::vector<std::pair<std::string, std::string>> customProperties;
};

/// A parsed style sheet (a subset of CSS). Attach it to an element (usually the root) with
/// Widget::addStyleSheet(): its rules then apply to that element and its descendants.
///     auto sheet = StyleSheet::fromFile("ui/inspector.css");
///     doc.root().addStyleSheet(sheet);
///     ...
///     doc.reloadChangedStyleSheets();   // hot reload: re-parses files that changed on disk
///
/// Supported: type, `*`, `#name`, `.class`, `:hover :active :focus :disabled :checked :root`,
/// descendant and `>` combinators, comma lists, `/* comments */`, every property in
/// KNIT_STYLE_PROPERTIES plus the shorthands `margin padding border-width border-radius flex gap`,
/// custom properties (`--x`) with `var(--x, fallback)`.
class StyleSheet {
public:
    StyleSheet() = default;

    /// Parses CSS text (problems go to diagnostics()).
    [[nodiscard]] static std::shared_ptr<StyleSheet> fromString(std::string_view css);
    /// Loads and parses a file; remembers the path for reloadIfChanged(). A missing file gives
    /// an empty sheet with a diagnostic.
    [[nodiscard]] static std::shared_ptr<StyleSheet> fromFile(const std::filesystem::path& path);

    /// Replaces the rules with a fresh parse of `css`.
    void parse(std::string_view css);
    /// Re-reads the file when its modification time changed. Returns true if it reloaded.
    bool reloadIfChanged();

    [[nodiscard]] const std::vector<StyleRule>& rules() const noexcept { return m_rules; }
    [[nodiscard]] const std::vector<Diagnostic>& diagnostics() const noexcept { return m_diagnostics; }
    [[nodiscard]] const std::filesystem::path& path() const noexcept { return m_path; }
    /// Increments whenever the rules change (documents restyle when they see a new version).
    [[nodiscard]] std::uint64_t version() const noexcept { return m_version; }

    // ---- Building in code (no CSS text needed) ------------------------------------------------
    /// Adds a rule and returns its declarations to fill in:
    ///     sheet.rule(".primary").backgroundColor = Color::hex(0x3d6ee8);
    /// The reference is valid until the next rule()/parse(); fill it in before the next
    /// Document::update(). Throws std::invalid_argument for an invalid selector.
    Style& rule(std::string_view selector);

private:
    void bump() { ++m_version; }

    std::vector<StyleRule> m_rules;
    std::vector<Diagnostic> m_diagnostics;
    std::filesystem::path m_path;
    std::filesystem::file_time_type m_mtime{};
    std::uint64_t m_version = 1;
};

/// Custom property values visible at an element (inherited down the tree).
using CustomProperties = std::map<std::string, std::string, std::less<>>;

/// Sets one property by its CSS name, e.g. ("width", "50%"), ("margin", "4px 8px"),
/// ("text-align", "center"). This is what markup `style="..."` attributes and the
/// Python bindings use. `var()` is resolved from `vars` when given. Returns false (and sets
/// `error`) for an unknown property or a bad value; `style` is then unchanged.
bool setStyleProperty(Style& style, std::string_view name, std::string_view value, std::string* error = nullptr,
                      const CustomProperties* vars = nullptr);

/// True for every CSS property name setStyleProperty() accepts (shorthands included).
[[nodiscard]] bool isStyleProperty(std::string_view name);

/// Parses `name: value; name: value` (an inline style) into `style`. Problems go to `diagnostics`.
void parseInlineStyle(Style& style, std::string_view declarations, std::vector<Diagnostic>* diagnostics = nullptr);

} // namespace knit::retained
