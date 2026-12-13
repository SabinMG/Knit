#include "knit/retained/widgets/Button.hpp"

#include "WidgetsInternal.hpp"

namespace knit::retained {

Button::Button() { setFocusable(true); }

Button::Button(std::string text, std::function<void()> clicked) : WidgetT(std::move(text)) {
    setFocusable(true);
    if (clicked) onClick(std::move(clicked));
}

Button& Button::onClick(std::function<void()> fn) {
    on<ClickEvent>([fn = std::move(fn)](ClickEvent&) { fn(); });
    return *this;
}

void Button::defaultAction(Event& e) {
    if (detail::isActivationKey(e, *this)) {
        ClickEvent click;
        sendEvent(click);
    }
}

} // namespace knit::retained
