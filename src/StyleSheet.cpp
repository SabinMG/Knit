// Style sheets (a CSS subset): selectors (parse, match, specificity) and the sheet parser.

#include "knit/retained/StyleSheet.hpp"

#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>

#include "knit/retained/Document.hpp"

namespace knit::retained {

namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

bool identChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_'; }

bool matchSimple(const SimpleSelector& s, const Widget& e) {
    if (!s.type.empty() && s.type != "*" && e.typeName() != s.type) return false;
    if (!s.name.empty() && e.name() != s.name) return false;
    for (const std::string& c : s.classes)
        if (!e.hasClass(c)) return false;
    if ((e.pseudoState() & s.states) != s.states) return false;
    if (s.root && !(e.parent() == nullptr && e.document() && &e.document()->root() == &e)) return false;
    return true;
}

/// Does parts[0..=i] match with parts[i] at `e`? (right to left, backtracking on descendants)
bool matchFrom(const Selector& sel, std::size_t i, const Widget& e) {
    if (!matchSimple(sel.parts[i], e)) return false;
    if (i == 0) return true;
    if (sel.combinators[i - 1] == Selector::Combinator::Child)
        return e.parent() && matchFrom(sel, i - 1, *e.parent());
    for (const Widget* a = e.parent(); a; a = a->parent())
        if (matchFrom(sel, i - 1, *a)) return true;
    return false;
}

/// 1-based line and column of `offset` in `text`.
void position(std::string_view text, std::size_t offset, int& line, int& column) {
    line = 1;
    column = 1;
    for (std::size_t i = 0; i < offset && i < text.size(); ++i) {
        if (text[i] == '\n') { ++line; column = 1; }
        else ++column;
    }
}

/// Blanks out /* comments */ (newlines kept, so positions stay valid).
std::string stripComments(std::string_view in) {
    std::string out(in);
    for (std::size_t i = 0; i + 1 < out.size(); ++i) {
        if (out[i] == '/' && out[i + 1] == '*') {
            std::size_t j = i;
            while (j < out.size() && !(out[j] == '*' && j + 1 < out.size() && out[j + 1] == '/')) {
                if (out[j] != '\n') out[j] = ' ';
                ++j;
            }
            if (j < out.size()) out[j] = out[j + 1] = ' ';
            i = j;
        }
    }
    return out;
}

} // namespace

// ---- Selector ----------------------------------------------------------------------------------

int Selector::specificity() const {
    int ids = 0, classes = 0, types = 0;
    for (const SimpleSelector& p : parts) {
        if (!p.name.empty()) ++ids;
        classes += static_cast<int>(p.classes.size());
        for (unsigned bit = 1; bit < 256; bit <<= 1)
            if ((static_cast<unsigned>(p.states) & bit) != 0) ++classes;
        if (p.root) ++classes;
        if (!p.type.empty() && p.type != "*") ++types;
    }
    return ids * 10000 + classes * 100 + types;
}

bool Selector::matches(const Widget& e) const { return !parts.empty() && matchFrom(*this, parts.size() - 1, e); }

bool Selector::parse(std::string_view text, Selector& out, std::string* error) {
    auto fail = [&](std::string msg) {
        if (error) *error = std::move(msg);
        return false;
    };
    out = {};
    text = trim(text);
    if (text.empty()) return fail("empty selector");

    std::size_t i = 0;
    bool pendingDescendant = false, pendingChild = false;
    while (i < text.size()) {
        const char c = text[i];
        if (std::isspace(static_cast<unsigned char>(c))) {
            pendingDescendant = true;
            ++i;
            continue;
        }
        if (c == '>') {
            if (out.parts.empty() || pendingChild) return fail("misplaced '>'");
            pendingChild = true;
            ++i;
            continue;
        }
        // A compound selector.
        if (!out.parts.empty()) {
            out.combinators.push_back(pendingChild ? Combinator::Child : Combinator::Descendant);
        } else if (pendingChild) {
            return fail("selector starts with '>'");
        }
        pendingDescendant = pendingChild = false;
        SimpleSelector s;
        bool any = false;
        while (i < text.size() && !std::isspace(static_cast<unsigned char>(text[i])) && text[i] != '>') {
            const char k = text[i];
            auto readIdent = [&](std::size_t from) {
                std::size_t j = from;
                while (j < text.size() && identChar(text[j])) ++j;
                return j;
            };
            if (k == '*') {
                s.type = "*";
                ++i;
            } else if (k == '#' || k == '.' || k == ':') {
                const std::size_t end = readIdent(i + 1);
                const std::string ident(text.substr(i + 1, end - i - 1));
                if (ident.empty()) return fail(std::string("expected a name after '") + k + "'");
                if (k == '#') s.name = ident;
                else if (k == '.') s.classes.push_back(ident);
                else if (ident == "hover") s.states = s.states | PseudoState::Hover;
                else if (ident == "active") s.states = s.states | PseudoState::Active;
                else if (ident == "focus") s.states = s.states | PseudoState::Focus;
                else if (ident == "disabled") s.states = s.states | PseudoState::Disabled;
                else if (ident == "checked") s.states = s.states | PseudoState::Checked;
                else if (ident == "root") s.root = true;
                else return fail("unsupported pseudo-class ':" + ident + "'");
                i = end;
            } else if (identChar(k)) {
                if (any) return fail("type name must come first in '" + std::string(text) + "'");
                std::size_t end = readIdent(i);
                s.type = std::string(text.substr(i, end - i));
                i = end;
            } else {
                return fail(std::string("unexpected '") + k + "' in selector");
            }
            any = true;
        }
        out.parts.push_back(std::move(s));
    }
    if (pendingChild) return fail("selector ends with '>'");
    (void)pendingDescendant;
    return true;
}

// ---- StyleSheet --------------------------------------------------------------------------------

std::shared_ptr<StyleSheet> StyleSheet::fromString(std::string_view css) {
    auto sheet = std::make_shared<StyleSheet>();
    sheet->parse(css);
    return sheet;
}

std::shared_ptr<StyleSheet> StyleSheet::fromFile(const std::filesystem::path& path) {
    auto sheet = std::make_shared<StyleSheet>();
    sheet->m_path = path;
    sheet->m_mtime = {};
    if (!sheet->reloadIfChanged()) {
        sheet->m_diagnostics.push_back({0, 0, "cannot read " + path.string()});
    }
    return sheet;
}

bool StyleSheet::reloadIfChanged() {
    if (m_path.empty()) return false;
    std::error_code ec;
    const auto mtime = std::filesystem::last_write_time(m_path, ec);
    if (ec || mtime == m_mtime) return false;
    std::ifstream in(m_path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    m_mtime = mtime;
    parse(ss.str());
    return true;
}

Style& StyleSheet::rule(std::string_view selector) {
    Selector sel;
    std::string error;
    if (!Selector::parse(selector, sel, &error)) throw std::invalid_argument("StyleSheet::rule: " + error);
    StyleRule r;
    r.specificity = sel.specificity();
    r.selector = std::move(sel);
    r.order = m_rules.size();
    m_rules.push_back(std::move(r));
    bump();
    return m_rules.back().declarations;
}

void StyleSheet::parse(std::string_view input) {
    m_rules.clear();
    m_diagnostics.clear();
    bump();
    const std::string text = stripComments(input);
    const std::string_view src = text;

    auto report = [&](std::size_t offset, std::string msg) {
        Diagnostic d;
        position(src, offset, d.line, d.column);
        d.message = std::move(msg);
        m_diagnostics.push_back(std::move(d));
    };

    std::size_t i = 0;
    while (i < src.size()) {
        while (i < src.size() && std::isspace(static_cast<unsigned char>(src[i]))) ++i;
        if (i >= src.size()) break;
        if (src[i] == '@') { // statement at-rules (`@import "x";`) end at ';' and have no block
            const std::size_t semi = src.find(';', i), brace = src.find('{', i);
            if (semi != std::string_view::npos && (brace == std::string_view::npos || semi < brace)) {
                report(i, "at-rules are not supported: " + std::string(trim(src.substr(i, semi - i))));
                i = semi + 1;
                continue;
            }
        }
        const std::size_t open = src.find('{', i);
        if (open == std::string_view::npos) {
            report(i, "expected '{'");
            break;
        }
        const std::size_t close = src.find('}', open);
        if (close == std::string_view::npos) {
            report(open, "missing '}'");
            break;
        }
        const std::string_view prelude = trim(src.substr(i, open - i));
        const std::string_view body = src.substr(open + 1, close - open - 1);
        const std::size_t bodyOffset = open + 1;
        const std::size_t preludeOffset = i;
        i = close + 1;

        if (!prelude.empty() && prelude[0] == '@') {
            report(preludeOffset, "at-rules are not supported: " + std::string(prelude));
            continue;
        }

        // Declarations, shared by every selector of the list.
        StyleRule proto;
        std::size_t d = 0;
        while (d < body.size()) {
            std::size_t end = body.find(';', d);
            if (end == std::string_view::npos) end = body.size();
            const std::string_view decl = body.substr(d, end - d);
            const std::size_t declOffset = bodyOffset + d;
            d = end + 1;
            if (trim(decl).empty()) continue;
            const std::size_t colon = decl.find(':');
            if (colon == std::string_view::npos) {
                report(declOffset, "expected 'name: value' in '" + std::string(trim(decl)) + "'");
                continue;
            }
            const std::string name(trim(decl.substr(0, colon)));
            const std::string value(trim(decl.substr(colon + 1)));
            if (name.rfind("--", 0) == 0) {
                proto.customProperties.emplace_back(name, value);
            } else if (value.find("var(") != std::string::npos) {
                // Check the property exists now; the value is resolved per element.
                if (!isStyleProperty(name)) {
                    report(declOffset, "unknown property '" + name + "'");
                    continue;
                }
                proto.deferred.emplace_back(name, value);
            } else {
                std::string error;
                if (!setStyleProperty(proto.declarations, name, value, &error)) report(declOffset, error);
            }
        }

        // One rule per selector in the comma list.
        std::size_t s = 0;
        while (s <= prelude.size()) {
            std::size_t comma = prelude.find(',', s);
            if (comma == std::string_view::npos) comma = prelude.size();
            const std::string_view one = prelude.substr(s, comma - s);
            s = comma + 1;
            Selector sel;
            std::string error;
            if (!Selector::parse(one, sel, &error)) {
                report(preludeOffset, error);
                continue;
            }
            StyleRule r = proto;
            r.specificity = sel.specificity();
            r.selector = std::move(sel);
            r.order = m_rules.size();
            m_rules.push_back(std::move(r));
        }
    }
}

void parseInlineStyle(Style& style, std::string_view declarations, std::vector<Diagnostic>* diagnostics) {
    std::size_t d = 0;
    while (d < declarations.size()) {
        std::size_t end = declarations.find(';', d);
        if (end == std::string_view::npos) end = declarations.size();
        const std::string_view decl = trim(declarations.substr(d, end - d));
        d = end + 1;
        if (decl.empty()) continue;
        const std::size_t colon = decl.find(':');
        std::string error;
        if (colon == std::string_view::npos) error = "expected 'name: value' in '" + std::string(decl) + "'";
        else setStyleProperty(style, decl.substr(0, colon), decl.substr(colon + 1), &error);
        if (!error.empty() && diagnostics) diagnostics->push_back({0, 0, error});
    }
}

} // namespace knit::retained
