#ifndef RECCA_PLATFORM_OPTIONS_HPP
#define RECCA_PLATFORM_OPTIONS_HPP

#include "platform/boot.hpp"
#include "audio/sound_stage.hpp"
#include "platform/input.hpp"
#include "platform/jukebox.hpp"
#include "platform/music.hpp"
#include "platform/overlay.hpp"
#include "platform/screen_look.hpp"
#include "video/palette.hpp"

#include <array>
#include <string>
#include <vector>

namespace recca::platform {

enum class Scaling { kInteger, kFit, kStretch, kCount };
enum class Aspect { kSquare, kNes, kTv, kCount };
// Covered: a panel in the colors of the menu hides it, with room for the overlay.
enum class StatusLine { kShown, kCutOff, kCovered, kCount };
enum class Filter { kNearest, kSharp, kSmooth, kCount };

// Everything the options menu can change.  The defaults show the original
// picture, so every enhancement is opt-in.
struct Settings {
    // Video
    Scaling scaling = Scaling::kInteger;
    Aspect aspect = Aspect::kSquare;
    Filter filter = Filter::kNearest;
    ScreenLook look;
    bool smoothed_tiles = false;     // round the stairs in the graphics
    bool crop_edges = false;         // hide the 8 lines a TV cut off at top and bottom
    StatusLine status_line = StatusLine::kShown; // the game's own, during play
    bool no_flicker = false;         // no limit of 8 sprites per scanline
    bool hd_pack_enabled = true;     // used only when an HD pack is loaded
    bool custom_sprites = true;      // used only when an edited sheet is loaded
    Turn turn = Turn::kOff;          // TATE mode
    std::string background;          // a file in the background folder; empty = black
    // Overlay
    OverlayLayout overlay;
    OverlayLayout own_overlay;       // comes back after trying the presets
    OverlaySize overlay_size = OverlaySize::kSmall;
    int overlay_font = 0;            // a number in kFaceNames
    BoxStyle overlay_boxes = BoxStyle::kSolid;
    bool overlay_labels = true;
    // Menu look: numbers in kUiColors
    int main_color = kThemes[0].main;
    int second_color = kThemes[0].second;
    bool motion = true;              // slides and fades
    // Colors
    std::string palette = "DEFAULT"; // a built-in one or a .pal file, by name
    ColorSwap swap;
    // Audio
    int volume = 10;                 // 0..10, everything
    int music_volume = 10;           // 0..10, the music's share of it
    int effects_volume = 10;         // 0..10
    std::array<MusicChoice, kTrackCount> music; // by game track
    RandomMusic random_music = RandomMusic::kOff; // for the tracks without a choice
    bool listen = true;              // play the music while choosing it
    // Experimental
    ChannelOptions channels = without_pops();
    StageOptions stage;
    bool reduce_flashing = false;    // soften sudden changes in brightness
    JukeboxOptions jukebox;
    // Controls
    PadMap pad_map = kDefaultPadMap;
    bool stick = true;               // left stick also moves the ship
    bool turn_controls = false;      // directions turn with the picture
    // Game.  The first three decide what a launch and RESET show.
    bool show_intro = true;          // off = straight to the title screen
    bool show_logo = false;          // the unused logo screen, after the intro
    bool open_last_mode = false;     // skip all that and start boot.mode
    bool logging = true;             // write the log file
    bool no_slowdown = true;         // busy scenes keep their speed, unlike on a NES
    bool infinite_lives = false;     // applies to every mode, also mid-game
    bool enemy_00 = false;           // unused enemies in stage 1
    bool enemy_3e = false;
    BootOptions boot;                // the last mode and the choices in the windows

    static ChannelOptions without_pops() {
        ChannelOptions result;
        result.no_pops = true;
        return result;
    }

    // Set by the frontend, never saved.
    std::vector<std::string> palette_names{"DEFAULT"};
    MusicFiles music_files; // nullptr while the folder is still being read
    std::vector<std::string> background_files;
    bool has_hd_pack = false;
    bool has_custom_sprites = false;
};

// Text file with one "name=value" line per setting.  Unknown names and bad
// values are ignored, so old and hand-edited files stay usable.
std::string settings_to_text(const Settings& settings);
void settings_from_text(const std::string& text, Settings& settings);
bool load_settings(const std::string& path, Settings& settings);
bool save_settings(const std::string& path, const Settings& settings);

enum class MenuPage {
    kMain, kPlay, kOptions, kVideo, kFilters, kOverlay, kOverlayPart, kColors, kAudio,
    kMusic, kControls, kPadButtons, kLook, kExperimental, kJukebox, kOverlayText, kArrange,
    kUnusedEnemies,
    // One window for each mode, opened from kPlay.
    kStageSelect, kBossPractice, kScoreAttack, kTimeAttack, kZankiMode,
};

enum class MenuItem {
    kResume, kPlay, kOptions, kVideo, kColors, kAudio, kControls,
    kSaveState, kLoadState, kReset, kExit,
    kStageSelect, kBossPractice, kScoreAttack, kTimeAttack, kZankiMode, kSoundTest,
    kStage, kBoss, kTimeLimit, kStartGame,
    kIntro, kLogoScreen, kOpenLastMode, kNoSlowdown, kInfiniteLives, kUnusedEnemies,
    kEnemy00, kEnemy3E,
    kScaling, kAspect, kFilters, kCropEdges, kStatusLine, kNoFlicker, kHdPack,
    kCustomSprites, kBackground, kOverlay, kTurn,
    kScreenLook, kScanlines, kDots, kGlow, kCurved, kFilter, kSmoothedTiles,
    // In the order of OverlayPart: left and right change the place, A opens kOverlayPart.
    kFps, kMusicName, kScore, kHighScore, kLives, kEnergy, kSpeed, kTime, kButtons,
    kLayout, kArrange, kOverlayText, kOverlayFont, kOverlaySize, kBoxes, kLabels, kPlace, kOrder,
    kJoin, kPartSize, kMovePart, kPutBack,
    kPalette, kSwapBackground, kSwapSprites, kSample,
    kVolume, kMusicVolume, kEffectsVolume, kChangeMusic,
    kTrack, kMusicFile, kSong, kUseMusic, kListen, kRandomMusic, kNoPops,
    kStick, kTurnControls, kPadButtons,
    // In the order of PadButton
    kPadA, kPadB, kPadX, kPadY, kPadL, kPadR, kPadZL, kPadZR, kPadPlus, kPadMinus, kPadLeftStick,
    kPadRightStick, kPadDefaults,
    kExperimental, kStereo, kOutput, kBass, kRoom, kSmoothTriangle, kSoftNoise, kClonePulses,
    kReduceFlashing, kJukebox,
    kLogging, kLook, kTheme, kMainColor, kSecondColor, kMotion,
    kBack,
};

// What the frontend must do after a menu key press.
enum class MenuAction { kNone, kSaveState, kLoadState, kReset, kStartGame, kExit };

// The picture that a page shows next to its items.
struct MenuPicture {
    bool shown = false;
    bool current_game = false; // the paused game, otherwise the start of boot
    bool live = false;         // none, but the game stays visible beside a narrow page
    bool overlay = false;      // a small screen with the overlay, drawn by MenuView
    bool arrange = false;      // no page, only the game and the overlay itself
    BootOptions boot;
};

class OptionsMenu {
public:
    bool is_open() const { return open_; }
    void open();
    void close();

    MenuPage page() const { return page_; }
    int selected() const { return selected_; }
    MenuItem selected_item(const Settings& settings) const;
    // Visible items of the current page.
    std::vector<MenuItem> items(const Settings& settings) const;

    void move(const Settings& settings, int delta);
    MenuAction activate(Settings& settings);       // A
    void adjust(Settings& settings, int direction); // left / right
    void back(Settings& settings);                 // B: previous page, or close

    const char* title() const;
    const char* label(MenuItem item) const;
    std::string value(const Settings& settings, MenuItem item) const;
    // Checkboxes also have the value "[X]" or "[ ]".
    static bool is_checkbox(MenuItem item);
    static bool opens_page(MenuItem item);
    // 0..1 for a setting with a scale, otherwise negative.
    static float level(const Settings& settings, MenuItem item);
    // One line of help for the selected item.
    const char* help(const Settings& settings) const;
    MenuPicture picture(const Settings& settings) const;

    // The game track on the MUSIC page, and the music shown for it.  The page only
    // plays that music until the user turns USE IT on.
    int track() const { return track_; }
    const MusicChoice& music() const { return music_; }
    void set_music(const MusicChoice& music) { music_ = music; }
    // The jukebox was opened to choose that music, and B brings it back.
    bool choosing_music() const { return choosing_music_; }
    void set_track(const Settings& settings, int track);

    // The page that moves the overlay on the screen: A picks up the box of part() and
    // puts it down, and the directions choose a box or move it.
    OverlayPart part() const { return part_; }
    bool carrying() const { return carrying_; }
    void arrange(Settings& settings, int x, int y);
    // A larger or smaller text for that box.
    void resize(Settings& settings, int direction);
    // Join that box with another one: first says which of the two goes first.  A box
    // with several parts changes instead: its last one goes below, beside and off.
    struct Neighbor {
        OverlayPart part;
        Join how;
        bool first;
    };
    void join(Settings& settings, const Neighbor* neighbor);

    // Lines about the selected unused enemy, or nullptr.
    const char* const* story(const Settings& settings) const;

    // Whether LOAD STATE has something to load.
    void set_state_available(bool available) { state_available_ = available; }

private:
    bool open_ = false;
    bool exit_armed_ = false; // EXIT needs a second press
    bool state_available_ = false;
    MenuPage page_ = MenuPage::kMain;
    int selected_ = 0;
    int track_ = 0;
    MusicChoice music_;
    mutable MusicFile music_file_; // about the file of music_, read when it changes
    bool choosing_music_ = false;
    OverlayPart part_ = OverlayPart::kFps; // on its page
    bool carrying_ = false;
    bool arrange_from_part_ = false; // where B goes back to
    OverlayPart opened_part_ = OverlayPart::kFps; // the page of this one
    int start_x_ = 0; // of the box that is being carried
    int start_y_ = 0;
    int sample_ = 2; // on the COLORS page: 0 = this game, then all stages and bosses

    void show(MenuPage page, int selected);
    // nullptr for the original.
    const MusicFile* music_file(const Settings& settings) const;
    MenuAction start(Settings& settings, StartMode mode);
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_OPTIONS_HPP
