#pragma once

#include <functional>
#include <string_view>

#include "knit/retained/Widget.hpp"

namespace knit::retained {

/// A horizontal slider over [min, max]: `.knit-slider__track` with
/// `.knit-slider__fill` and `.knit-slider__dragger` inside. Drag or click to set; arrow keys,
/// Page Up/Down, Home/End while focused. Sends ValueChangeEvent<float>.
/// Binds two-way to a number property (float, double, int... ints are rounded).
class Slider : public WidgetT<Slider, Widget> {
public:
    explicit Slider(float min = 0.0f, float max = 1.0f, float value = 0.0f);

    [[nodiscard]] std::string_view typeName() const override { return "Slider"; }
    [[nodiscard]] float value() const noexcept { return m_value; }
    [[nodiscard]] float min() const noexcept { return m_min; }
    [[nodiscard]] float max() const noexcept { return m_max; }
    /// Sets the value (clamped to the range); sends ValueChangeEvent<float> when it changes,
    /// unless notify is false.
    Slider& setValue(float value, bool notify = true);
    Slider& setRange(float min, float max);
    Slider& onChange(std::function<void(float)> fn);

protected:
    void defaultAction(Event& e) override;
    [[nodiscard]] bool canBind(const PropertyBase& property) const override;
    void showBoundValue(const PropertyBase& property) override;

private:
    void setFromPointer(float x);
    void updateVisual();

    Widget* m_track = nullptr;
    Widget* m_fill = nullptr;
    Widget* m_dragger = nullptr;
    float m_min = 0.0f, m_max = 1.0f, m_value = 0.0f;
};

} // namespace knit::retained
