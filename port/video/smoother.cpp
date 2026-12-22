#include "video/smoother.hpp"

#include <algorithm>
#include <cstddef>

namespace recca {
namespace {

// Calls rule(up, left, middle, right, down) with pointers to the nine pixels around
// each source pixel; the edge pixels repeat outside the picture.
template <typename Rule>
void for_each_pixel(const std::uint8_t* source, int width, int height, const Rule& rule) {
    for (int y = 0; y < height; ++y) {
        const std::uint8_t* const middle = source + y * width;
        const std::uint8_t* const above = y > 0 ? middle - width : middle;
        const std::uint8_t* const below = y + 1 < height ? middle + width : middle;
        for (int x = 0; x < width; ++x) {
            const int left = x > 0 ? x - 1 : x;
            const int right = x + 1 < width ? x + 1 : x;
            rule(x, y, above, middle, below, left, right);
        }
    }
}

// Scale2x: a corner takes the color of its two neighbors when they are the same.
void scale_2x(const std::uint8_t* source, int width, int height, std::uint8_t* result) {
    const int pitch = width * 2;
    for_each_pixel(source, width, height, [=](int x, int y, const std::uint8_t* above,
                                              const std::uint8_t* middle,
                                              const std::uint8_t* below, int left, int right) {
        const std::uint8_t b = above[x];
        const std::uint8_t d = middle[left];
        const std::uint8_t e = middle[x];
        const std::uint8_t f = middle[right];
        const std::uint8_t h = below[x];
        std::uint8_t* const top = result + y * 2 * pitch + x * 2;
        std::uint8_t* const bottom = top + pitch;
        const bool edge = b != h && d != f;
        top[0] = edge && d == b ? d : e;
        top[1] = edge && b == f ? f : e;
        bottom[0] = edge && d == h ? d : e;
        bottom[1] = edge && h == f ? f : e;
    });
}

void scale_3x(const std::uint8_t* source, int width, int height, std::uint8_t* result) {
    const int pitch = width * 3;
    for_each_pixel(source, width, height, [=](int x, int y, const std::uint8_t* above,
                                              const std::uint8_t* middle,
                                              const std::uint8_t* below, int left, int right) {
        const std::uint8_t a = above[left];
        const std::uint8_t b = above[x];
        const std::uint8_t c = above[right];
        const std::uint8_t d = middle[left];
        const std::uint8_t e = middle[x];
        const std::uint8_t f = middle[right];
        const std::uint8_t g = below[left];
        const std::uint8_t h = below[x];
        const std::uint8_t i = below[right];
        std::uint8_t* const row0 = result + y * 3 * pitch + x * 3;
        std::uint8_t* const row1 = row0 + pitch;
        std::uint8_t* const row2 = row1 + pitch;
        std::fill_n(row0, 3, e);
        std::fill_n(row1, 3, e);
        std::fill_n(row2, 3, e);
        if (b == h || d == f) {
            return;
        }
        row0[0] = d == b ? d : e;
        row0[1] = (d == b && e != c) || (b == f && e != a) ? b : e;
        row0[2] = b == f ? f : e;
        row1[0] = (d == b && e != g) || (d == h && e != a) ? d : e;
        row1[2] = (b == f && e != i) || (h == f && e != c) ? f : e;
        row2[0] = d == h ? d : e;
        row2[1] = (d == h && e != i) || (h == f && e != g) ? h : e;
        row2[2] = h == f ? f : e;
    });
}

} // namespace

void Smoother::enlarge(const Framebuffer& source, int scale, std::vector<std::uint8_t>& result) {
    constexpr int kWidth = static_cast<int>(kScreenWidth);
    constexpr int kHeight = static_cast<int>(kScreenHeight);
    result.resize(source.size() * static_cast<std::size_t>(scale * scale));
    if (scale == 2) {
        scale_2x(source.data(), kWidth, kHeight, result.data());
    } else if (scale == 3) {
        scale_3x(source.data(), kWidth, kHeight, result.data());
    } else {
        half_.resize(source.size() * 4u);
        scale_2x(source.data(), kWidth, kHeight, half_.data());
        scale_2x(half_.data(), kWidth * 2, kHeight * 2, result.data());
    }
}

void Smoother::render(const FrameLayers& layers, const Palette& palette, int scale,
                      Image& output) {
    scale = std::clamp(scale, kSmoothMin, kSmoothMax);
    const int width = static_cast<int>(kScreenWidth) * scale;
    const int height = static_cast<int>(kScreenHeight) * scale;
    if (output.width != width || output.height != height) {
        output = Image(width, height);
    }
    enlarge(layers.background, scale, background_);
    enlarge(layers.sprites, scale, sprites_);
    // Put the sprites in front, in the first buffer.
    for (std::size_t i = 0; i < background_.size(); ++i) {
        const std::uint8_t sprite = sprites_[i];
        const std::uint8_t back = background_[i];
        const bool show = sprite != FrameLayers::kNoSprite
            && ((sprite & FrameLayers::kFlag) == 0u || (back & FrameLayers::kFlag) != 0u);
        background_[i] = show ? sprite : back;
    }
    colors_to_rgba(background_.data(), background_.size(), palette, output.rgba.data());
}

} // namespace recca
