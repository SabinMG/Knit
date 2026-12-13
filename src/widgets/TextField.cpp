#include "knit/retained/widgets/TextField.hpp"

#include <algorithm>
#include <cmath>

#include "knit/Font.hpp"
#include "knit/detail/Utf8.hpp"
#include "knit/retained/Binding.hpp"
#include "knit/retained/Document.hpp"
#include "knit/retained/Paint.hpp"

namespace knit::retained {

TextField::TextField(std::string value) : m_value(std::move(value)) {
    setFocusable(true);
    setCursor(Cursor::TextInput);
    m_caret = m_anchor = m_value.size();
}

TextField& TextField::setValue(std::string value, bool notify) {
    if (!notify) {
        m_value = std::move(value);
        m_caret = m_anchor = m_value.size();
        markLayoutDirty();
    } else if (value != m_value) {
        const std::size_t caret = value.size();
        edit(std::move(value), caret);
    }
    return *this;
}

TextField& TextField::setPlaceholder(std::string text) {
    m_placeholder = std::move(text);
    markLayoutDirty();
    return *this;
}

TextField& TextField::onChange(std::function<void(const std::string&)> fn) {
    on<ValueChangeEvent<std::string>>([fn = std::move(fn)](ValueChangeEvent<std::string>& e) { fn(e.value); });
    return *this;
}

TextField& TextField::onSubmit(std::function<void(const std::string&)> fn) {
    m_submit = std::move(fn);
    return *this;
}

void TextField::selectAll() {
    m_anchor = 0;
    m_caret = m_value.size();
    markRepaint();
}

void TextField::setCaret(std::size_t index, bool extendSelection) {
    m_caret = std::min(index, m_value.size());
    if (!extendSelection) m_anchor = m_caret;
    scrollToCaret();
    markRepaint();
}

void TextField::edit(std::string next, std::size_t caret) {
    std::string previous = std::move(m_value);
    m_value = std::move(next);
    m_caret = m_anchor = std::min(caret, m_value.size());
    markLayoutDirty();
    scrollToCaret();
    writeBound([&](PropertyBase& p) { p.fromString(m_value); });
    ValueChangeEvent<std::string> ev(std::move(previous), m_value);
    sendEvent(ev);
}

void TextField::replaceSelection(std::string_view text) {
    const std::size_t a = selectionStart(), b = selectionEnd();
    std::string next = m_value.substr(0, a);
    for (char c : text)
        if (c != '\n' && c != '\r') next += c; // single line
    const std::size_t caret = next.size();
    next += m_value.substr(b);
    edit(std::move(next), caret);
}

float TextField::caretX(std::size_t index) const {
    const Document* doc = document();
    if (!doc) return 0.0f;
    const ComputedStyle& s = computedStyle();
    return doc->measureText(std::string_view(m_value).substr(0, std::min(index, m_value.size())), s.fontSize, s.fontWeight, s.fontStyle).x;
}

std::size_t TextField::indexAt(float localX) const {
    const float x = localX - contentRect().min.x + m_scroll;
    std::size_t best = 0;
    float bestDist = std::abs(x);
    for (std::size_t i = 0; i < m_value.size();) {
        i = utf8::next(m_value, i);
        const float d = std::abs(caretX(i) - x);
        if (d < bestDist) {
            bestDist = d;
            best = i;
        }
    }
    return best;
}

void TextField::scrollToCaret() {
    const float width = contentRect().width();
    if (width <= 0.0f) return;
    const float cx = caretX(m_caret);
    if (cx - m_scroll > width - 1.0f) m_scroll = cx - width + 1.0f;
    if (cx - m_scroll < 0.0f) m_scroll = cx;
    const float maxScroll = std::max(0.0f, caretX(m_value.size()) - width + 1.0f);
    m_scroll = std::clamp(m_scroll, 0.0f, maxScroll);
}

Vec2 TextField::measureContent(float, MeasureMode, float, MeasureMode) {
    const Document* doc = document();
    if (!doc) return {};
    const ComputedStyle& s = computedStyle();
    const Vec2 text = doc->measureText(m_value.empty() ? m_placeholder : m_value, s.fontSize, s.fontWeight, s.fontStyle);
    return {text.x + 1.0f, text.y}; // + caret
}

bool TextField::textInputCaret(Rect& caret) const {
    const Rect content = contentRect().translate(globalRect().min);
    const float x = content.min.x + caretX(m_caret) - m_scroll;
    caret = {{x, content.min.y}, {x + 1.0f, content.max.y}};
    return true;
}

void TextField::paintContent(PaintContext& ctx) {
    const ComputedStyle& s = computedStyle();
    Font* font = ctx.font(s);
    if (!font) return;
    const Rect& r = ctx.contentBox;
    const float lineH = font->lineHeight();
    float y = r.min.y;
    if (s.verticalAlign == VerticalAlign::Middle) y = (r.min.y + r.max.y - lineH) * 0.5f;
    else if (s.verticalAlign == VerticalAlign::Bottom) y = r.max.y - lineH;
    const float x0 = r.min.x - ctx.px(m_scroll);

    ctx.list.pushClip(r.expand(1.0f, 0.0f));
    if (m_value.empty()) {
        if (!focused() && !m_placeholder.empty())
            ctx.list.text(*font, {r.min.x, y}, s.color.fade(0.45f), m_placeholder);
    } else {
        if (focused() && selectionStart() != selectionEnd()) {
            const float a = x0 + ctx.px(caretX(selectionStart())), b = x0 + ctx.px(caretX(selectionEnd()));
            ctx.list.rectFilled({{a, y}, {b, y + lineH}}, Color{61, 110, 232, 120});
        }
        ctx.list.text(*font, {x0, y}, s.color, m_value);
    }
    if (focused()) {
        const float cx = std::floor(x0 + ctx.px(caretX(m_caret)));
        ctx.list.rectFilled({{cx, y}, {cx + std::max(1.0f, ctx.scale), y + lineH}}, s.color);
    }
    ctx.list.popClip();
}

void TextField::defaultAction(Event& e) {
    if (e.target != this) return;
    Document* doc = document();
    switch (e.type) {
    case EventType::PointerDown: {
        const auto& p = static_cast<const PointerEvent&>(e);
        if (p.button != MouseButton::Left) return;
        if (p.clickCount >= 2) {
            selectAll();
        } else {
            setCaret(indexAt(p.localPosition(*this).x), p.modifiers.shift);
            if (doc) doc->capturePointer(*this);
        }
        break;
    }
    case EventType::PointerMove:
        if (doc && doc->pointerCapture() == this)
            setCaret(indexAt(static_cast<const PointerEvent&>(e).localPosition(*this).x), true);
        break;
    case EventType::PointerUp:
        if (doc && doc->pointerCapture() == this) doc->releasePointer();
        break;
    case EventType::TextInput: replaceSelection(static_cast<const TextInputEvent&>(e).text); break;
    case EventType::FocusIn:
    case EventType::FocusOut:
        m_anchor = m_caret;
        markRepaint();
        break;
    case EventType::KeyDown: {
        const auto& k = static_cast<const KeyDownEvent&>(e);
        const bool shift = k.modifiers.shift, cmd = k.modifiers.shortcut;
        const bool hasSelection = selectionStart() != selectionEnd();
        switch (k.key) {
        case Key::Left:
            if (hasSelection && !shift) setCaret(selectionStart());
            else setCaret(m_caret > 0 ? utf8::prev(m_value, m_caret) : 0, shift);
            break;
        case Key::Right:
            if (hasSelection && !shift) setCaret(selectionEnd());
            else setCaret(m_caret < m_value.size() ? utf8::next(m_value, m_caret) : m_value.size(), shift);
            break;
        case Key::Home: setCaret(0, shift); break;
        case Key::End: setCaret(m_value.size(), shift); break;
        case Key::Backspace:
            if (hasSelection) replaceSelection({});
            else if (m_caret > 0) {
                const std::size_t p = utf8::prev(m_value, m_caret);
                edit(m_value.substr(0, p) + m_value.substr(m_caret), p);
            }
            break;
        case Key::Delete:
            if (hasSelection) replaceSelection({});
            else if (m_caret < m_value.size()) {
                const std::size_t n = utf8::next(m_value, m_caret);
                edit(m_value.substr(0, m_caret) + m_value.substr(n), m_caret);
            }
            break;
        case Key::A:
            if (cmd) selectAll();
            break;
        case Key::C:
        case Key::X:
            if (cmd && hasSelection && doc) {
                doc->setClipboardText(std::string_view(m_value).substr(selectionStart(), selectionEnd() - selectionStart()));
                if (k.key == Key::X) replaceSelection({});
            }
            break;
        case Key::V:
            if (cmd && doc) replaceSelection(doc->clipboardText());
            break;
        case Key::Enter:
            if (m_submit) m_submit(m_value);
            break;
        case Key::Escape: blur(); break;
        default: break;
        }
        break;
    }
    default: break;
    }
}

bool TextField::canBind(const PropertyBase&) const { return true; }

void TextField::showBoundValue(const PropertyBase& property) {
    std::string v = property.toString();
    if (v != m_value) setValue(std::move(v), false); // equal: keep the caret where it is
}

} // namespace knit::retained
