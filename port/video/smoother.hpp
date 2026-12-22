#ifndef RECCA_VIDEO_SMOOTHER_HPP
#define RECCA_VIDEO_SMOOTHER_HPP

#include "video/image.hpp"
#include "video/renderer.hpp"

#include <cstdint>
#include <vector>

namespace recca {

constexpr int kSmoothMin = 2;
constexpr int kSmoothMax = 4;

// Enlarges a frame 2, 3 or 4 times and rounds the stairs in slanted edges, with the
// Scale2x and Scale3x rules.  The background and the sprites are enlarged one at a time
// and put together afterwards, so a sprite keeps its shape whatever is behind it.
class Smoother {
public:
    void render(const FrameLayers& layers, const Palette& palette, int scale, Image& output);

private:
    std::vector<std::uint8_t> half_; // between the two steps of 4 times
    std::vector<std::uint8_t> background_;
    std::vector<std::uint8_t> sprites_;

    void enlarge(const Framebuffer& source, int scale, std::vector<std::uint8_t>& result);
};

} // namespace recca

#endif // RECCA_VIDEO_SMOOTHER_HPP
