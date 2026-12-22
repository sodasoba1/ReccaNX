#ifndef RECCA_VIDEO_ENHANCED_HPP
#define RECCA_VIDEO_ENHANCED_HPP

#include "video/hd_pack.hpp"
#include "video/image.hpp"
#include "video/renderer.hpp"
#include "video/scaler.hpp"

#include <array>
#include <cstdint>

namespace recca {

struct EnhanceOptions {
    bool no_flicker = false;        // draw all 64 sprites per line instead of 8
    int scale = 1;                  // software output scale when no HD pack is used
    ScaleFilter filter = ScaleFilter::kNearest;
    const HdPack* hd_pack = nullptr;  // non-null enables HD tile replacements
    // Colours of the tiles that the HD pack does not replace.
    Palette palette = default_nes_palette();
    ColorSwap swap;
};

// Render one frame with the selected enhancements.  With all options off
// (no_flicker=false, scale=1, filter=nearest, hd_pack=nullptr) the RGBA output
// is pixel-identical to render_frame() + framebuffer_to_rgb().
void render_frame_enhanced(const VideoFrame& frame,
                           const std::array<std::uint8_t, kChrBytes>& chr_rom,
                           const EnhanceOptions& options,
                           Image& output);

} // namespace recca

#endif // RECCA_VIDEO_ENHANCED_HPP
