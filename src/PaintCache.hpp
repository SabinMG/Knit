#pragma once
// A widget's own recorded geometry (background, border, paintContent; not its children), kept
// between paints. Private to the library.

#include <cstdint>
#include <vector>

#include "knit/DrawList.hpp"

namespace knit::retained {

struct PaintCache {
    /// A run of indices with one texture, and the clip the widget set for it (if any).
    struct Segment {
        TextureId texture = kAtlasTexture;
        bool clipped = false;
        Rect clip;
        std::uint32_t indexOffset = 0, indexCount = 0;
    };
    std::vector<Vertex> vertices; ///< physical pixels at `origin`; atlas uvs in texels
    std::vector<std::uint32_t> indices;
    std::vector<Segment> segments;

    // What the geometry was recorded for: reused (moved by origin) while these match.
    Vec2 origin;      ///< border box min, physical pixels
    Vec2 size;        ///< border box size, physical pixels
    Rect content;     ///< content box relative to the border box
    float alpha = 1.0f;
    std::uint64_t epoch = 0;
};

} // namespace knit::retained
