#pragma once

#include "knit/DrawList.hpp"
#include "knit/Math.hpp"
#include "knit/retained/Style.hpp"

namespace knit {
class Font;
}

namespace knit::retained {

class Document;

/// What Widget::paintContent() draws with. Rectangles are in physical pixels (document
/// coordinates × Document::scale()), ready for the DrawList.
struct PaintContext {
    DrawList& list;
    Document& document;
    float scale = 1.0f;
    Rect borderBox;  ///< the element's border box
    Rect contentBox; ///< inside padding and border: where content goes

    /// Logical length → physical pixels.
    [[nodiscard]] float px(float logical) const noexcept { return logical * scale; }
    /// The font for a size (logical px) and style; may be nullptr when the document has none.
    /// The font for an element's font-size / font-weight / font-style.
    [[nodiscard]] Font* font(const ComputedStyle& style) const;
};

} // namespace knit::retained
