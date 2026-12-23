#ifndef RECCA_PLATFORM_VIEWPORT_HPP
#define RECCA_PLATFORM_VIEWPORT_HPP

#include "platform/options.hpp"

namespace recca::platform {

struct Viewport {
    int x;
    int y;
    int width;
    int height;
};

// Where to draw a picture of src_w x src_h NES pixels on the output.  size is a percentage of
// the space there is; whole pixels come first when scaling is kInteger.
Viewport compute_viewport(int out_w, int out_h, int src_w, int src_h,
                          Scaling scaling, Aspect aspect, Side side = Side::kMiddle,
                          int size = kPictureSizeMax);

} // namespace recca::platform

#endif // RECCA_PLATFORM_VIEWPORT_HPP
