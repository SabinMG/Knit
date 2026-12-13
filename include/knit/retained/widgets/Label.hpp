#pragma once

#include <string>
#include <string_view>

#include "knit/retained/widgets/TextWidget.hpp"

namespace knit::retained {

/// A line of text. Binding shows a property as text (any type), one way.
class Label : public WidgetT<Label, TextWidget> {
public:
    Label() = default;
    explicit Label(std::string text) : WidgetT(std::move(text)) {}

    [[nodiscard]] std::string_view typeName() const override { return "Label"; }
    Label& setText(std::string text) { TextWidget::setText(std::move(text)); return *this; }

protected:
    [[nodiscard]] bool canBind(const PropertyBase& property) const override;
    void showBoundValue(const PropertyBase& property) override;
};

} // namespace knit::retained
