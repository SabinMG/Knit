#include "knit/retained/widgets/Toggle.hpp"

#include "knit/retained/Binding.hpp"

#include "WidgetsInternal.hpp"

namespace knit::retained {

Toggle::Toggle(std::string label, bool value) {
    setFocusable(true);
    auto& box = add<Widget>().addClass("knit-toggle__checkmark");
    box.add<Widget>().addClass("knit-toggle__check");
    m_label = &add<Label>(std::move(label)).addClass("knit-toggle__label");
    if (m_label->text().empty()) m_label->style().display = Display::None;
    setValue(value, false);
}

const std::string& Toggle::text() const { return m_label->text(); }

Toggle& Toggle::setText(std::string text) {
    m_label->style().display = text.empty() ? Display::None : Display::Flex;
    m_label->setText(std::move(text));
    return *this;
}

Toggle& Toggle::setValue(bool value, bool notify) {
    if (value == m_value) return *this;
    const bool previous = m_value;
    m_value = value;
    setPseudoState(PseudoState::Checked, value);
    if (notify) {
        writeBound([&](PropertyBase& p) { writeProperty(p, m_value); });
        ValueChangeEvent<bool> ev(previous, value);
        sendEvent(ev);
    }
    return *this;
}

Toggle& Toggle::onChange(std::function<void(bool)> fn) {
    on<ValueChangeEvent<bool>>([fn = std::move(fn)](ValueChangeEvent<bool>& e) { fn(e.value); });
    return *this;
}

void Toggle::defaultAction(Event& e) {
    // Clicks on the checkmark or the label bubble up to here.
    if (e.type == EventType::Click || detail::isActivationKey(e, *this)) setValue(!m_value);
}

bool Toggle::canBind(const PropertyBase& property) const {
    bool v = false;
    return readProperty(property, v);
}

void Toggle::showBoundValue(const PropertyBase& property) {
    bool v = false;
    if (readProperty(property, v)) setValue(v, false);
}

} // namespace knit::retained
