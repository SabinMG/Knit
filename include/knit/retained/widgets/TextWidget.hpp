#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "knit/retained/Widget.hpp"

namespace knit::retained {

/// Base of elements that show text (Label, Button): sized by the text and font, drawn with
/// color, font-size, font-weight, font-style, text-align and vertical-align.
/// Lines break at '\n'. With `white-space: normal` (the default) text also wraps at spaces when
/// its width is limited; `white-space: nowrap` keeps each line whole.
class TextWidget : public Widget {
public:
    TextWidget() = default;
    explicit TextWidget(std::string text) : m_text(std::move(text)) {}

    [[nodiscard]] const std::string& text() const noexcept { return m_text; }
    void setText(std::string text);

    [[nodiscard]] bool hasMeasure() const override { return true; }
    [[nodiscard]] Vec2 measureContent(float width, MeasureMode widthMode, float height, MeasureMode heightMode) override;
    void paintContent(PaintContext& ctx) override;

private:
    std::string m_text;
};

/// Splits `text` into lines: at every '\n', and, if `wrap`, at spaces so that each line's width
/// (by `measure`) stays within `maxWidth`. A word wider than `maxWidth` gets a line of its own.
/// The views point into `text`; spaces at a wrap are dropped.
[[nodiscard]] std::vector<std::string_view> wrapText(std::string_view text, float maxWidth, bool wrap,
                                                     const std::function<float(std::string_view)>& measure);

} // namespace knit::retained
