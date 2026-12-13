#pragma once

#include <algorithm>
#include <cstdint>

namespace knit {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2() = default;
    constexpr Vec2(float x_, float y_) : x(x_), y(y_) {}

    constexpr Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(float s) const { return {x * s, y * s}; }
    constexpr Vec2 operator/(float s) const { return {x / s, y / s}; }
    constexpr Vec2 operator-() const { return {-x, -y}; }
    constexpr Vec2& operator+=(Vec2 o) { x += o.x; y += o.y; return *this; }
    constexpr Vec2& operator-=(Vec2 o) { x -= o.x; y -= o.y; return *this; }
    constexpr bool operator==(const Vec2&) const = default;
};

/// Axis-aligned rectangle, `min` inclusive / `max` exclusive, pixels, y down.
struct Rect {
    Vec2 min;
    Vec2 max;

    [[nodiscard]] static constexpr Rect xywh(float x, float y, float w, float h) { return {{x, y}, {x + w, y + h}}; }
    [[nodiscard]] constexpr float width() const { return max.x - min.x; }
    [[nodiscard]] constexpr float height() const { return max.y - min.y; }
    [[nodiscard]] constexpr Vec2 size() const { return {width(), height()}; }
    [[nodiscard]] constexpr Vec2 center() const { return {(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f}; }
    [[nodiscard]] constexpr bool empty() const { return max.x <= min.x || max.y <= min.y; }
    [[nodiscard]] constexpr bool contains(Vec2 p) const {
        return p.x >= min.x && p.y >= min.y && p.x < max.x && p.y < max.y;
    }
    [[nodiscard]] constexpr bool overlaps(const Rect& o) const {
        return min.x < o.max.x && o.min.x < max.x && min.y < o.max.y && o.min.y < max.y;
    }
    [[nodiscard]] constexpr Rect intersect(const Rect& o) const {
        Rect r{{std::max(min.x, o.min.x), std::max(min.y, o.min.y)}, {std::min(max.x, o.max.x), std::min(max.y, o.max.y)}};
        if (r.max.x < r.min.x) r.max.x = r.min.x;
        if (r.max.y < r.min.y) r.max.y = r.min.y;
        return r;
    }
    /// Grows (or shrinks, with negative values) on every side.
    [[nodiscard]] constexpr Rect expand(float d) const { return {{min.x - d, min.y - d}, {max.x + d, max.y + d}}; }
    [[nodiscard]] constexpr Rect expand(float dx, float dy) const { return {{min.x - dx, min.y - dy}, {max.x + dx, max.y + dy}}; }
    [[nodiscard]] constexpr Rect translate(Vec2 d) const { return {min + d, max + d}; }
    constexpr bool operator==(const Rect&) const = default;
};

/// 8-bit sRGB colour, straight (non-premultiplied) alpha.
struct Color {
    std::uint8_t r = 0, g = 0, b = 0, a = 255;

    /// 0xRRGGBB, opaque.
    [[nodiscard]] static constexpr Color hex(std::uint32_t rgb, std::uint8_t alpha = 255) {
        return {static_cast<std::uint8_t>(rgb >> 16), static_cast<std::uint8_t>(rgb >> 8), static_cast<std::uint8_t>(rgb), alpha};
    }
    [[nodiscard]] constexpr Color withAlpha(std::uint8_t alpha) const { return {r, g, b, alpha}; }
    /// Multiplies the alpha by `f` (0..1).
    [[nodiscard]] constexpr Color fade(float f) const {
        return {r, g, b, static_cast<std::uint8_t>(std::clamp(static_cast<float>(a) * f, 0.0f, 255.0f))};
    }
    [[nodiscard]] static constexpr Color lerp(Color x, Color y, float t) {
        auto mix = [t](std::uint8_t p, std::uint8_t q) {
            return static_cast<std::uint8_t>(static_cast<float>(p) + (static_cast<float>(q) - static_cast<float>(p)) * t + 0.5f);
        };
        return {mix(x.r, y.r), mix(x.g, y.g), mix(x.b, y.b), mix(x.a, y.a)};
    }
    constexpr bool operator==(const Color&) const = default;
};

} // namespace knit
