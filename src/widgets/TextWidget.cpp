#include "knit/retained/widgets/TextWidget.hpp"

#include <algorithm>

#include "knit/Font.hpp"
#include "knit/retained/Document.hpp"
#include "knit/retained/Paint.hpp"

namespace knit::retained {

void TextWidget::setText(std::string text) {
    if (text != m_text) {
        m_text = std::move(text);
        markLayoutDirty();
    }
}

std::vector<std::string_view> wrapText(std::string_view text, float maxWidth, bool wrap,
                                       const std::function<float(std::string_view)>& measure) {
    std::vector<std::string_view> lines;
    std::size_t pos = 0;
    while (true) {
        const std::size_t nl = text.find('\n', pos);
        const std::string_view para = text.substr(pos, nl == std::string_view::npos ? std::string_view::npos : nl - pos);
        if (!wrap || para.empty() || measure(para) <= maxWidth) {
            lines.push_back(para);
        } else {
            std::size_t start = 0;
            while (start < para.size()) {
                std::size_t lineEnd = std::string_view::npos; // end of the last word that fits
                std::size_t i = start;
                while (true) {
                    const std::size_t space = para.find(' ', i);
                    const std::size_t wordEnd = space == std::string_view::npos ? para.size() : space;
                    if (lineEnd != std::string_view::npos && measure(para.substr(start, wordEnd - start)) > maxWidth) break;
                    lineEnd = wordEnd;
                    if (space == std::string_view::npos) break;
                    i = space + 1;
                }
                lines.push_back(para.substr(start, lineEnd - start));
                start = lineEnd;
                while (start < para.size() && para[start] == ' ') ++start;
            }
        }
        if (nl == std::string_view::npos) break;
        pos = nl + 1;
    }
    return lines;
}

Vec2 TextWidget::measureContent(float width, MeasureMode widthMode, float, MeasureMode) {
    const ComputedStyle& s = computedStyle();
    Document* doc = document();
    if (!doc) return {};
    auto measure = [&](std::string_view t) { return doc->measureText(t, s.fontSize, s.fontWeight, s.fontStyle).x; };
    const bool wrap = s.whiteSpace == WhiteSpace::Normal && widthMode != MeasureMode::Undefined;
    const float lineHeight = doc->measureText({}, s.fontSize, s.fontWeight, s.fontStyle).y;
    float widest = 0.0f;
    const auto lines = wrapText(m_text, width, wrap, measure);
    for (std::string_view line : lines) widest = std::max(widest, measure(line));
    return {widest, lineHeight * static_cast<float>(lines.size())};
}

void TextWidget::paintContent(PaintContext& ctx) {
    const ComputedStyle& s = computedStyle();
    if (m_text.empty() || s.color.a == 0) return;
    Font* font = ctx.font(s);
    if (!font) return;

    const Rect& r = ctx.contentBox;
    auto measure = [&](std::string_view t) { return font->measure(t); };
    // Half a pixel of slack: layout measured in logical units, paint measures in pixels.
    const auto lines = wrapText(m_text, r.max.x - r.min.x + 0.5f, s.whiteSpace == WhiteSpace::Normal, measure);
    const float lineHeight = font->lineHeight();
    const float height = lineHeight * static_cast<float>(lines.size());
    float y = r.min.y;
    if (s.verticalAlign == VerticalAlign::Middle) y = (r.min.y + r.max.y - height) * 0.5f;
    else if (s.verticalAlign == VerticalAlign::Bottom) y = r.max.y - height;
    for (std::string_view line : lines) {
        float x = r.min.x;
        if (s.textAlign != TextAlign::Left) {
            const float width = font->measure(line);
            x = s.textAlign == TextAlign::Center ? (r.min.x + r.max.x - width) * 0.5f : r.max.x - width;
        }
        ctx.list.text(*font, {x, y}, s.color, line);
        y += lineHeight;
    }
}

} // namespace knit::retained
