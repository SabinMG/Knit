#pragma once

// Knit::yoga: a LayoutEngine that lays widgets out with Yoga (https://github.com/facebook/yoga),
// the flexbox engine of React Native. Link Knit::yoga and pick it per document:
//
//     #include <knit/retained/YogaLayout.hpp>
//     doc.setLayoutEngine(knit::retained::makeYogaLayoutEngine());
//
// or for every document created afterwards:
//
//     Document::setDefaultLayoutEngine([] { return knit::retained::makeYogaLayoutEngine(); });
//
// Styles, markup and widgets don't change: the same computed styles drive either engine.
// Compared with the built-in engine (makeFlexLayoutEngine), Yoga also does `margin: auto`
// (pushing an item to the far end of its line, or centring it). Both use border-box sizes and
// treat `min-width: auto` as 0.

#include <memory>

#include "knit/retained/LayoutEngine.hpp"

namespace knit::retained {

struct YogaLayoutOptions {
    /// Yoga rounds positions and sizes to this many units per pixel; 0 turns rounding off. Off
    /// by default, like the built-in engine: Knit lays out in logical pixels, so rounding there
    /// would not line up with physical pixels at fractional display scales.
    float pointScaleFactor = 0.0f;
};

/// A Yoga layout engine. Each widget gets a Yoga node the first time it is laid out, which is
/// freed with the widget (or when the document switches engines).
[[nodiscard]] std::unique_ptr<LayoutEngine> makeYogaLayoutEngine(YogaLayoutOptions options = {});

} // namespace knit::retained
