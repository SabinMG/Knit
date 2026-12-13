#include "knit/retained/widgets/Slider.hpp"

#include <algorithm>
#include <cmath>

#include "knit/retained/Binding.hpp"
#include "knit/retained/Document.hpp"

namespace knit::retained {

Slider::Slider(float min, float max, float value) : m_min(min), m_max(max) {
    setFocusable(true);
    m_track = &add<Widget>().addClass("knit-slider__track");
    m_fill = &m_track->add<Widget>().addClass("knit-slider__fill");
    m_dragger = &m_track->add<Widget>().addClass("knit-slider__dragger");
    setValue(value, false);
}

Slider& Slider::setValue(float value, bool notify) {
    const float previous = m_value;
    const float lo = std::min(m_min, m_max), hi = std::max(m_min, m_max);
    m_value = std::clamp(value, lo, hi);
    updateVisual();
    if (notify && m_value != previous) {
        writeBound([&](PropertyBase& p) { writeProperty(p, m_value); });
        ValueChangeEvent<float> ev(previous, m_value);
        sendEvent(ev);
    }
    return *this;
}

Slider& Slider::setRange(float min, float max) {
    m_min = min;
    m_max = max;
    return setValue(m_value);
}

Slider& Slider::onChange(std::function<void(float)> fn) {
    on<ValueChangeEvent<float>>([fn = std::move(fn)](ValueChangeEvent<float>& e) { fn(e.value); });
    return *this;
}

void Slider::updateVisual() {
    const float range = m_max - m_min;
    const float t = range != 0.0f ? std::clamp((m_value - m_min) / range, 0.0f, 1.0f) : 0.0f;
    m_fill->style().width = pct(t * 100.0f);
    m_dragger->style().left = pct(t * 100.0f);
}

void Slider::setFromPointer(float x) {
    const Rect track = m_track->globalRect();
    const float t = track.width() > 0.0f ? std::clamp((x - track.min.x) / track.width(), 0.0f, 1.0f) : 0.0f;
    setValue(m_min + t * (m_max - m_min));
}

void Slider::defaultAction(Event& e) {
    Document* doc = document();
    switch (e.type) {
    case EventType::PointerDown: {
        const auto& p = static_cast<const PointerEvent&>(e);
        if (p.button != MouseButton::Left || !doc) return;
        doc->capturePointer(*this);
        setFromPointer(p.position.x);
        break;
    }
    case EventType::PointerMove:
        if (doc && doc->pointerCapture() == this) setFromPointer(static_cast<const PointerEvent&>(e).position.x);
        break;
    case EventType::PointerUp:
        if (doc && doc->pointerCapture() == this) doc->releasePointer();
        break;
    case EventType::KeyDown: {
        if (e.target != this) return;
        const float step = (m_max - m_min) / 100.0f;
        switch (static_cast<const KeyDownEvent&>(e).key) {
        case Key::Left:
        case Key::Down: setValue(m_value - step); break;
        case Key::Right:
        case Key::Up: setValue(m_value + step); break;
        case Key::PageDown: setValue(m_value - step * 10.0f); break;
        case Key::PageUp: setValue(m_value + step * 10.0f); break;
        case Key::Home: setValue(m_min); break;
        case Key::End: setValue(m_max); break;
        default: break;
        }
        break;
    }
    default: break;
    }
}

bool Slider::canBind(const PropertyBase& property) const {
    float v = 0;
    return readProperty(property, v);
}

void Slider::showBoundValue(const PropertyBase& property) {
    float v = 0;
    if (readProperty(property, v)) setValue(v, false);
}

} // namespace knit::retained
