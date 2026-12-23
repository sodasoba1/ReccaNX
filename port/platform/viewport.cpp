#include "platform/viewport.hpp"

#include "video/ppu.hpp"

#include <algorithm>
#include <cmath>

namespace recca::platform {
namespace {

constexpr double kScreenRatio =
    static_cast<double>(recca::kScreenWidth) / recca::kScreenHeight;

double pixel_aspect(Aspect aspect) {
    switch (aspect) {
    case Aspect::kNes:
        return 8.0 / 7.0;
    case Aspect::kTv:
        return (4.0 / 3.0) / kScreenRatio;
    default:
        return 1.0;
    }
}

} // namespace

Viewport compute_viewport(int out_w, int out_h, int src_w, int src_h,
                          Scaling scaling, Aspect aspect, Side side, int size) {
    if (scaling == Scaling::kStretch) {
        return Viewport{0, 0, out_w, out_h};
    }
    const double shape = src_w * pixel_aspect(aspect);
    double scale = std::min(out_w / shape, static_cast<double>(out_h) / src_h)
        * std::clamp(size, kPictureSizeMin, kPictureSizeMax) / kPictureSizeMax;
    if (scaling == Scaling::kInteger && scale >= 1.0) {
        scale = std::floor(scale);
    }
    const int width = std::min(out_w, static_cast<int>(std::lround(shape * scale)));
    const int height = std::min(out_h, static_cast<int>(std::lround(src_h * scale)));
    const int left = side == Side::kLeft ? 0 : side == Side::kRight ? out_w - width
                                                                    : (out_w - width) / 2;
    return Viewport{left, (out_h - height) / 2, width, height};
}

} // namespace recca::platform
