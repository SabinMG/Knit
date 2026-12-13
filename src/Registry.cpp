#include "knit/retained/Registry.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "knit/retained/Widgets.hpp"
#include "knit/retained/StyleSheet.hpp"

namespace knit::retained {

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool parseBool(std::string_view v, bool& out, std::string* error) {
    const std::string l = lower(v);
    if (l == "true" || l == "1" || l == "yes") { out = true; return true; }
    if (l == "false" || l == "0" || l == "no") { out = false; return true; }
    if (error) *error = "expected true or false, got '" + std::string(v) + "'";
    return false;
}

bool parseFloat(std::string_view v, float& out, std::string* error) {
    const std::string s(v);
    char* end = nullptr;
    out = std::strtof(s.c_str(), &end);
    if (s.empty() || end != s.c_str() + s.size()) {
        if (error) *error = "expected a number, got '" + s + "'";
        return false;
    }
    return true;
}

} // namespace

WidgetRegistry::WidgetRegistry() {
    // ---- Common attributes ---------------------------------------------------------------------
    m_common["name"] = {[](Widget& e, std::string_view v, std::string*) { e.setName(std::string(v)); return true; }, 0};
    m_common["class"] = {[](Widget& e, std::string_view v, std::string*) {
                             std::size_t i = 0;
                             while (i < v.size()) {
                                 while (i < v.size() && std::isspace(static_cast<unsigned char>(v[i]))) ++i;
                                 std::size_t j = i;
                                 while (j < v.size() && !std::isspace(static_cast<unsigned char>(v[j]))) ++j;
                                 if (j > i) e.addClass(v.substr(i, j - i));
                                 i = j;
                             }
                             return true;
                         },
                         0};
    m_common["style"] = {[](Widget& e, std::string_view v, std::string* error) {
                             std::vector<Diagnostic> diags;
                             Style s = e.inlineStyle();
                             parseInlineStyle(s, v, &diags);
                             e.style() = s;
                             if (!diags.empty() && error) *error = diags.front().message;
                             return diags.empty();
                         },
                         0};
    m_common["bind"] = {[](Widget& e, std::string_view v, std::string*) { e.setBindPath(std::string(v)); return true; }, 0};
    m_common["enabled"] = {[](Widget& e, std::string_view v, std::string* err) {
                               bool b = true;
                               if (!parseBool(v, b, err)) return false;
                               e.setEnabled(b);
                               return true;
                           },
                           0};
    m_common["focusable"] = {[](Widget& e, std::string_view v, std::string* err) {
                                 bool b = false;
                                 if (!parseBool(v, b, err)) return false;
                                 e.setFocusable(b);
                                 return true;
                             },
                             0};

    // ---- Built-in types ------------------------------------------------------------------------
    add<Widget>("Widget");
    auto text = [](auto& e, std::string_view v, std::string*) {
        e.setText(std::string(v));
        return true;
    };
    add<Label>("Label").attribute<Label>("text", text);
    add<Image>("Image").attribute<Image>("src", [](Image& i, std::string_view v, std::string*) {
        i.setSource(std::filesystem::path(std::string(v)));
        return true;
    });
    add<Button>("Button").attribute<Button>("text", text);
    add<Toggle>("Toggle")
        .attribute<Toggle>("label", text)
        .attribute<Toggle>("text", text)
        .attribute<Toggle>("value", [](Toggle& t, std::string_view v, std::string* err) {
            bool b = false;
            if (!parseBool(v, b, err)) return false;
            t.setValue(b, false);
            return true;
        });
    add<Slider>("Slider")
        .attribute<Slider>("min", [](Slider& s, std::string_view v, std::string* err) {
            float f = 0;
            if (!parseFloat(v, f, err)) return false;
            s.setRange(f, s.max());
            return true;
        }, -1)
        .attribute<Slider>("max", [](Slider& s, std::string_view v, std::string* err) {
            float f = 0;
            if (!parseFloat(v, f, err)) return false;
            s.setRange(s.min(), f);
            return true;
        }, -1)
        .attribute<Slider>("value", [](Slider& s, std::string_view v, std::string* err) {
            float f = 0;
            if (!parseFloat(v, f, err)) return false;
            s.setValue(f, false);
            return true;
        });
    auto fieldValue = [](TextField& f, std::string_view v, std::string*) {
        f.setValue(std::string(v), false);
        return true;
    };
    auto placeholder = [](TextField& f, std::string_view v, std::string*) {
        f.setPlaceholder(std::string(v));
        return true;
    };
    add<ScrollView>("ScrollView");
    add<TextField>("TextField")
        .attribute<TextField>("value", fieldValue)
        .attribute<TextField>("placeholder", placeholder);
}

WidgetRegistry& WidgetRegistry::global() {
    static WidgetRegistry registry;
    return registry;
}

WidgetType& WidgetRegistry::add(std::string name, std::function<std::unique_ptr<Widget>()> create) {
    WidgetType& t = m_types[name];
    t.name = std::move(name);
    t.create = std::move(create);
    return t;
}

const WidgetType* WidgetRegistry::find(std::string_view name) const {
    const auto it = m_types.find(name);
    return it == m_types.end() ? nullptr : &it->second;
}

std::unique_ptr<Widget> WidgetRegistry::create(std::string_view name) const {
    const WidgetType* t = find(name);
    return t && t->create ? t->create() : nullptr;
}

const WidgetType::Attribute* WidgetRegistry::attributeOf(const Widget& e, std::string_view name) const {
    if (const auto it = m_common.find(name); it != m_common.end()) return &it->second;
    if (const WidgetType* t = find(e.typeName()))
        if (const auto it = t->attributes.find(name); it != t->attributes.end()) return &it->second;
    return nullptr;
}

bool WidgetRegistry::setAttribute(Widget& e, std::string_view name, std::string_view value, std::string* error) const {
    const WidgetType::Attribute* a = attributeOf(e, name);
    if (!a) {
        if (error) *error = "unknown attribute '" + std::string(name) + "' on " + std::string(e.typeName());
        return false;
    }
    std::string err;
    if (a->set(e, value, &err)) return true;
    if (error) *error = "attribute '" + std::string(name) + "' on " + std::string(e.typeName()) + ": " +
                        (err.empty() ? "invalid value '" + std::string(value) + "'" : err);
    return false;
}

void WidgetRegistry::setAttributes(Widget& e, const std::vector<std::pair<std::string, std::string>>& attrs,
                                    std::vector<std::string>* errors) const {
    std::vector<std::size_t> idx(attrs.size());
    for (std::size_t i = 0; i < idx.size(); ++i) idx[i] = i;
    auto orderOf = [&](std::size_t i) {
        const WidgetType::Attribute* a = attributeOf(e, attrs[i].first);
        return a ? a->order : 0;
    };
    std::stable_sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) { return orderOf(a) < orderOf(b); });
    for (std::size_t i : idx) {
        std::string err;
        if (!setAttribute(e, attrs[i].first, attrs[i].second, &err) && errors) errors->push_back(err);
    }
}

} // namespace knit::retained
