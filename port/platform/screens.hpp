#ifndef RECCA_PLATFORM_SCREENS_HPP
#define RECCA_PLATFORM_SCREENS_HPP

#include "platform/booklet.hpp"
#include "platform/canvas.hpp"
#include "platform/file_picker.hpp"
#include "platform/jukebox_page.hpp"
#include "platform/options.hpp"
#include "platform/ui_parts.hpp"

#include <string>

namespace recca::platform {

void draw_picker(Canvas& canvas, const Theme& theme, const RomBrowser& browser,
                 const std::string& status);
void draw_message(Canvas& canvas, const Theme& theme, const std::string& message);

// The options menu, with what moves on it.
// The end of a random game: its code, the result, and what the buttons do.
struct RunOver {
    std::string title;
    std::string result;
    std::string keys;
    bool buttons = false; // they work now
};
void draw_run_over(Canvas& canvas, const Theme& theme, const RunOver& over, const Area& game);

class MenuView {
public:
    static constexpr Area kPicture{352.0f, 78.0f, 240.0f, 225.0f};
    static constexpr float kRowHeight = 21.0f; // less on a page with many rows
    static constexpr float kRowLeft = platform::kRowLeft;
    static constexpr float kFullRight = platform::kFullRight;
    static constexpr float kLiveRight = 262.0f; // the game shows beside such a page
    // Pages with a picture keep the space at the right free for it; the caller draws
    // it on top, where picture_area() says.
    static float row_right(const MenuPicture& picture) {
        return picture.shown ? kPicture.x - 10.0f : picture.live ? kLiveRight : kFullRight;
    }
    // The space for the help text of a page.
    static float help_width(const MenuPicture& picture) {
        return picture.live ? kLiveRight - kRowLeft : 390.0f;
    }
    // How much of a row a value needs besides its text.
    static float value_space(const Settings& settings, MenuItem item);

    // Move on by a number of seconds.  The menu stays visible for a moment after it
    // has been closed.
    void advance(const OptionsMenu& menu, const Settings& settings, float elapsed);
    bool visible() const { return shown_ > 0.0f; }
    void draw(Canvas& canvas, const Theme& theme, const OptionsMenu& menu,
              const Settings& settings, const JukeboxPlayer& jukebox,
              const Area* marked = nullptr);

    // The buttons of the manual, over its pages.
    void draw_booklet_footer(Canvas& canvas, const Theme& theme) const;
    Booklet& booklet() { return booklet_; }
    static constexpr float kBookletFooter = 24.0f; // the space under it for the buttons
    JukeboxPage& jukebox_page() { return jukebox_page_; }
    const Area& picture_area() const { return picture_area_; } // screen pixels
    float picture_opacity() const { return picture_opacity_; }

private:
    float shown_ = 0.0f;     // 0 closed, 1 open
    float highlight_ = 0.0f; // row, between two while it moves
    float arrival_ = 0.0f;   // 1 when a page appears, then down to 0
    float direction_ = 1.0f; // the side that the page comes from
    float nudge_ = 0.0f;     // 1 when the selected value changes, then down to 0
    float clearness_ = 0.0f; // 1 while the background is being chosen
    float time_ = 0.0f;
    float row_height_ = kRowHeight;
    MenuPage page_ = MenuPage::kMain;
    int row_ = 0;
    std::string value_;
    Area picture_area_;
    float picture_opacity_ = 0.0f;
    JukeboxPage jukebox_page_;
    Booklet booklet_;

    void draw_rows(Canvas& canvas, const Theme& theme, const OptionsMenu& menu,
                   const Settings& settings, float right) const;
    void draw_value(Canvas& canvas, const Theme& theme, const OptionsMenu& menu,
                    const Settings& settings, MenuItem item, float right, float middle,
                    bool selected) const;
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_SCREENS_HPP
