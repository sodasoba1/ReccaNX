#ifndef RECCA_VIDEO_IMAGE_HPP
#define RECCA_VIDEO_IMAGE_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace recca {

// 8-bit RGBA image used by the enhancement layer (PNG pack tiles, sprite
// sheets, scaled output).  Row-major, four bytes per pixel.
struct Image {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;

    Image() = default;
    Image(int w, int h) : width(w), height(h),
                          rgba(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u, 0u) {}

    bool empty() const { return width <= 0 || height <= 0; }
    std::size_t pixel_count() const {
        return static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    }
    std::uint8_t* pixel(int x, int y) {
        return &rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width)
                      + static_cast<std::size_t>(x)) * 4u];
    }
    const std::uint8_t* pixel(int x, int y) const {
        return &rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width)
                      + static_cast<std::size_t>(x)) * 4u];
    }
};

// Self-contained PNG support: encoder writes an 8-bit RGBA non-interlaced PNG
// with a stored (uncompressed) zlib stream; decoder accepts non-interlaced
// 8-bit PNGs of color types 0, 2, 3, 4 and 6 with standard zlib inflation.
bool encode_png(const Image& image, std::vector<std::uint8_t>& out, std::string* error = nullptr);
bool decode_png(const std::uint8_t* data, std::size_t size, Image& out,
                std::string* error = nullptr);
bool load_png(const std::string& path, Image& out, std::string* error = nullptr);
bool save_png(const std::string& path, const Image& image, std::string* error = nullptr);

} // namespace recca

#endif // RECCA_VIDEO_IMAGE_HPP
