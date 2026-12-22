#include "platform/screen_look.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace recca::platform {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kPixelGap = 0.45f;   // darkness between the pixels of Dots::kPixels
constexpr float kOtherDots = 0.72f;  // light of the two other colors on a dot
constexpr float kSlotGap = 0.70f;    // light of the gap between two slots
constexpr float kMaxGain = 1.45f;

// The average of a cosine over a pixel that covers size of its periods.
float softened(float size) {
    const float angle = kPi * size;
    return angle < 0.001f ? 1.0f : std::max(std::sin(angle) / angle, 0.0f);
}

// Cosine by table: at is in periods.
class Wave {
public:
    Wave() {
        for (std::size_t i = 0; i < table_.size(); ++i) {
            table_[i] = std::cos(2.0f * kPi * static_cast<float>(i)
                                 / static_cast<float>(table_.size()));
        }
    }
    float operator()(float at) const {
        const float part = at - std::floor(at);
        return table_[static_cast<std::size_t>(part * static_cast<float>(table_.size()))
                      % table_.size()];
    }

private:
    std::array<float, 1024> table_;
};

// Light at a place in a line or column of the game: 1 in the middle, darker between two.
float between(const Wave& wave, float at, float darkness, float softness) {
    return 1.0f - darkness * (0.5f + 0.5f * wave(at) * softness);
}

// Red, green and blue light of the dot at a screen pixel.
std::array<float, 3> dot_light(Dots dots, int x, int y, int slot_height) {
    std::array<float, 3> light{1.0f, 1.0f, 1.0f};
    if (dots != Dots::kGrille && dots != Dots::kSlots) {
        return light;
    }
    for (int color = 0; color < 3; ++color) {
        light[static_cast<std::size_t>(color)] = x % 3 == color ? 1.0f : kOtherDots;
    }
    // Every second column of slots sits half a slot lower.
    const int shift = (x / 3) % 2 == 0 ? 0 : slot_height / 2;
    if (dots == Dots::kSlots && (y + shift) % slot_height == 0) {
        for (float& color : light) {
            color *= kSlotGap;
        }
    }
    return light;
}

} // namespace

CurvePoint curve_source(float x, float y) {
    constexpr float kAcross = 0.030f;
    constexpr float kDown = 0.045f;
    return {x * (1.0f + kAcross * y * y), y * (1.0f + kDown * x * x)};
}

Image make_screen_mask(const ScreenLook& look, int width, int height, int columns, int lines) {
    // With less than two pixels for a line there is no room for a gap.
    const bool room = width > 0 && height >= 2 * lines && width >= 2 * columns;
    const bool dark = look.scanlines > 0 || look.dots != Dots::kNone || look.curved;
    if (!dark || !room) {
        return Image{};
    }
    static const Wave kWave;
    const float w = static_cast<float>(width);
    const float h = static_cast<float>(height);
    const float line_softness = softened(static_cast<float>(lines) / h);
    const float column_softness = softened(static_cast<float>(columns) / w);
    const float pixel_gap = look.dots == Dots::kPixels ? kPixelGap : 0.0f;
    const float line_gap = std::max(static_cast<float>(look.scanlines) / 100.0f, pixel_gap);
    const int slot_height = std::max(4, 2 * ((height / lines + 1) / 2));

    // The dots repeat after two triads across and one slot down.
    std::vector<std::array<float, 3>> dots;
    for (int y = 0; y < slot_height; ++y) {
        for (int x = 0; x < 6; ++x) {
            dots.push_back(dot_light(look.dots, x, y, slot_height));
        }
    }
    std::vector<float> column_light(static_cast<std::size_t>(width));
    for (int x = 0; x < width; ++x) {
        const float at = (static_cast<float>(x) + 0.5f) / w * static_cast<float>(columns);
        column_light[static_cast<std::size_t>(x)] = between(kWave, at, pixel_gap, column_softness);
    }

    Image mask(width, height);
    for (int y = 0; y < height; ++y) {
        const float down = (static_cast<float>(y) + 0.5f) / h;
        const float straight = between(kWave, down * static_cast<float>(lines), line_gap,
                                       line_softness);
        for (int x = 0; x < width; ++x) {
            float light = straight * column_light[static_cast<std::size_t>(x)];
            if (look.curved) {
                const float across = (static_cast<float>(x) + 0.5f) / w;
                const CurvePoint from = curve_source(across * 2.0f - 1.0f, down * 2.0f - 1.0f);
                const float row = (from.y + 1.0f) / 2.0f * static_cast<float>(lines);
                const float column = (from.x + 1.0f) / 2.0f * static_cast<float>(columns);
                // Pixels to the nearest edge of the tube, for a smooth border.
                const float edge = std::min((1.0f - std::fabs(from.x)) * w,
                                            (1.0f - std::fabs(from.y)) * h) / 2.0f;
                light = between(kWave, row, line_gap, line_softness)
                    * between(kWave, column, pixel_gap, column_softness)
                    * (1.0f - 0.10f * (from.x * from.x + from.y * from.y))
                    * std::clamp(edge / 1.5f, 0.0f, 1.0f);
            }
            const std::array<float, 3>& dot =
                dots[static_cast<std::size_t>((y % slot_height) * 6 + x % 6)];
            std::uint8_t* const out = mask.pixel(x, y);
            for (std::size_t color = 0; color < 3u; ++color) {
                out[color] = static_cast<std::uint8_t>(light * dot[color] * 255.0f + 0.5f);
            }
            out[3] = 255u;
        }
    }
    return mask;
}

float mask_gain(const Image& mask) {
    if (mask.empty()) {
        return 1.0f;
    }
    double sum = 0.0;
    for (std::size_t i = 0; i < mask.rgba.size(); i += 4u) {
        sum += mask.rgba[i] + mask.rgba[i + 1u] + mask.rgba[i + 2u];
    }
    const double average = sum / (static_cast<double>(mask.rgba.size() / 4u) * 3.0 * 255.0);
    return static_cast<float>(std::clamp(1.0 / std::max(average, 0.01),
                                         1.0, static_cast<double>(kMaxGain)));
}

} // namespace recca::platform
