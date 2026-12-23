#ifndef RECCA_PLATFORM_THEME_HPP
#define RECCA_PLATFORM_THEME_HPP

#include "platform/canvas.hpp"

namespace recca::platform {

// The colors to choose from, saved by number.  The first two are the logo's.
struct NamedColor {
    const char* name;
    Color color;
};
constexpr NamedColor kUiColors[] = {
    {"RED", {224, 78, 59}},     {"YELLOW", {243, 220, 21}}, {"ORANGE", {242, 135, 40}},
    {"GREEN", {78, 200, 104}},  {"TEAL", {44, 196, 180}},   {"BLUE", {74, 138, 240}},
    {"PURPLE", {156, 100, 236}}, {"PINK", {240, 98, 168}},   {"WHITE", {236, 238, 244}},
    {"GRAY", {128, 136, 152}},
};
constexpr int kUiColorCount = static_cast<int>(sizeof(kUiColors) / sizeof(kUiColors[0]));

// For the overlay, which can have colors that would not suit the menu.
constexpr NamedColor kOverlayColors[] = {
    {"RED", {224, 78, 59}},      {"YELLOW", {243, 220, 21}}, {"ORANGE", {242, 135, 40}},
    {"GREEN", {78, 200, 104}},   {"TEAL", {44, 196, 180}},   {"BLUE", {74, 138, 240}},
    {"PURPLE", {156, 100, 236}}, {"PINK", {240, 98, 168}},   {"WHITE", {236, 238, 244}},
    {"GRAY", {128, 136, 152}},   {"BLACK", {0, 0, 0}},       {"GOLD", {255, 190, 70}},
    {"LIME", {176, 240, 60}},    {"SKY", {120, 206, 255}},   {"VIOLET", {200, 160, 255}},
    {"CREAM", {255, 240, 206}},  {"NAVY", {14, 24, 72}},     {"MAROON", {80, 12, 24}},
    {"FOREST", {10, 56, 32}},
};
constexpr int kOverlayColorCount =
    static_cast<int>(sizeof(kOverlayColors) / sizeof(kOverlayColors[0]));

struct NamedTheme {
    const char* name;
    int main; // numbers in kUiColors
    int second;
};
constexpr NamedTheme kThemes[] = {
    {"RECCA", 0, 1}, {"OCEAN", 5, 4}, {"TOXIC", 3, 1},
    {"NEON", 6, 7},  {"EMBER", 2, 1}, {"MONO", 9, 8},
};
constexpr int kThemeCount = static_cast<int>(sizeof(kThemes) / sizeof(kThemes[0]));

// The colors that the menus and the overlay use, made from the two chosen ones.
struct Theme {
    static Color darkened(Color color) {
        const float light = 0.3f * static_cast<float>(color.r) + 0.59f * static_cast<float>(color.g)
            + 0.11f * static_cast<float>(color.b);
        return mix(Color{0, 0, 0}, color, light > 140.0f ? 105.0f / light : 0.75f);
    }

    Color main;
    Color second;
    Color highlight; // main, dark enough for white text on it
    Color panel;     // nearly black, with a hint of main
    Color edge;
    Color text{240, 240, 244};
    Color dim;

    Theme(int main_color, int second_color)
        : main(kUiColors[main_color].color), second(kUiColors[second_color].color),
          highlight(darkened(main)),
          panel(mix(Color{13, 11, 16}, main, 0.05f)), edge(mix(panel, main, 0.55f)),
          dim(mix(Color{166, 162, 174}, main, 0.12f)) {}
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_THEME_HPP
