#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "knit/retained/Widget.hpp"
#include "knit/retained/widgets/Label.hpp"

namespace knit::retained {

/// A checkbox with a label: `.knit-toggle__checkmark` (with `.knit-toggle__check` inside) and
/// `.knit-toggle__label` children; matches `:checked` when on. Sends ValueChangeEvent<bool>.
/// Binds two-way to a bool property (or one whose text reads as true/false).
class Toggle : public WidgetT<Toggle, Widget> {
public:
    explicit Toggle(std::string label = {}, bool value = false);

    [[nodiscard]] std::string_view typeName() const override { return "Toggle"; }
    [[nodiscard]] bool value() const noexcept { return m_value; }
    /// Sets the value; sends ValueChangeEvent<bool> when it changes (unless notify is false,
    /// e.g. when code syncs the control to data).
    Toggle& setValue(bool value, bool notify = true);
    [[nodiscard]] const std::string& text() const;
    Toggle& setText(std::string text);
    /// Adds a change callback (shorthand for on<ValueChangeEvent<bool>>).
    Toggle& onChange(std::function<void(bool)> fn);

protected:
    void defaultAction(Event& e) override;
    [[nodiscard]] bool canBind(const PropertyBase& property) const override;
    void showBoundValue(const PropertyBase& property) override;

private:
    Label* m_label = nullptr;
    bool m_value = false;
};

} // namespace knit::retained
