#ifndef RECCA_PLATFORM_SCREEN_LOOK_HPP
#define RECCA_PLATFORM_SCREEN_LOOK_HPP

#include "video/image.hpp"

namespace recca::platform {

// The dots that a screen is made of.  Saved by number.
enum class Dots { kNone, kGrille, kSlots, kPixels, kCount };

// What makes the picture look like one on an old screen.
struct ScreenLook {
    int scanlines = 0;       // darkness between the lines in percent, up to 75
    Dots dots = Dots::kNone;
    int glow = 0;            // light around bright parts, 0..kGlowMax
    bool curved = false;

    bool operator==(const ScreenLook& other) const {
        return scanlines == other.scanlines && dots == other.dots && glow == other.glow
            && curved == other.curved;
    }
};
constexpr int kGlowMax = 3;

// Ready-made looks for the menu.
struct NamedLook {
    const char* name;
    ScreenLook look;
};
constexpr NamedLook kLooks[] = {
    {"CLEAN", {0, Dots::kNone, 0, false}},
    {"SCANLINES", {50, Dots::kNone, 0, false}},
    {"ARCADE", {50, Dots::kGrille, 1, false}},
    {"OLD TV", {50, Dots::kSlots, 2, true}},
    {"HANDHELD", {0, Dots::kPixels, 0, false}},
};
constexpr int kLookCount = static_cast<int>(sizeof(kLooks) / sizeof(kLooks[0]));

// Where a point of a curved picture comes from; both are -1..1 from the middle.
struct CurvePoint {
    float x;
    float y;
};
CurvePoint curve_source(float x, float y);

// The part of the look that darkens, as a picture to multiply with: scanlines, dots and
// the edge of a curved screen.  It is calculated for exactly width x height screen
// pixels that show lines x columns of the game.  Each pixel gets the average over its
// area, so the pattern stays even when a line is not a whole number of pixels, such as
// 4.5 at 1080p.  Empty when nothing gets darker.
Image make_screen_mask(const ScreenLook& look, int width, int height, int columns, int lines);

// How much brighter the picture has to be to make up for the mask, from 1.
float mask_gain(const Image& mask);

} // namespace recca::platform

#endif // RECCA_PLATFORM_SCREEN_LOOK_HPP
