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

// The side of the screen that the game is at.
enum class Side { kMiddle, kLeft, kRight, kCount };
constexpr int kPictureSizeMax = 100;
constexpr int kPictureSizeMin = 50;
constexpr int kPictureSizeStep = 5;
// The distance between the lines that boxes snap to, in layout units; 0 = none.
constexpr int kGrids[] = {0, 8, 16, 32};
constexpr int kGridCount = static_cast<int>(sizeof(kGrids) / sizeof(kGrids[0]));
// How strongly the controller shakes.
enum class Rumble { kOff, kSoft, kStrong, kCount };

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
    Side picture_side = Side::kMiddle; // where the game is on a wider screen
    int picture_size = kPictureSizeMax; // percent of the space there is
    std::string background;          // a file in the background folder; empty = black
    // Overlay
    OverlayLayout overlay;
    // What STATUS LINE was before a part of the overlay went there, plus one; 0 = nothing
    // to go back to.
    int status_before = 0;
    OverlayLayout own_overlay;       // comes back after trying the presets
    OverlaySize overlay_size = OverlaySize::kSmall;
    int overlay_font = 0;            // a number in kFaceNames
    OverlayLook overlay_look;
    bool overlay_labels = true;
    bool overlay_beside = false;     // next to the game where the screen has room for it
    int overlay_grid = 1;            // a number in kGrids, for moving the boxes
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
    MusicRules music_rules;          // for the tracks without a choice, and at the end of a tune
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
    Rumble rumble = Rumble::kOff;
    // Game.  The first three decide what a launch and RESET show.
    bool show_intro = true;          // off = straight to the title screen
    bool show_logo = false;          // the unused logo screen, after the intro
    bool open_last_mode = false;     // skip all that and start boot.mode
    bool logging = true;             // write the log file
    bool no_slowdown = true;         // busy scenes keep their speed, unlike on a NES
    bool infinite_lives = false;     // applies to every mode, also mid-game
    bool enemy_00 = false;           // unused enemies in stage 1
    bool enemy_3e = false;
    bool hitboxes = false;           // show what can hit what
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
    kEnemy00, kEnemy3E, kPart, kWeapon, kWeaponLevel, kOption, kHitboxes,
    kScaling, kAspect, kPictureSide, kPictureSize, kFilters, kCropEdges, kStatusLine, kNoFlicker, kHdPack,
    kCustomSprites, kBackground, kOverlay, kTurn,
    kScreenLook, kScanlines, kDots, kGlow, kCurved, kFilter, kSmoothedTiles,
    // In the order of OverlayPart: left and right change the place, A opens kOverlayPart.
    kFps, kMusicName, kScore, kHighScore, kLives, kEnergy, kSpeed, kTime, kButtons, kBossHealth,
    kLayout, kArrange, kOverlayText, kOverlayFont, kOverlaySize, kBoxes, kBoxShape,
    kFrameWidth, kOutline, kTextColor, kNameColor, kBoxColor, kFrameColor, kBeside, kLabels, kPlace, kOrder,
    kJoin, kPartSize, kMovePart, kPutBack,
    kPalette, kSwapBackground, kSwapSprites, kSample,
    kVolume, kMusicVolume, kEffectsVolume, kChangeMusic,
    kTrack, kMusicFile, kSong, kUseMusic, kListen, kRandomMusic, kMusicFolder, kAtEnd, kNoPops,
    kStick, kTurnControls, kRumble, kPadButtons,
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
    // What the jukebox was opened for.
    Jukebox::Picking picking() const { return picking_; }
    // The jukebox's answer: use it and go back.
    void take_music(Settings& settings, const MusicChoice& music);
    void set_track(const Settings& settings, int track);

    // The page that moves the overlay on the screen: A picks up the box of part() and
    // puts it down.  Which box is next, and where it goes, is up to the caller, who knows
    // where they are on the screen.
    OverlayPart part() const { return part_; }
    bool carrying() const { return carrying_; }
    void choose(const Settings& settings, OverlayPart part);
    // The next box in the list, for when none is in that direction.
    void choose_next(const Settings& settings, int direction);
    // The box that is being carried is here now.
    void put(Settings& settings, const Area& box, const Area& screen);
    // Another distance between the lines that boxes snap to.
    void step_grid(Settings& settings, int direction);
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
    Jukebox::Picking picking_ = Jukebox::Picking::kNo;
    OverlayPart part_ = OverlayPart::kFps; // on its page
    bool carrying_ = false;
    bool arrange_from_part_ = false; // where B goes back to
    OverlayPart opened_part_ = OverlayPart::kFps; // the page of this one
    OverlayLayout start_; // before a box was picked up
    StatusLine start_line_ = StatusLine::kShown;
    int start_before_ = 0;
    int sample_ = 2; // on the COLORS page: 0 = this game, then all stages and bosses

    void show(MenuPage page, int selected);
    // nullptr for the original.
    const MusicFile* music_file(const Settings& settings) const;
    void change_music(Settings& settings, const MusicChoice& music);
    MenuAction start(Settings& settings, StartMode mode);
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_OPTIONS_HPP
