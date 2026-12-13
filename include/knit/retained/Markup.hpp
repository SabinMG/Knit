#pragma once

#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "knit/retained/Widget.hpp"
#include "knit/retained/StyleSheet.hpp"

namespace knit::retained {

class WidgetRegistry;

/// A parsed .kui markup file: element descriptions to instantiate as many times as needed.
///
/// ```xml
/// <ui>
///     <style src="inspector.css" />                 <!-- attached to the element instantiated into -->
///     <import name="VectorRow" src="vector-row.kui" />
///     <Widget class="panel">
///         <Label text="Transform" class="heading" />
///         <Slider name="scale" min="0" max="10" value="1" />
///         <Button name="save" text="Save" style="width: 120px" />
///         <Label>Text content works too</Label>
///         <use template="VectorRow" name="position">
///             <set target="label" text="Position" />   <!-- attributes for a named element inside -->
///         </use>
///     </Widget>
/// </ui>
/// ```
/// Lowercase tags are directives (ui, style, import, use, set); capitalised tags are element
/// types from an WidgetRegistry, so registered custom types work in markup too. Paths in
/// `src` are relative to the file. Problems never throw: they are reported as diagnostics and
/// the rest still loads.
///
/// Behaviour is wired in code after instantiating, by name or selector:
///     auto ui = Template::fromFile("inspector.kui");
///     ui->instantiate(doc.root());
///     doc.root().queryFirst<Button>("#save")->onClick([&] { save(); });
class Template {
public:
    /// One element of the markup (XML element with its attributes and children).
    struct Node {
        std::string type;  ///< the tag
        std::vector<std::pair<std::string, std::string>> attributes;
        std::string text;  ///< text content (trimmed)
        std::vector<Node> children;
        int line = 0, column = 0;
        [[nodiscard]] const std::string* attribute(std::string_view name) const;
    };

    [[nodiscard]] static std::shared_ptr<Template> fromString(std::string_view markup, std::filesystem::path baseDirectory = {});
    [[nodiscard]] static std::shared_ptr<Template> fromFile(const std::filesystem::path& path);

    /// Creates the elements as children of `parent` and attaches the <style> sheets to it.
    /// Returns problems found while instantiating (unknown types or attributes).
    std::vector<Diagnostic> instantiate(Widget& parent, const WidgetRegistry* registry = nullptr) const;
    /// The same, inside a new Widget.
    [[nodiscard]] std::unique_ptr<Widget> create(const WidgetRegistry* registry = nullptr,
                                                 std::vector<Diagnostic>* diagnostics = nullptr) const;

    /// Parse problems (syntax, missing files).
    [[nodiscard]] const std::vector<Diagnostic>& diagnostics() const noexcept { return m_diagnostics; }
    [[nodiscard]] const Node& root() const noexcept { return m_root; }
    [[nodiscard]] const std::filesystem::path& path() const noexcept { return m_path; }

private:
    void load(std::string_view text);
    void resolve(const Node& n, int depth); ///< loads <style> sheets and <import> files
    void instantiateChildren(const Node& n, Widget& parent, const WidgetRegistry& reg, std::vector<Diagnostic>& out,
                             int depth) const;
    void report(int line, int column, std::string message);

    Node m_root;
    std::filesystem::path m_path;
    std::filesystem::path m_base;
    std::vector<Diagnostic> m_diagnostics;
    std::map<std::string, std::shared_ptr<StyleSheet>, std::less<>> m_sheets;  ///< by src
    std::map<std::string, std::shared_ptr<Template>, std::less<>> m_imports;   ///< by name
};

} // namespace knit::retained
