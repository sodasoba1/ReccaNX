#include "video/scaler.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace recca {

Image scale_integer(const Image& source, int factor) {
    if (factor < 1) {
        factor = 1;
    }
    return scale_image(source, source.width * factor, source.height * factor,
                       ScaleFilter::kNearest);
}

Image scale_image(const Image& source, int target_width, int target_height,
                  ScaleFilter filter) {
    if (source.empty() || target_width <= 0 || target_height <= 0) {
        return Image{};
    }
    Image out(target_width, target_height);
    if (filter == ScaleFilter::kNearest) {
        for (int y = 0; y < target_height; ++y) {
            const int sy = std::min(source.height - 1,
                                    static_cast<int>((static_cast<long long>(y) * source.height)
                                                     / target_height));
            for (int x = 0; x < target_width; ++x) {
                const int sx = std::min(source.width - 1,
                                        static_cast<int>((static_cast<long long>(x) * source.width)
                                                         / target_width));
                const std::uint8_t* src = source.pixel(sx, sy);
                std::uint8_t* dst = out.pixel(x, y);
                dst[0] = src[0];
                dst[1] = src[1];
                dst[2] = src[2];
                dst[3] = src[3];
            }
        }
        return out;
    }
    for (int y = 0; y < target_height; ++y) {
        const float fy = (static_cast<float>(y) + 0.5f)
            * static_cast<float>(source.height) / static_cast<float>(target_height) - 0.5f;
        const int y0 = std::clamp(static_cast<int>(std::floor(fy)), 0, source.height - 1);
        const int y1 = std::min(source.height - 1, y0 + 1);
        const float ty = std::clamp(fy - static_cast<float>(y0), 0.0f, 1.0f);
        for (int x = 0; x < target_width; ++x) {
            const float fx = (static_cast<float>(x) + 0.5f)
                * static_cast<float>(source.width) / static_cast<float>(target_width) - 0.5f;
            const int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, source.width - 1);
            const int x1 = std::min(source.width - 1, x0 + 1);
            const float tx = std::clamp(fx - static_cast<float>(x0), 0.0f, 1.0f);
            const std::uint8_t* p00 = source.pixel(x0, y0);
            const std::uint8_t* p10 = source.pixel(x1, y0);
            const std::uint8_t* p01 = source.pixel(x0, y1);
            const std::uint8_t* p11 = source.pixel(x1, y1);
            std::uint8_t* dst = out.pixel(x, y);
            for (int channel = 0; channel < 4; ++channel) {
                const float top = static_cast<float>(p00[channel]) * (1.0f - tx)
                    + static_cast<float>(p10[channel]) * tx;
                const float bottom = static_cast<float>(p01[channel]) * (1.0f - tx)
                    + static_cast<float>(p11[channel]) * tx;
                const float value = top * (1.0f - ty) + bottom * ty;
                dst[channel] = static_cast<std::uint8_t>(
                    std::clamp(std::lround(value), 0L, 255L));
            }
        }
    }
    return out;
}

} // namespace recca
