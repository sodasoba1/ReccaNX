#ifndef RECCA_VIDEO_RENDERER_HPP
#define RECCA_VIDEO_RENDERER_HPP

#include "video/palette.hpp"
#include "video/ppu.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace recca {

using Framebuffer = std::array<std::uint8_t, kScreenWidth * kScreenHeight>;

// Render one completed frame from its frame-start snapshot and scanline-stamped
// write events.  Output entries are 6-bit NES palette values (0..63).
void render_frame(const VideoFrame& frame,
                  const std::array<std::uint8_t, kChrBytes>& chr_rom,
                  Framebuffer& output);

// Same as render_frame(), with a configurable per-scanline sprite limit.
// The authentic hardware limit is 8; the optional no-flicker enhancement
// passes 64 so every sprite on the line is drawn.  swap changes the colours of
// the background and the sprites.
void render_frame_with_sprite_limit(const VideoFrame& frame,
                                    const std::array<std::uint8_t, kChrBytes>& chr_rom,
                                    Framebuffer& output,
                                    unsigned max_sprites_per_line,
                                    const ColorSwap& swap = {});

// The background and the sprites of a frame before they are put together.  The low six
// bits are the NES palette value.
struct FrameLayers {
    static constexpr std::uint8_t kFlag = 0x40u;     // background: nothing drawn here;
                                                     // sprites: behind the background
    static constexpr std::uint8_t kNoSprite = 0xFFu;
    Framebuffer background{};
    Framebuffer sprites{};
};
void render_frame_layers(const VideoFrame& frame,
                         const std::array<std::uint8_t, kChrBytes>& chr_rom,
                         FrameLayers& output,
                         unsigned max_sprites_per_line,
                         const ColorSwap& swap = {});

// Convert a palette-index framebuffer to 8-bit RGB using default_nes_palette().
void framebuffer_to_rgb(const Framebuffer& framebuffer,
                        std::array<std::uint8_t, kScreenWidth * kScreenHeight * 3>& rgb);

// Convert to 8-bit RGBA with the given palette; rgba must hold 4 bytes for each color.
void colors_to_rgba(const std::uint8_t* colors, std::size_t count, const Palette& palette,
                    std::uint8_t* rgba);
void framebuffer_to_rgba(const Framebuffer& framebuffer, const Palette& palette,
                         std::uint8_t* rgba);

} // namespace recca

#endif // RECCA_VIDEO_RENDERER_HPP
