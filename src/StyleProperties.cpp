// Style values: parsing CSS property values by name (used by style sheets, inline styles, markup and
// the Python bindings), shorthands and var() substitution.

#include <array>
#include <cctype>
#include <charconv>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "knit/retained/StyleSheet.hpp"

namespace knit::retained {

namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

/// Splits on whitespace, keeping `fn(...)` groups together.
std::vector<std::string_view> splitValues(std::string_view s) {
    std::vector<std::string_view> out;
    std::size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        if (i >= s.size()) break;
        const std::size_t start = i;
        int depth = 0;
        while (i < s.size() && (depth > 0 || !std::isspace(static_cast<unsigned char>(s[i])))) {
            if (s[i] == '(') ++depth;
            else if (s[i] == ')') --depth;
            ++i;
        }
        out.push_back(s.substr(start, i - start));
    }
    return out;
}

bool parseNumber(std::string_view s, float& out, std::string_view& unit) {
    s = trim(s);
    if (s.empty()) return false;
    std::size_t i = 0;
    if (s[i] == '+' || s[i] == '-') ++i;
    bool digits = false;
    while (i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) || s[i] == '.')) {
        digits = digits || s[i] != '.';
        ++i;
    }
    if (!digits) return false;
    // std::from_chars for float is not on every standard library yet; strtof on a copy.
    const std::string num(s.substr(0, i));
    char* end = nullptr;
    out = std::strtof(num.c_str(), &end);
    if (end != num.c_str() + num.size()) return false;
    unit = s.substr(i);
    return true;
}

// ---- Typed value parsers -------------------------------------------------------------------

bool parse(std::string_view s, float& out) {
    std::string_view unit;
    if (!parseNumber(s, out, unit)) return false;
    return unit.empty() || unit == "px";
}

bool parse(std::string_view s, Length& out) {
    const std::string v = lower(trim(s));
    if (v == "auto") { out = Length::autoLength(); return true; }
    if (v == "none") { out = Length::none(); return true; }
    float f = 0;
    std::string_view unit;
    if (!parseNumber(v, f, unit)) return false;
    if (unit.empty() || unit == "px") { out = Length::px(f); return true; }
    if (unit == "%") { out = Length::percent(f); return true; }
    return false;
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool parse(std::string_view s, Color& out) {
    const std::string v = lower(trim(s));
    if (!v.empty() && v[0] == '#') {
        const std::string_view h = std::string_view(v).substr(1);
        for (char c : h)
            if (hexDigit(c) < 0) return false;
        auto byte = [&](std::size_t i) { return static_cast<std::uint8_t>(hexDigit(h[i]) * 16 + hexDigit(h[i + 1])); };
        auto nib = [&](std::size_t i) { return static_cast<std::uint8_t>(hexDigit(h[i]) * 17); };
        if (h.size() == 3 || h.size() == 4) {
            out = {nib(0), nib(1), nib(2), h.size() == 4 ? nib(3) : std::uint8_t{255}};
            return true;
        }
        if (h.size() == 6 || h.size() == 8) {
            out = {byte(0), byte(2), byte(4), h.size() == 8 ? byte(6) : std::uint8_t{255}};
            return true;
        }
        return false;
    }
    if (v.rfind("rgb", 0) == 0) {
        const auto open = v.find('('), close = v.rfind(')');
        if (open == std::string::npos || close == std::string::npos || close < open) return false;
        std::string inner = v.substr(open + 1, close - open - 1);
        for (char& c : inner)
            if (c == ',') c = ' ';
        const auto parts = splitValues(inner);
        const bool alpha = v.rfind("rgba", 0) == 0;
        if (parts.size() != (alpha ? 4u : 3u)) return false;
        float c[4] = {0, 0, 0, 1};
        for (std::size_t i = 0; i < parts.size(); ++i) {
            std::string_view unit;
            if (!parseNumber(parts[i], c[i], unit) || !unit.empty()) return false;
        }
        auto ch = [](float f) { return static_cast<std::uint8_t>(f < 0 ? 0 : f > 255 ? 255 : f + 0.5f); };
        out = {ch(c[0]), ch(c[1]), ch(c[2]), ch(c[3] * 255.0f)};
        return true;
    }
    static const std::unordered_map<std::string, Color> named = {
        {"transparent", {0, 0, 0, 0}},      {"clear", {0, 0, 0, 0}},
        {"black", {0, 0, 0, 255}},          {"white", {255, 255, 255, 255}},
        {"red", {255, 0, 0, 255}},          {"green", {0, 255, 0, 255}},
        {"blue", {0, 0, 255, 255}},         {"yellow", {255, 235, 4, 255}},
        {"cyan", {0, 255, 255, 255}},       {"magenta", {255, 0, 255, 255}},
        {"gray", {128, 128, 128, 255}},     {"grey", {128, 128, 128, 255}},
        {"orange", {255, 165, 0, 255}},     {"purple", {128, 0, 128, 255}},
    };
    const auto it = named.find(v);
    if (it == named.end()) return false;
    out = it->second;
    return true;
}

template <class E, std::size_t N>
bool parseEnum(std::string_view s, E& out, const std::array<std::pair<const char*, E>, N>& table) {
    const std::string v = lower(trim(s));
    for (const auto& [name, value] : table)
        if (v == name) { out = value; return true; }
    return false;
}

bool parse(std::string_view s, FlexDirection& out) {
    static constexpr std::array<std::pair<const char*, FlexDirection>, 4> t{{
        {"column", FlexDirection::Column}, {"column-reverse", FlexDirection::ColumnReverse},
        {"row", FlexDirection::Row}, {"row-reverse", FlexDirection::RowReverse}}};
    return parseEnum(s, out, t);
}
bool parse(std::string_view s, Justify& out) {
    static constexpr std::array<std::pair<const char*, Justify>, 6> t{{
        {"flex-start", Justify::FlexStart}, {"flex-end", Justify::FlexEnd}, {"center", Justify::Center},
        {"space-between", Justify::SpaceBetween}, {"space-around", Justify::SpaceAround}, {"space-evenly", Justify::SpaceEvenly}}};
    return parseEnum(s, out, t);
}
bool parse(std::string_view s, Align& out) {
    static constexpr std::array<std::pair<const char*, Align>, 5> t{{
        {"auto", Align::Auto}, {"flex-start", Align::FlexStart}, {"flex-end", Align::FlexEnd},
        {"center", Align::Center}, {"stretch", Align::Stretch}}};
    return parseEnum(s, out, t);
}
bool parse(std::string_view s, Position& out) {
    static constexpr std::array<std::pair<const char*, Position>, 2> t{{{"relative", Position::Relative}, {"absolute", Position::Absolute}}};
    return parseEnum(s, out, t);
}
bool parse(std::string_view s, Display& out) {
    static constexpr std::array<std::pair<const char*, Display>, 2> t{{{"flex", Display::Flex}, {"none", Display::None}}};
    return parseEnum(s, out, t);
}
bool parse(std::string_view s, Visibility& out) {
    static constexpr std::array<std::pair<const char*, Visibility>, 2> t{{{"visible", Visibility::Visible}, {"hidden", Visibility::Hidden}}};
    return parseEnum(s, out, t);
}
bool parse(std::string_view s, Overflow& out) {
    static constexpr std::array<std::pair<const char*, Overflow>, 2> t{{{"visible", Overflow::Visible}, {"hidden", Overflow::Hidden}}};
    return parseEnum(s, out, t);
}
bool parse(std::string_view s, WhiteSpace& out) {
    static constexpr std::array<std::pair<const char*, WhiteSpace>, 2> t{{{"normal", WhiteSpace::Normal}, {"nowrap", WhiteSpace::NoWrap}}};
    return parseEnum(s, out, t);
}
bool parse(std::string_view s, ObjectFit& out) {
    static constexpr std::array<std::pair<const char*, ObjectFit>, 5> t{{{"fill", ObjectFit::Fill},
                                                                          {"contain", ObjectFit::Contain},
                                                                          {"cover", ObjectFit::Cover},
                                                                          {"none", ObjectFit::None},
                                                                          {"scale-down", ObjectFit::ScaleDown}}};
    return parseEnum(s, out, t);
}
bool parse(std::string_view s, FontWeight& out) {
    static constexpr std::array<std::pair<const char*, FontWeight>, 2> t{{{"normal", FontWeight::Normal}, {"bold", FontWeight::Bold}}};
    if (parseEnum(s, out, t)) return true;
    const std::string digits(s);
    char* end = nullptr;
    const long w = std::strtol(digits.c_str(), &end, 10);
    if (digits.empty() || *end != '\0' || w < 1 || w > 1000) return false;
    out = static_cast<FontWeight>(w);
    return true;
}
bool parse(std::string_view s, FontStyle& out) {
    static constexpr std::array<std::pair<const char*, FontStyle>, 3> t{{
        {"normal", FontStyle::Normal}, {"italic", FontStyle::Italic}, {"oblique", FontStyle::Italic}}};
    return parseEnum(s, out, t);
}
bool parse(std::string_view s, TextAlign& out) {
    static constexpr std::array<std::pair<const char*, TextAlign>, 5> t{{
        {"left", TextAlign::Left}, {"center", TextAlign::Center}, {"right", TextAlign::Right},
        {"start", TextAlign::Left}, {"end", TextAlign::Right}}};
    return parseEnum(s, out, t);
}
bool parse(std::string_view s, VerticalAlign& out) {
    static constexpr std::array<std::pair<const char*, VerticalAlign>, 3> t{{
        {"top", VerticalAlign::Top}, {"middle", VerticalAlign::Middle}, {"bottom", VerticalAlign::Bottom}}};
    return parseEnum(s, out, t);
}
bool parse(std::string_view s, PointerEvents& out) {
    static constexpr std::array<std::pair<const char*, PointerEvents>, 2> t{{{"auto", PointerEvents::Auto}, {"none", PointerEvents::None}}};
    return parseEnum(s, out, t);
}

// ---- Property table ---------------------------------------------------------------------------

using Setter = std::function<bool(Style&, std::string_view)>;

template <class T>
Setter setterFor(std::optional<T> Style::*member) {
    return [member](Style& s, std::string_view v) {
        T value{};
        if (!parse(v, value)) return false;
        s.*member = value;
        return true;
    };
}

/// CSS box shorthand: 1–4 values → top, right, bottom, left.
template <class T>
Setter boxShorthand(std::optional<T> Style::*top, std::optional<T> Style::*right, std::optional<T> Style::*bottom,
                    std::optional<T> Style::*left) {
    return [=](Style& s, std::string_view v) {
        const auto parts = splitValues(v);
        if (parts.empty() || parts.size() > 4) return false;
        T vals[4]{};
        for (std::size_t i = 0; i < parts.size(); ++i)
            if (!parse(parts[i], vals[i])) return false;
        const T t = vals[0];
        const T r = parts.size() > 1 ? vals[1] : t;
        const T b = parts.size() > 2 ? vals[2] : t;
        const T l = parts.size() > 3 ? vals[3] : r;
        s.*top = t;
        s.*right = r;
        s.*bottom = b;
        s.*left = l;
        return true;
    };
}

const std::unordered_map<std::string, Setter>& properties() {
    static const std::unordered_map<std::string, Setter> table = [] {
        std::unordered_map<std::string, Setter> t;
#define KNIT_X(Type, member, name, def, inherited, layout) t.emplace(name, setterFor(&Style::member));
        KNIT_STYLE_PROPERTIES(KNIT_X)
#undef KNIT_X
        t.emplace("margin", boxShorthand(&Style::marginTop, &Style::marginRight, &Style::marginBottom, &Style::marginLeft));
        t.emplace("padding", boxShorthand(&Style::paddingTop, &Style::paddingRight, &Style::paddingBottom, &Style::paddingLeft));
        t.emplace("border-width", boxShorthand(&Style::borderTopWidth, &Style::borderRightWidth, &Style::borderBottomWidth,
                                               &Style::borderLeftWidth));
        // border-radius: top-left, top-right, bottom-right, bottom-left (same 1–4 rule).
        t.emplace("border-radius", boxShorthand(&Style::borderTopLeftRadius, &Style::borderTopRightRadius,
                                                &Style::borderBottomRightRadius, &Style::borderBottomLeftRadius));
        t.emplace("gap", [](Style& s, std::string_view v) { // row-gap [column-gap]
            const auto parts = splitValues(v);
            float r = 0, c = 0;
            if (parts.empty() || parts.size() > 2 || !parse(parts[0], r)) return false;
            c = r;
            if (parts.size() == 2 && !parse(parts[1], c)) return false;
            s.rowGap = r;
            s.columnGap = c;
            return true;
        });
        t.emplace("flex", [](Style& s, std::string_view v) { // grow [shrink] [basis] | none | auto
            const std::string lv = lower(trim(v));
            if (lv == "none") { s.setFlex(0, 0, Length::autoLength()); return true; }
            if (lv == "auto") { s.setFlex(1, 1, Length::autoLength()); return true; }
            const auto parts = splitValues(v);
            if (parts.empty() || parts.size() > 3) return false;
            float grow = 0, shrink = 1;
            Length basis = Length::px(0); // CSS: `flex: 1` means basis 0
            if (!parse(parts[0], grow)) return false;
            if (parts.size() > 1 && !parse(parts[1], shrink)) {
                if (parts.size() != 2 || !parse(parts[1], basis)) return false;
            } else if (parts.size() > 2 && !parse(parts[2], basis)) {
                return false;
            }
            s.setFlex(grow, shrink, basis);
            return true;
        });
        return t;
    }();
    return table;
}

/// Replaces every var(--name[, fallback]) in `value`. Returns false when a variable is
/// missing and has no fallback.
bool substituteVars(std::string_view value, const CustomProperties* vars, std::string& out, std::string* error, int depth = 0) {
    out.clear();
    std::size_t i = 0;
    while (i < value.size()) {
        const std::size_t at = value.find("var(", i);
        if (at == std::string_view::npos) {
            out.append(value.substr(i));
            break;
        }
        out.append(value.substr(i, at - i));
        std::size_t j = at + 4;
        int nest = 1;
        while (j < value.size() && nest > 0) {
            if (value[j] == '(') ++nest;
            else if (value[j] == ')') --nest;
            if (nest > 0) ++j;
        }
        if (nest != 0) {
            if (error) *error = "unclosed var(";
            return false;
        }
        const std::string_view inner = value.substr(at + 4, j - at - 4);
        const std::size_t comma = inner.find(',');
        const std::string_view name = trim(inner.substr(0, comma));
        const std::optional<std::string_view> fallback =
            comma == std::string_view::npos ? std::nullopt : std::optional(trim(inner.substr(comma + 1)));
        std::string_view replacement;
        if (vars) {
            const auto it = vars->find(name);
            if (it != vars->end()) replacement = it->second;
        }
        if (replacement.empty()) {
            if (!fallback) {
                if (error) *error = "undefined variable " + std::string(name);
                return false;
            }
            replacement = *fallback;
        }
        if (replacement.find("var(") != std::string_view::npos) { // variables referring to variables
            if (depth > 8) {
                if (error) *error = "var() nesting too deep (cycle?)";
                return false;
            }
            std::string nested;
            if (!substituteVars(replacement, vars, nested, error, depth + 1)) return false;
            out += nested;
        } else {
            out.append(replacement);
        }
        i = j + 1;
    }
    return true;
}

} // namespace

bool isStyleProperty(std::string_view name) { return properties().count(lower(trim(name))) != 0; }

bool setStyleProperty(Style& style, std::string_view name, std::string_view value, std::string* error,
                      const CustomProperties* vars) {
    const std::string key = lower(trim(name));
    const auto& table = properties();
    const auto it = table.find(key);
    if (it == table.end()) {
        if (error) *error = "unknown property '" + key + "'";
        return false;
    }
    std::string substituted;
    if (value.find("var(") != std::string_view::npos) {
        if (!substituteVars(value, vars, substituted, error)) return false;
        value = substituted;
    }
    Style candidate = style; // apply to a copy so a bad shorthand leaves `style` untouched
    if (!it->second(candidate, trim(value))) {
        if (error) *error = "invalid value '" + std::string(trim(value)) + "' for " + key;
        return false;
    }
    style = candidate;
    return true;
}

} // namespace knit::retained
