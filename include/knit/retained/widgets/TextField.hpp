#pragma once

#include <algorithm>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>

#include "knit/retained/Widget.hpp"

namespace knit::retained {

/// A single-line text input. Click to place the caret, drag or Shift+arrows to select,
/// double-click selects all; Backspace/Delete, Home/End, Ctrl/Cmd+A/C/X/V; Enter submits,
/// Escape leaves. Sends ValueChangeEvent<std::string> on every edit.
/// Binds two-way to any property: strings directly, others through text (edits that don't
/// parse, like "1." for a number, leave the property unchanged).
class TextField : public WidgetT<TextField, Widget> {
public:
    explicit TextField(std::string value = {});

    [[nodiscard]] std::string_view typeName() const override { return "TextField"; }
    [[nodiscard]] const std::string& value() const noexcept { return m_value; }
    /// Sets the text (caret to the end); sends ValueChangeEvent<std::string> unless notify is false.
    TextField& setValue(std::string value, bool notify = true);
    /// Shown (faded) while the field is empty and not focused.
    TextField& setPlaceholder(std::string text);
    TextField& onChange(std::function<void(const std::string&)> fn);
    /// Called when Enter is pressed.
    TextField& onSubmit(std::function<void(const std::string&)> fn);

    /// Selection as byte offsets: [selectionStart, selectionEnd), caret at caretIndex.
    [[nodiscard]] std::size_t caretIndex() const noexcept { return m_caret; }
    [[nodiscard]] std::size_t selectionStart() const noexcept { return std::min(m_caret, m_anchor); }
    [[nodiscard]] std::size_t selectionEnd() const noexcept { return std::max(m_caret, m_anchor); }
    void selectAll();
    void setCaret(std::size_t index, bool extendSelection = false);

    [[nodiscard]] bool hasMeasure() const override { return true; }
    [[nodiscard]] Vec2 measureContent(float width, MeasureMode widthMode, float height, MeasureMode heightMode) override;
    void paintContent(PaintContext& ctx) override;
    [[nodiscard]] bool textInputCaret(Rect& caret) const override;

protected:
    void defaultAction(Event& e) override;
    [[nodiscard]] bool canBind(const PropertyBase& property) const override;
    void showBoundValue(const PropertyBase& property) override;

private:
    void replaceSelection(std::string_view text);
    void edit(std::string next, std::size_t caret);
    [[nodiscard]] float caretX(std::size_t index) const; ///< logical px from the text start
    [[nodiscard]] std::size_t indexAt(float localX) const;
    void scrollToCaret();

    std::string m_value;
    std::string m_placeholder;
    std::size_t m_caret = 0, m_anchor = 0;
    float m_scroll = 0.0f; ///< logical px the text is shifted left by
    std::function<void(const std::string&)> m_submit;
};

} // namespace knit::retained
