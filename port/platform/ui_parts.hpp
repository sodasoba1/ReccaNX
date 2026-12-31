#ifndef RECCA_PLATFORM_UI_PARTS_HPP
#define RECCA_PLATFORM_UI_PARTS_HPP

#include "platform/canvas.hpp"
#include "platform/theme.hpp"

#include <string>

namespace recca::platform {

// The places on a page of the menu, in layout units.
constexpr Area kSheet{28.0f, 14.0f, 584.0f, 332.0f};
constexpr float kSheetRadius = 10.0f;
constexpr float kInsideLeft = kSheet.x + 16.0f;
constexpr float kInsideRight = kSheet.x + kSheet.width - 16.0f;
constexpr float kHeaderMiddle = kSheet.y + 26.0f;
constexpr float kHeaderLine = kSheet.y + 50.0f;
constexpr float kFirstRow = kSheet.y + 60.0f;
constexpr float kFooterMiddle = kSheet.y + kSheet.height - 15.0f;
constexpr float kRowsHeight = 241.0f; // all rows of a page together
constexpr float kLogoSize = 36.0f;
constexpr float kRowLeft = 44.0f;
constexpr float kFullRight = 596.0f;

constexpr float kValuePadding = 10.0f;
constexpr float kChevronSpace = 14.0f;
constexpr float kSwatchSpace = 16.0f;
constexpr float kCheckSize = 13.0f;
constexpr int kLevelSteps = 10;
constexpr float kLevelStep = 7.0f;
constexpr float kLevelSpace = kLevelSteps * kLevelStep + 6.0f;
constexpr Color kWhite{255, 255, 255};

// Where the parts of a page are.  Without changes it is the sheet of the menu.
struct PageLayout {
    float left = kInsideLeft;
    float right = kInsideRight;
    float header = kHeaderMiddle; // middle of its text
    float first_row = kFirstRow;
    float footer = kFooterMiddle;
    float player = 44.0f; // height of the player in the jukebox

    // The whole screen, for a layer without an offset.
    static PageLayout whole(const Canvas& canvas);
};

// pointing is 1 for right, -1 for left.
void draw_chevron(Canvas& canvas, float x, float middle, float pointing, Color color);
void draw_star(Canvas& canvas, float x, float middle, float radius, Color color);
void draw_checkbox(Canvas& canvas, const Theme& theme, float right, float middle, bool on,
                   bool selected);
void draw_level(Canvas& canvas, const Theme& theme, float left, float middle, float level);
// The box, the header with the title at its right, and the line under it.
void draw_sheet(Canvas& canvas, const Theme& theme, const std::string& title, float opacity,
                float right = kInsideRight);
// The same for a page that takes the whole screen.
void draw_whole_page(Canvas& canvas, const Theme& theme, const PageLayout& page);
// Recca's logo, at the left of the header.  Returns where it ends.
float draw_game_logo(Canvas& canvas, const Theme& theme);
// Text from left to right in the middle of the header.  If it is too long it moves along;
// seconds: since it is there.
void draw_moving_title(Canvas& canvas, const Theme& theme, const std::string& title, float left,
                       float right, float seconds, float middle = kHeaderMiddle);
// A button name in a circle and what it does; ends at right.  Returns its left end.
float draw_hint(Canvas& canvas, const Theme& theme, float right, const std::string& button,
                const std::string& action, float middle = kFooterMiddle);
void draw_highlight(Canvas& canvas, const Theme& theme, float top, float right,
                    float row_height, float left = kRowLeft);

} // namespace recca::platform

#endif // RECCA_PLATFORM_UI_PARTS_HPP
