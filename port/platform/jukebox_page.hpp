#ifndef RECCA_PLATFORM_JUKEBOX_PAGE_HPP
#define RECCA_PLATFORM_JUKEBOX_PAGE_HPP

#include "platform/canvas.hpp"
#include "platform/jukebox_player.hpp"
#include "platform/theme.hpp"
#include "platform/ui_parts.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

namespace recca::platform {

// What the program has to do after a key on the page.
enum class PageAction {
    kNone,     // the key means nothing here
    kDone,
    kFind,     // ask for a text to look for
    kFavorite, // mark the track
};

// The jukebox on the screen, on a sheet that the caller draws: the list, or a large picture
// of the sound.
class JukeboxPage {
public:
    void advance(float elapsed) { time_ += elapsed; }
    PageAction press(JukeboxPlayer& player, JukeboxOptions& options, UiKey key);
    bool shows_view() const { return view_open_; }
    void show_view(bool open) { view_open_ = open; }

    // How long the list is on the screen; tell the jukebox with set_page_rows().
    static std::size_t rows_shown(const PageLayout& page);
    // In the header: what plays, or another title.  left: where the space for it starts.
    void draw_title(Canvas& canvas, const Theme& theme, const PageLayout& page, const Jukebox& jukebox,
                    const std::string& otherwise, float left);
    // The player at the top, then what the list shows, then the list.
    void draw(Canvas& canvas, const Theme& theme, const PageLayout& page, const JukeboxPlayer& player,
              const JukeboxOptions& options) const;
    // The buttons, with what B does while no folder is open.
    void draw_footer(Canvas& canvas, const Theme& theme, const PageLayout& page, const JukeboxPlayer& player,
                     const char* back) const;

private:
    float time_ = 0.0f;
    float title_since_ = 0.0f;
    std::uint32_t starts_ = 0;
    bool view_open_ = false;
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_JUKEBOX_PAGE_HPP
