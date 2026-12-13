#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "knit/retained/widgets/TextWidget.hpp"

namespace knit::retained {

/// A clickable text button. Clicks with the mouse, or Enter/Space while focused.
///     row.add<Button>("Save").onClick([&] { save(); });
class Button : public WidgetT<Button, TextWidget> {
public:
    Button();
    explicit Button(std::string text, std::function<void()> clicked = {});

    [[nodiscard]] std::string_view typeName() const override { return "Button"; }
    Button& setText(std::string text) { TextWidget::setText(std::move(text)); return *this; }
    /// Adds a click callback (shorthand for on<ClickEvent>).
    Button& onClick(std::function<void()> fn);

protected:
    void defaultAction(Event& e) override;
};

} // namespace knit::retained
