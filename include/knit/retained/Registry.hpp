#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "knit/retained/Widget.hpp"

namespace knit::retained {

/// Sets one attribute from text. Returns false (and may set `error`) for a bad value.
using AttributeSetter = std::function<bool(Widget&, std::string_view value, std::string* error)>;

/// What the registry knows about one element type: how to create it and which attributes it
/// takes (beyond the common ones every element has).
struct WidgetType {
    std::string name;
    std::function<std::unique_ptr<Widget>()> create;
    struct Attribute {
        AttributeSetter set;
        int order = 0; ///< lower runs first when several are applied together (e.g. a slider's min/max before its value)
    };
    std::map<std::string, Attribute, std::less<>> attributes;

    /// Adds an attribute for elements of type T:
    ///     .attribute<Slider>("value", [](Slider& s, std::string_view v, std::string* err) { ... })
    template <class T>
    WidgetType& attribute(std::string attrName, std::function<bool(T&, std::string_view, std::string*)> set, int order = 0) {
        attributes[std::move(attrName)] = {[set = std::move(set)](Widget& e, std::string_view v, std::string* err) {
                                               auto* t = dynamic_cast<T*>(&e);
                                               return t && set(*t, v, err);
                                           },
                                           order};
        return *this;
    }
};

/// Widget types by name: how markup (.kui) and scripts (Python) create elements and set their
/// attributes. The built-in types are registered up front; add your own to use them in markup:
///     WidgetRegistry::global().add<ColorSwatch>("ColorSwatch")
///         .attribute<ColorSwatch>("color", [](ColorSwatch& s, std::string_view v, std::string*) { ... });
///
/// Every type also takes the common attributes: name, class (space-separated), style (inline
/// CSS declarations), enabled, focusable, bind (a property path for Widget::bindTree).
class WidgetRegistry {
public:
    WidgetRegistry();
    /// The registry markup and Widget::setAttribute use.
    static WidgetRegistry& global();

    template <class T>
    WidgetType& add(std::string name) {
        return add(std::move(name), [] { return std::unique_ptr<Widget>(std::make_unique<T>()); });
    }
    WidgetType& add(std::string name, std::function<std::unique_ptr<Widget>()> create);

    [[nodiscard]] const WidgetType* find(std::string_view name) const;
    /// A new element of the named type, or nullptr if the type is unknown.
    [[nodiscard]] std::unique_ptr<Widget> create(std::string_view name) const;
    /// Sets an attribute on `e` (common attributes, then those of e's type).
    bool setAttribute(Widget& e, std::string_view name, std::string_view value, std::string* error = nullptr) const;
    /// Sets several attributes in the right order (see WidgetType::Attribute::order). Errors are
    /// appended to `errors` (one message per failed attribute).
    void setAttributes(Widget& e, const std::vector<std::pair<std::string, std::string>>& attrs,
                       std::vector<std::string>* errors = nullptr) const;

private:
    [[nodiscard]] const WidgetType::Attribute* attributeOf(const Widget& e, std::string_view name) const;

    std::map<std::string, WidgetType, std::less<>> m_types;
    std::map<std::string, WidgetType::Attribute, std::less<>> m_common;
};

} // namespace knit::retained
