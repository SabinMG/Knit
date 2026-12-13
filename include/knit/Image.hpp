#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace knit {

/// Decoded pixels: RGBA8 (bytes R, G, B, A; straight alpha), rows top to bottom, tightly packed.
/// Reads PNG, JPEG, BMP, TGA and GIF (first frame). Decoding only: the host uploads the pixels
/// (e.g. opengl::Renderer::createTexture) and draws them with DrawList::image().
struct ImageData {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;

    [[nodiscard]] bool empty() const noexcept { return width <= 0 || height <= 0; }

    /// Empty on failure, with the reason in `error` if given.
    [[nodiscard]] static ImageData fromFile(const std::filesystem::path& path, std::string* error = nullptr);
    [[nodiscard]] static ImageData fromMemory(std::span<const std::uint8_t> encoded, std::string* error = nullptr);
};

} // namespace knit
