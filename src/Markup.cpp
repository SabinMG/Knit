// .kui markup: a small XML reader and Template (parse once, instantiate many times).

#include "knit/retained/Markup.hpp"

#include <cctype>
#include <fstream>
#include <sstream>

#include "knit/detail/Utf8.hpp"
#include "knit/retained/Registry.hpp"

namespace knit::retained {

namespace {

constexpr int kMaxTemplateDepth = 16;

std::string trimmed(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return std::string(s);
}

/// A minimal XML reader: elements, attributes ("" or ''), text, comments, <?...?>, <!DOCTYPE>,
/// CDATA, and the five entities plus &#N; / &#xN;. Enough for markup; not a validating parser.
class XmlReader {
public:
    XmlReader(std::string_view src, std::vector<Diagnostic>& diags) : m_src(src), m_diags(diags) {}

    bool parseDocument(Template::Node& root) {
        skipMisc();
        if (!peek("<")) {
            error("expected the root element");
            return false;
        }
        if (!parseElement(root)) return false;
        skipMisc();
        if (m_pos < m_src.size()) error("content after the root element");
        return true;
    }

private:
    bool peek(std::string_view s) const { return m_src.substr(m_pos, s.size()) == s; }
    void error(std::string msg) {
        int line = 1, col = 1;
        for (std::size_t i = 0; i < m_pos && i < m_src.size(); ++i) {
            if (m_src[i] == '\n') { ++line; col = 1; }
            else ++col;
        }
        m_diags.push_back({line, col, std::move(msg)});
    }
    void position(int& line, int& col) const {
        line = 1;
        col = 1;
        for (std::size_t i = 0; i < m_pos && i < m_src.size(); ++i) {
            if (m_src[i] == '\n') { ++line; col = 1; }
            else ++col;
        }
    }
    void skipSpace() {
        while (m_pos < m_src.size() && std::isspace(static_cast<unsigned char>(m_src[m_pos]))) ++m_pos;
    }
    bool skipUntil(std::string_view end) {
        const auto at = m_src.find(end, m_pos);
        if (at == std::string_view::npos) {
            m_pos = m_src.size();
            return false;
        }
        m_pos = at + end.size();
        return true;
    }
    /// Whitespace, comments, processing instructions and doctype between elements.
    void skipMisc() {
        for (;;) {
            skipSpace();
            if (peek("<!--")) {
                if (!skipUntil("-->")) error("unclosed comment");
            } else if (peek("<?")) {
                if (!skipUntil("?>")) error("unclosed <?");
            } else if (peek("<!DOCTYPE") || peek("<!doctype")) {
                if (!skipUntil(">")) error("unclosed <!DOCTYPE");
            } else {
                return;
            }
        }
    }
    std::string readName() {
        const std::size_t start = m_pos;
        while (m_pos < m_src.size()) {
            const char c = m_src[m_pos];
            if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == ':' || c == '.') ++m_pos;
            else break;
        }
        return std::string(m_src.substr(start, m_pos - start));
    }
    std::string decode(std::string_view raw) {
        std::string out;
        for (std::size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] != '&') {
                out += raw[i];
                continue;
            }
            const auto semi = raw.find(';', i);
            if (semi == std::string_view::npos) {
                out += '&';
                continue;
            }
            const std::string_view ent = raw.substr(i + 1, semi - i - 1);
            if (ent == "lt") out += '<';
            else if (ent == "gt") out += '>';
            else if (ent == "amp") out += '&';
            else if (ent == "quot") out += '"';
            else if (ent == "apos") out += '\'';
            else if (!ent.empty() && ent[0] == '#') {
                const bool hex = ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X');
                const std::string digits(ent.substr(hex ? 2 : 1));
                char* end = nullptr;
                const unsigned long cp = std::strtoul(digits.c_str(), &end, hex ? 16 : 10);
                if (digits.empty() || *end != '\0' || cp > 0x10FFFF) {
                    error("bad character reference &" + std::string(ent) + ";");
                    continue;
                }
                utf8::append(out, static_cast<char32_t>(cp));
            } else {
                error("unknown entity &" + std::string(ent) + ";");
                out.append(raw.substr(i, semi - i + 1));
            }
            i = semi;
        }
        return out;
    }

    bool parseElement(Template::Node& node) {
        position(node.line, node.column);
        ++m_pos; // '<'
        const std::string name = readName();
        if (name.empty()) {
            error("expected an element name");
            return false;
        }
        node.type = name;
        // Attributes.
        for (;;) {
            skipSpace();
            if (peek("/>")) {
                m_pos += 2;
                return true;
            }
            if (peek(">")) {
                ++m_pos;
                break;
            }
            const std::string attr = readName();
            if (attr.empty()) {
                error("expected an attribute or '>' in <" + name + ">");
                return false;
            }
            skipSpace();
            if (!peek("=")) {
                error("expected '=' after attribute '" + attr + "'");
                return false;
            }
            ++m_pos;
            skipSpace();
            if (m_pos >= m_src.size() || (m_src[m_pos] != '"' && m_src[m_pos] != '\'')) {
                error("expected a quoted value for '" + attr + "'");
                return false;
            }
            const char quote = m_src[m_pos++];
            const auto end = m_src.find(quote, m_pos);
            if (end == std::string_view::npos) {
                error("unclosed attribute value");
                return false;
            }
            const std::string value = decode(m_src.substr(m_pos, end - m_pos));
            m_pos = end + 1;
            node.attributes.emplace_back(attr, value);
        }
        // Content.
        std::string text;
        for (;;) {
            if (m_pos >= m_src.size()) {
                error("missing </" + name + ">");
                return false;
            }
            if (peek("</")) {
                m_pos += 2;
                const std::string closing = readName();
                skipSpace();
                if (!peek(">")) {
                    error("expected '>' in </" + closing + ">");
                    return false;
                }
                ++m_pos;
                if (closing != name) {
                    error("</" + closing + "> does not close <" + name + ">");
                    return false;
                }
                node.text = trimmed(text);
                return true;
            }
            if (peek("<!--")) {
                if (!skipUntil("-->")) error("unclosed comment");
            } else if (peek("<![CDATA[")) {
                m_pos += 9;
                const auto end = m_src.find("]]>", m_pos);
                if (end == std::string_view::npos) {
                    error("unclosed CDATA");
                    return false;
                }
                text.append(m_src.substr(m_pos, end - m_pos));
                m_pos = end + 3;
            } else if (peek("<?")) {
                if (!skipUntil("?>")) error("unclosed <?");
            } else if (peek("<")) {
                Template::Node child;
                if (!parseElement(child)) return false;
                node.children.push_back(std::move(child));
            } else {
                const auto next = m_src.find('<', m_pos);
                const std::size_t end = next == std::string_view::npos ? m_src.size() : next;
                text += decode(m_src.substr(m_pos, end - m_pos));
                m_pos = end;
            }
        }
    }

    std::string_view m_src;
    std::size_t m_pos = 0;
    std::vector<Diagnostic>& m_diags;
};

bool readFile(const std::filesystem::path& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

} // namespace

const std::string* Template::Node::attribute(std::string_view name) const {
    for (const auto& [k, v] : attributes)
        if (k == name) return &v;
    return nullptr;
}

std::shared_ptr<Template> Template::fromString(std::string_view markup, std::filesystem::path baseDirectory) {
    auto asset = std::make_shared<Template>();
    asset->m_base = std::move(baseDirectory);
    asset->load(markup);
    return asset;
}

std::shared_ptr<Template> Template::fromFile(const std::filesystem::path& path) {
    auto asset = std::make_shared<Template>();
    asset->m_path = path;
    asset->m_base = path.parent_path();
    std::string text;
    if (!readFile(path, text)) {
        asset->report(0, 0, "cannot read " + path.string());
        return asset;
    }
    asset->load(text);
    return asset;
}

void Template::report(int line, int column, std::string message) {
    m_diagnostics.push_back({line, column, std::move(message)});
}

void Template::load(std::string_view text) {
    XmlReader reader(text, m_diagnostics);
    Node root;
    if (!reader.parseDocument(root)) return;
    if (root.type != "ui") report(root.line, root.column, "the root element should be <ui>, not <" + root.type + ">");
    for (const auto& a : root.attributes) report(root.line, root.column, "<ui> takes no attributes ('" + a.first + "')");
    m_root = std::move(root);
    resolve(m_root, 0);
}

void Template::resolve(const Node& n, int depth) {
    for (const Node& c : n.children) {
        if (c.type == "style") {
            const std::string* src = c.attribute("src");
            if (!src) {
                report(c.line, c.column, "<style> needs a src attribute");
                continue;
            }
            if (m_sheets.count(*src)) continue;
            auto sheet = StyleSheet::fromFile(m_base / *src);
            for (const Diagnostic& d : sheet->diagnostics())
                report(d.line, d.column, *src + ": " + d.message);
            m_sheets.emplace(*src, std::move(sheet));
        } else if (c.type == "import") {
            const std::string* name = c.attribute("name");
            const std::string* src = c.attribute("src");
            if (!name || !src) {
                report(c.line, c.column, "<import> needs name and src attributes");
                continue;
            }
            if (depth >= kMaxTemplateDepth) {
                report(c.line, c.column, "imports nested too deeply (a file imports itself?)");
                continue;
            }
            auto tpl = std::make_shared<Template>();
            tpl->m_path = m_base / *src;
            tpl->m_base = tpl->m_path.parent_path();
            std::string text;
            if (!readFile(tpl->m_path, text)) {
                report(c.line, c.column, "cannot read import " + tpl->m_path.string());
                continue;
            }
            XmlReader reader(text, tpl->m_diagnostics);
            if (reader.parseDocument(tpl->m_root)) tpl->resolve(tpl->m_root, depth + 1);
            for (const Diagnostic& d : tpl->m_diagnostics) report(d.line, d.column, *src + ": " + d.message);
            m_imports[*name] = std::move(tpl);
        } else {
            resolve(c, depth); // <style> may also appear inside elements
        }
    }
}

std::vector<Diagnostic> Template::instantiate(Widget& parent, const WidgetRegistry* registry) const {
    std::vector<Diagnostic> out;
    instantiateChildren(m_root, parent, registry ? *registry : WidgetRegistry::global(), out, 0);
    return out;
}

std::unique_ptr<Widget> Template::create(const WidgetRegistry* registry, std::vector<Diagnostic>* diagnostics) const {
    auto container = std::make_unique<Widget>();
    auto d = instantiate(*container, registry);
    if (diagnostics) diagnostics->insert(diagnostics->end(), d.begin(), d.end());
    return container;
}

void Template::instantiateChildren(const Node& n, Widget& parent, const WidgetRegistry& reg,
                                          std::vector<Diagnostic>& out, int depth) const {
    for (const Node& c : n.children) {
        if (c.type == "style") {
            if (const std::string* src = c.attribute("src"))
                if (const auto it = m_sheets.find(*src); it != m_sheets.end()) parent.addStyleSheet(it->second);
            continue;
        }
        if (c.type == "import" || c.type == "set") continue;

        if (c.type == "use") {
            const std::string* name = c.attribute("template");
            const auto it = name ? m_imports.find(*name) : m_imports.end();
            if (it == m_imports.end()) {
                out.push_back({c.line, c.column, "unknown template '" + (name ? *name : std::string()) + "'"});
                continue;
            }
            if (depth >= kMaxTemplateDepth) {
                out.push_back({c.line, c.column, "imports nested too deeply"});
                continue;
            }
            Widget& container = parent.append(std::make_unique<Widget>());
            it->second->instantiateChildren(it->second->m_root, container, reg, out, depth + 1);
            std::vector<std::pair<std::string, std::string>> attrs;
            for (const auto& a : c.attributes)
                if (a.first != "template") attrs.push_back(a);
            std::vector<std::string> errors;
            reg.setAttributes(container, attrs, &errors);
            for (const Node& o : c.children) {
                if (o.type != "set") {
                    out.push_back({o.line, o.column, "only <set> may appear inside <use>, not <" + o.type + ">"});
                    continue;
                }
                const std::string* target = o.attribute("target");
                if (!target) {
                    out.push_back({o.line, o.column, "<set> needs a target attribute (an element name)"});
                    continue;
                }
                std::vector<std::pair<std::string, std::string>> overrides;
                for (const auto& a : o.attributes)
                    if (a.first != "target") overrides.push_back(a);
                container.forEach([&](Widget& e) {
                    if (&e != &container && e.name() == *target) reg.setAttributes(e, overrides, &errors);
                });
            }
            for (std::string& e : errors) out.push_back({c.line, c.column, std::move(e)});
            continue;
        }

        std::unique_ptr<Widget> e = reg.create(c.type);
        if (!e) {
            out.push_back({c.line, c.column, "unknown element type <" + c.type + ">"});
            continue;
        }
        std::vector<std::string> errors;
        // `src` on an element (an Image's file) is relative to this markup file, like imports.
        auto attrs = c.attributes;
        for (auto& [attrName, value] : attrs)
            if (attrName == "src" && !m_base.empty() && std::filesystem::path(value).is_relative())
                value = (m_base / value).lexically_normal().string();
        reg.setAttributes(*e, attrs, &errors);
        if (!c.text.empty() && !c.attribute("text")) {
            std::string err;
            if (!reg.setAttribute(*e, "text", c.text, &err)) errors.push_back("text content: " + err);
        }
        for (std::string& msg : errors) out.push_back({c.line, c.column, std::move(msg)});
        Widget& added = parent.append(std::move(e));
        instantiateChildren(c, added.contentContainer(), reg, out, depth); // e.g. a ScrollView's content
    }
}

} // namespace knit::retained
