#include "video/palette.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <iterator>
#include <tuple>

namespace recca {
namespace {

struct Rgb {
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
};

Rgb unpack(std::uint32_t color) {
    return {((color >> 16u) & 0xFFu) / 255.0, ((color >> 8u) & 0xFFu) / 255.0,
            (color & 0xFFu) / 255.0};
}

std::uint32_t pack(const Rgb& color) {
    const auto byte = [](double value) {
        return static_cast<std::uint32_t>(std::lround(std::clamp(value, 0.0, 1.0) * 255.0));
    };
    return (byte(color.r) << 16u) | (byte(color.g) << 8u) | byte(color.b);
}

double luma(const Rgb& color) {
    return 0.299 * color.r + 0.587 * color.g + 0.114 * color.b;
}

// Decode the 2C02's composite signal the way a TV does.  A colour is a square
// wave between two voltages; the hue is its phase against the colour burst.
Palette ntsc_palette() {
    constexpr double kLow[4] = {0.228, 0.312, 0.552, 0.880};
    constexpr double kHigh[4] = {0.616, 0.840, 1.100, 1.100};
    constexpr double kBlack = 0.312;
    constexpr double kWhite = 1.100;
    constexpr int kPhases = 12;
    constexpr double kPi = 3.14159265358979323846;
    Palette palette{};
    for (std::size_t index = 0; index < palette.size(); ++index) {
        const int hue = static_cast<int>(index & 0x0Fu);
        const std::size_t level = index >> 4u;
        double y = 0.0;
        double i = 0.0;
        double q = 0.0;
        for (int phase = 0; phase < kPhases; ++phase) {
            const bool high = hue == 0 || (hue < 13 && (hue + phase) % kPhases < 6);
            const double volts = hue > 13 ? kBlack : high ? kHigh[level] : kLow[level];
            const double signal = (volts - kBlack) / (kWhite - kBlack) / kPhases;
            // Burst is hue 8; the decoder's I axis is 33 degrees off B-Y.
            const double angle = kPi * (phase + 3.9) / 6.0;
            y += signal;
            i += signal * std::cos(angle) * 1.6;
            q += signal * std::sin(angle) * 1.6;
        }
        palette[index] = pack({y + 0.956 * i + 0.621 * q, y - 0.272 * i - 0.647 * q,
                               y - 1.105 * i + 1.702 * q});
    }
    return palette;
}

// The RP2C03 of the PlayChoice-10 arcade machine puts out RGB directly, three
// bits a channel, so its colours are exact.  One octal digit each for red, green
// and blue (nesdev.org/wiki/PPU_palettes, "2C03 and 2C05").
Palette playchoice_palette() {
    constexpr std::uint16_t kLevels[] = {
        0333, 0014, 0006, 0326, 0403, 0503, 0510, 0420,
        0320, 0120, 0031, 0040, 0022, 0000, 0000, 0000,
        0555, 0036, 0027, 0407, 0507, 0704, 0700, 0630,
        0430, 0140, 0040, 0053, 0044, 0000, 0000, 0000,
        0777, 0357, 0447, 0637, 0707, 0737, 0740, 0750,
        0660, 0360, 0070, 0276, 0077, 0000, 0000, 0000,
        0777, 0567, 0657, 0757, 0747, 0755, 0764, 0772,
        0773, 0572, 0473, 0276, 0467, 0000, 0000, 0000,
    };
    Palette palette{};
    static_assert(std::size(kLevels) == std::tuple_size<Palette>::value);
    std::transform(std::begin(kLevels), std::end(kLevels), palette.begin(),
                   [](std::uint16_t levels) {
        return pack({((levels >> 6u) & 7u) / 7.0, ((levels >> 3u) & 7u) / 7.0,
                     (levels & 7u) / 7.0});
    });
    return palette;
}

// Every colour of the default palette, scaled away from or towards its grey and
// multiplied by a tint.
Palette graded(double saturation, const Rgb& tint) {
    Palette palette{};
    std::transform(default_nes_palette().begin(), default_nes_palette().end(),
                   palette.begin(), [&](std::uint32_t source) {
        const Rgb color = unpack(source);
        const double gray = luma(color);
        return pack({(gray + (color.r - gray) * saturation) * tint.r,
                     (gray + (color.g - gray) * saturation) * tint.g,
                     (gray + (color.b - gray) * saturation) * tint.b});
    });
    return palette;
}

// One-colour screens: brightness runs from dark to light.
Palette ramp(const Rgb& dark, const Rgb& light) {
    Palette palette{};
    std::transform(default_nes_palette().begin(), default_nes_palette().end(),
                   palette.begin(), [&](std::uint32_t source) {
        const double gray = luma(unpack(source));
        return pack({dark.r + (light.r - dark.r) * gray, dark.g + (light.g - dark.g) * gray,
                     dark.b + (light.b - dark.b) * gray});
    });
    return palette;
}

} // namespace

const Palette& default_nes_palette() {
    static const Palette palette = {
        0x666666u, 0x002A88u, 0x1412A7u, 0x3B00A4u, 0x5C007Eu, 0x6E0040u, 0x6C0600u, 0x561D00u,
        0x333500u, 0x0B4800u, 0x005200u, 0x004F08u, 0x00404Du, 0x000000u, 0x000000u, 0x000000u,
        0xADADADu, 0x155FD9u, 0x4240FFu, 0x7527FEu, 0xA01ACCu, 0xB71E7Bu, 0xB53120u, 0x994E00u,
        0x6B6D00u, 0x388700u, 0x0C9300u, 0x008F32u, 0x007C8Du, 0x000000u, 0x000000u, 0x000000u,
        0xFFFEFFu, 0x64B0FFu, 0x9290FFu, 0xC676FFu, 0xF36AFFu, 0xFE6ECCu, 0xFE8170u, 0xEA9E22u,
        0xBCBE00u, 0x88D800u, 0x5CE430u, 0x45E082u, 0x48CDDEu, 0x4F4F4Fu, 0x000000u, 0x000000u,
        0xFFFEFFu, 0xC0DFFFu, 0xD3D2FFu, 0xE8C8FFu, 0xFBC2FFu, 0xFEC4EAu, 0xFECCC5u, 0xF7D8A5u,
        0xE4E594u, 0xCFEF96u, 0xBDF4ABu, 0xB3F3CCu, 0xB5EBF2u, 0xB8B8B8u, 0x000000u, 0x000000u,
    };
    return palette;
}

std::vector<NamedPalette> built_in_palettes() {
    return {
        {"DEFAULT", default_nes_palette()},
        {"NTSC TV", ntsc_palette()},
        {"PLAYCHOICE-10", playchoice_palette()},
        {"VIVID", graded(1.45, {1.0, 1.0, 1.0})},
        {"SOFT", graded(0.65, {1.0, 1.0, 1.0})},
        {"WARM", graded(1.0, {1.0, 0.93, 0.78})},
        {"COOL", graded(1.0, {0.82, 0.94, 1.0})},
        {"GRAY", graded(0.0, {1.0, 1.0, 1.0})},
        {"SEPIA", ramp({0.08, 0.04, 0.02}, {1.0, 0.90, 0.70})},
        {"GREEN LCD", ramp({0.06, 0.14, 0.06}, {0.68, 0.78, 0.18})},
        {"AMBER", ramp({0.05, 0.02, 0.0}, {1.0, 0.72, 0.10})},
        {"RED LED", ramp({0.0, 0.0, 0.0}, {1.0, 0.10, 0.08})},
    };
}

bool load_palette_file(const std::string& path, Palette& palette) {
    constexpr std::size_t kFileBytes = std::tuple_size<Palette>::value * 3u;
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return false;
    }
    std::array<std::uint8_t, kFileBytes> bytes{};
    const bool complete = std::fread(bytes.data(), 1, bytes.size(), file) == bytes.size();
    const bool seeked = std::fseek(file, 0, SEEK_END) == 0;
    const long size = std::ftell(file);
    std::fclose(file);
    if (!complete || !seeked || size <= 0
        || static_cast<std::size_t>(size) % kFileBytes != 0u) {
        return false;
    }
    for (std::size_t index = 0; index < palette.size(); ++index) {
        palette[index] = (static_cast<std::uint32_t>(bytes[index * 3u]) << 16u)
            | (static_cast<std::uint32_t>(bytes[index * 3u + 1u]) << 8u)
            | bytes[index * 3u + 2u];
    }
    return true;
}

} // namespace recca
