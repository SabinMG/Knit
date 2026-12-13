#include "knit/Image.hpp"

#include <fstream>
#include <iterator>

// Private copy of the decoder: static functions, so an application that also uses stb_image
// does not clash with it. Only the formats ImageData documents; no stdio (files are read here).
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#define STBI_ONLY_GIF
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#pragma GCC diagnostic ignored "-Wcast-qual"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wold-style-cast"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#if !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized" // GCC at -O2/-O3, inside stb's decoder
#endif
#endif
#include "stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace knit {

ImageData ImageData::fromMemory(std::span<const std::uint8_t> encoded, std::string* error) {
    ImageData img;
    if (encoded.empty() || encoded.size() > static_cast<std::size_t>(INT32_MAX)) {
        if (error) *error = encoded.empty() ? "no data" : "data too large";
        return img;
    }
    int w = 0, h = 0, channels = 0;
    stbi_uc* data = stbi_load_from_memory(encoded.data(), static_cast<int>(encoded.size()), &w, &h, &channels, 4);
    if (!data) {
        if (error) *error = std::string("cannot decode image: ") + stbi_failure_reason();
        return img;
    }
    img.width = w;
    img.height = h;
    img.pixels.assign(data, data + static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
    stbi_image_free(data);
    return img;
}

ImageData ImageData::fromFile(const std::filesystem::path& path, std::string* error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        if (error) *error = "cannot open " + path.string();
        return {};
    }
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::string reason;
    ImageData img = fromMemory(bytes, &reason);
    if (img.empty() && error) *error = path.string() + ": " + reason;
    return img;
}

} // namespace knit
