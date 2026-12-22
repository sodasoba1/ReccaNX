#ifndef RECCA_VIDEO_PALETTE_HPP
#define RECCA_VIDEO_PALETTE_HPP

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace recca {

// The RGB colour (0xRRGGBB) of each of the 64 NES colour numbers.
using Palette = std::array<std::uint32_t, 64>;

// Mesen 2.1.1's default 2C02 palette (see UI/ViewModels/NesConfigViewModel.cs
// and Core/NES/NesDefaultVideoFilter.cpp).
const Palette& default_nes_palette();

struct NamedPalette {
    std::string name;
    Palette colors{};
};

// The palettes that come with the port, computed here.  The first one is
// default_nes_palette().
std::vector<NamedPalette> built_in_palettes();

// Read a .pal file as emulators use it: 64 RGB triples, 192 bytes.  Longer files
// with one set per emphasis mode are accepted too; only the first set is used.
bool load_palette_file(const std::string& path, Palette& palette);

// A colour swap turns the hue wheel of the NES: hues 1..12 move on by steps,
// greys and brightness stay.
constexpr int kHueCount = 12;
struct ColorSwap {
    int background = 0; // 0..kHueCount - 1
    int sprites = 0;
};
constexpr std::uint8_t swap_hue(std::uint8_t color, int steps) {
    const int hue = color & 0x0F;
    if (hue == 0 || hue > kHueCount) {
        return color;
    }
    return static_cast<std::uint8_t>((color & 0x30) | ((hue - 1 + steps) % kHueCount + 1));
}

} // namespace recca

#endif // RECCA_VIDEO_PALETTE_HPP
