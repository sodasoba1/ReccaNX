#ifndef RECCA_VIDEO_SCALER_HPP
#define RECCA_VIDEO_SCALER_HPP

#include "video/image.hpp"

namespace recca {

enum class ScaleFilter {
    kNearest,
    kBilinear,
};

// Integer nearest-neighbor upscale (factor >= 1).  Every native pixel becomes
// an exact factor x factor block, so integer scaling stays pixel-sharp.
Image scale_integer(const Image& source, int factor);

// Arbitrary-size upscale with nearest or bilinear filtering.  Used for the
// software screenshot/headless path and by the HD renderer when needed.
Image scale_image(const Image& source, int target_width, int target_height,
                  ScaleFilter filter);

} // namespace recca

#endif // RECCA_VIDEO_SCALER_HPP
