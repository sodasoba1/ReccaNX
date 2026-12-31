#include "platform/options.hpp"
#include "platform/sound_names.hpp"

#include "platform/game_run.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>

namespace recca::platform {
// The overlay part that an item of the OVERLAY page stands for, or -1.
int overlay_part(MenuItem item) {
    const int part = static_cast<int>(item) - static_cast<int>(MenuItem::kFps);
    return part >= 0 && part < static_cast<int>(kOverlayParts) ? part : -1;
}

namespace {

constexpr int kScanlineStep = 25;
constexpr int kScanlineMax = 75;
constexpr int kVolumeMax = 10;
constexpr std::size_t kNameChars = 13u; // room for a palette name
constexpr std::size_t kFileChars = 30u;
constexpr int kSampleCount = 1 + kStageCount + kBossCount;

// Step an enum with a kCount member, wrapping at both ends.
template <typename Enum>
Enum step_enum(Enum value, int direction) {
    const int count = static_cast<int>(Enum::kCount);
    return static_cast<Enum>((static_cast<int>(value) + direction + count) % count);
}

int step_int(int value, int direction, int low, int high, int step) {
    const int next = value + direction * step;
    return next > high ? low : next < low ? high : next;
}

std::string fit_name(const std::string& name, std::size_t max_chars) {
    return name.size() <= max_chars ? name : name.substr(0, max_chars - 3u) + "...";
}

const char* checkbox(bool value) {
    return value ? "[X]" : "[ ]";
}

std::string percent(int volume) {
    return volume == 0 ? "MUTE" : std::to_string(volume * 10) + "%";
}

const char* scaling_name(Scaling value) {
    switch (value) {
    case Scaling::kInteger: return "INTEGER";
    case Scaling::kFit: return "FIT SCREEN";
    case Scaling::kStretch: return "STRETCH";
    case Scaling::kCount: break;
    }
    return "?";
}

const char* aspect_name(Aspect value) {
    switch (value) {
    case Aspect::kSquare: return "SQUARE PIXELS";
    case Aspect::kNes: return "NES 8:7";
    case Aspect::kTv: return "TV 4:3";
    case Aspect::kCount: break;
    }
    return "?";
}

// The window of each mode on the PLAY page.
struct ModeWindow {
    MenuItem opener;
    MenuPage page;
    StartMode mode;
};
constexpr ModeWindow kModeWindows[] = {
    {MenuItem::kStageSelect, MenuPage::kStageSelect, StartMode::kNormal},
    {MenuItem::kBossPractice, MenuPage::kBossPractice, StartMode::kBossPractice},
    {MenuItem::kScoreAttack, MenuPage::kScoreAttack, StartMode::kScoreAttack},
    {MenuItem::kTimeAttack, MenuPage::kTimeAttack, StartMode::kTimeAttack},
    {MenuItem::kZankiMode, MenuPage::kZankiMode, StartMode::kZankiAttack},
    {MenuItem::kRandom, MenuPage::kRandom, StartMode::kRandom},
    {MenuItem::kBossRush, MenuPage::kBossRush, StartMode::kBossRush},
};

const ModeWindow* mode_window(MenuPage page) {
    for (const ModeWindow& window : kModeWindows) {
        if (window.page == page) {
            return &window;
        }
    }
    return nullptr;
}

// The bit of the random game's code that an item switches, or 0.
std::uint32_t random_part(MenuItem item) {
    switch (item) {
    case MenuItem::kShuffleEnemies: return kRandomEnemies;
    case MenuItem::kShuffleStages: return kRandomStages;
    case MenuItem::kShuffleBosses: return kRandomBosses;
    case MenuItem::kShuffleMusic: return kRandomMusic;
    case MenuItem::kShuffleColors: return kRandomColors;
    default: return 0;
    }
}

// The setting behind an item that is a checkbox, otherwise nullptr.
bool* checkbox_setting(Settings& settings, MenuItem item) {
    switch (item) {
    case MenuItem::kIntro: return &settings.show_intro;
    case MenuItem::kLogoScreen: return &settings.show_logo;
    case MenuItem::kOpenLastMode: return &settings.open_last_mode;
    case MenuItem::kNoSlowdown: return &settings.no_slowdown;
    case MenuItem::kInfiniteLives: return &settings.infinite_lives;
    case MenuItem::kEnemy00: return &settings.enemy_00;
    case MenuItem::kEnemy3E: return &settings.enemy_3e;
    case MenuItem::kCropEdges: return &settings.crop_edges;
    case MenuItem::kNoFlicker: return &settings.no_flicker;
    case MenuItem::kHdPack: return &settings.hd_pack_enabled;
    case MenuItem::kCustomSprites: return &settings.custom_sprites;
    case MenuItem::kNoPops: return &settings.channels.no_pops;
    case MenuItem::kStick: return &settings.stick;
    case MenuItem::kTurnControls: return &settings.turn_controls;
    case MenuItem::kListen: return &settings.listen;
    case MenuItem::kMotion: return &settings.motion;
    case MenuItem::kLabels: return &settings.overlay_labels;
    case MenuItem::kCurved: return &settings.look.curved;
    case MenuItem::kSmoothedTiles: return &settings.smoothed_tiles;
    case MenuItem::kSmoothTriangle: return &settings.channels.smooth_triangle;
    case MenuItem::kSoftNoise: return &settings.channels.soft_noise;
    case MenuItem::kClonePulses: return &settings.channels.swapped_duty;
    case MenuItem::kReduceFlashing: return &settings.reduce_flashing;
    case MenuItem::kLogging: return &settings.logging;
    case MenuItem::kHitboxes: return &settings.hitboxes;
    case MenuItem::kBeside: return &settings.overlay_beside;
    case MenuItem::kAutofire: return &settings.autofire;
    case MenuItem::kSmallShip: return &settings.small_ship;
    default: return nullptr;
    }
}

const bool* checkbox_setting(const Settings& settings, MenuItem item) {
    return checkbox_setting(const_cast<Settings&>(settings), item);
}

// The ready-made look in use, or -1.
int look_number(const Settings& settings) {
    for (int i = 0; i < kLookCount; ++i) {
        if (settings.look == kLooks[i].look) {
            return i;
        }
    }
    return -1;
}

const char* dots_name(Dots value) {
    switch (value) {
    case Dots::kNone: return "NONE";
    case Dots::kGrille: return "STRIPES";
    case Dots::kSlots: return "SLOTS";
    case Dots::kPixels: return "GRID";
    case Dots::kCount: break;
    }
    return "?";
}

const char* shape_name(BoxShape value) {
    switch (value) {
    case BoxShape::kPill: return "PILL";
    case BoxShape::kRounded: return "ROUNDED";
    case BoxShape::kSquare: return "SQUARE";
    case BoxShape::kCut: return "CUT CORNERS";
    case BoxShape::kCount: break;
    }
    return "?";
}

const char* box_name(BoxStyle value) {
    switch (value) {
    case BoxStyle::kSolid: return "SOLID";
    case BoxStyle::kClear: return "CLEAR";
    case BoxStyle::kNone: return "NONE";
    case BoxStyle::kOpaque: return "OPAQUE";
    case BoxStyle::kCount: break;
    }
    return "?";
}

const char* side_name(Side value) {
    switch (value) {
    case Side::kMiddle: return "MIDDLE";
    case Side::kLeft: return "LEFT";
    case Side::kRight: return "RIGHT";
    case Side::kCount: break;
    }
    return "?";
}

const char* rumble_name(Rumble value) {
    switch (value) {
    case Rumble::kOff: return "OFF";
    case Rumble::kSoft: return "SOFT";
    case Rumble::kStrong: return "STRONG";
    case Rumble::kCount: break;
    }
    return "?";
}

// The setting behind an item that is a color of the overlay, otherwise nullptr.
int* overlay_color(Settings& settings, MenuItem item) {
    switch (item) {
    case MenuItem::kTextColor: return &settings.overlay_look.text_color;
    case MenuItem::kNameColor: return &settings.overlay_look.name_color;
    case MenuItem::kBoxColor: return &settings.overlay_look.box_color;
    case MenuItem::kFrameColor: return &settings.overlay_look.frame_color;
    case MenuItem::kFrameColor2: return &settings.overlay_look.frame_color_2;
    default: return nullptr;
    }
}

std::string part_name(const BootOptions& boot) {
    BootOptions options = boot;
    options.mode = StartMode::kNormal;
    const int count = part_count(boot.stage);
    const StagePart* const part = stage_part(options);
    if (count == 0 || part == nullptr) {
        return "FROM THE START";
    }
    const std::string number = std::to_string(boot.part) + " OF " + std::to_string(count) + ": ";
    for (const game::Fight& fight : game::kFights) {
        if (fight.enemy == part->enemy) {
            return number + "BOSS " + fight.name;
        }
    }
    return number + enemy_name(part->enemy);
}

// The choice before or after this one: the original, then every file.
MusicChoice step_music_file(const Settings& settings, const MusicChoice& choice,
                            int direction) {
    if (settings.music_files == nullptr) {
        return choice;
    }
    const MusicLibrary& library = *settings.music_files;
    const int count = static_cast<int>(library.files.size()) + 1;
    const int index = choice.is_one_file() ? 1 + library.find(choice.file) : 0;
    const int next = (index + direction + count) % count;
    if (next == 0) {
        return MusicChoice{};
    }
    const std::string& file = library.files[static_cast<std::size_t>(next - 1)];
    return MusicChoice{file, library.read(file).first_song};
}

const char* random_music_name(RandomMusic value) {
    switch (value) {
    case RandomMusic::kOff: return "OFF";
    case RandomMusic::kFavorites: return "YOUR FAVORITES";
    case RandomMusic::kFolder: return "ONE FOLDER";
    case RandomMusic::kFiles: return "ALL YOUR FILES";
    case RandomMusic::kGameTracks: return "GAME TRACKS";
    case RandomMusic::kBoth: return "FILES AND GAME TRACKS";
    case RandomMusic::kCount: break;
    }
    return "?";
}

const char* status_line_name(StatusLine value) {
    switch (value) {
    case StatusLine::kShown: return "SHOWN";
    case StatusLine::kCutOff: return "CUT OFF";
    case StatusLine::kCovered: return "COVERED";
    case StatusLine::kCount: break;
    }
    return "?";
}

const char* place_name(Place value) {
    switch (value) {
    case Place::kOff: return "OFF";
    case Place::kTopLeft: return "TOP LEFT";
    case Place::kTopMiddle: return "TOP MIDDLE";
    case Place::kTopRight: return "TOP RIGHT";
    case Place::kBottomLeft: return "BOTTOM LEFT";
    case Place::kBottomMiddle: return "BOTTOM MIDDLE";
    case Place::kBottomRight: return "BOTTOM RIGHT";
    case Place::kStatusLeft: return "STATUS LINE LEFT";
    case Place::kStatusMiddle: return "STATUS LINE MIDDLE";
    case Place::kStatusRight: return "STATUS LINE RIGHT";
    case Place::kCount: break;
    }
    return "?";
}

// The theme with the chosen colors, or -1.
int theme_number(const Settings& settings) {
    for (int i = 0; i < kThemeCount; ++i) {
        if (kThemes[i].main == settings.main_color && kThemes[i].second == settings.second_color) {
            return i;
        }
    }
    return -1;
}

MenuItem item_for(OverlayPart part) {
    return static_cast<MenuItem>(static_cast<int>(MenuItem::kFps) + static_cast<int>(part));
}

bool two_colors(FrameStyle style) {
    return style != FrameStyle::kFade && style != FrameStyle::kSolid && style != FrameStyle::kNeon;
}

OverlayLayout named_layout(int number) {
    OverlayLayout layout;
    layout.from_text(kLayouts[number].text);
    return layout;
}

// The ready-made layout in use, or -1.
int layout_number(const Settings& settings) {
    for (int i = 0; i < kLayoutCount; ++i) {
        if (settings.overlay == named_layout(i)) {
            return i;
        }
    }
    return -1;
}

bool uses_status_line(const Settings& settings) {
    const auto& parts = settings.overlay.items();
    return std::any_of(parts.begin(), parts.end(),
                       [](const OverlayItem& part) {
                           return in_status_line(part.place) && part.part != OverlayPart::kMessage;
                       });
}

// Parts in the status line need its panel.  The user's own choice comes back when the last
// part leaves it.
void follow_status_line(Settings& settings) {
    if (uses_status_line(settings)) {
        if (settings.status_line != StatusLine::kCovered) {
            settings.status_before = static_cast<int>(settings.status_line) + 1;
            settings.status_line = StatusLine::kCovered;
        }
    } else if (settings.status_before > 0) {
        settings.status_line = static_cast<StatusLine>(settings.status_before - 1);
        settings.status_before = 0;
    }
}

void step_place(Settings& settings, OverlayPart part, int direction) {
    Place place = step_enum(settings.overlay.item(part).place, direction);
    while (part == OverlayPart::kMessage && in_status_line(place)) {
        place = step_enum(place, direction);
    }
    const bool was_there = uses_status_line(settings);
    settings.overlay.set_place(part, place);
    if (in_status_line(place) || (was_there && !uses_status_line(settings))) {
        follow_status_line(settings);
    }
}

// The preset before or after the one in use.  The user's own layout is one of them, so
// that trying the others does not lose it.
void step_layout(Settings& settings, int direction) {
    const int number = layout_number(settings);
    if (number < 0) {
        settings.own_overlay = settings.overlay;
    }
    const bool has_own = !(settings.own_overlay == OverlayLayout{});
    const int current = number < 0 ? kLayoutCount : number;
    const int next = step_int(current, direction, 0, kLayoutCount - (has_own ? 0 : 1), 1);
    const OverlayItem message = settings.overlay.item(OverlayPart::kMessage);
    settings.overlay = next == kLayoutCount ? settings.own_overlay : named_layout(next);
    settings.overlay.item(OverlayPart::kMessage) = message; // stays as it is
    follow_status_line(settings);
}

// The button that an item of the BUTTONS page stands for, or -1.
int pad_button(MenuItem item) {
    const int button = static_cast<int>(item) - static_cast<int>(MenuItem::kPadA);
    return button >= 0 && button < static_cast<int>(kPadButtonCount) ? button : -1;
}

bool only_menu_button(const PadMap& map, std::size_t button) {
    return map[button] == PadAction::kMenu
        && std::count(map.begin(), map.end(), PadAction::kMenu) == 1;
}

const char* size_name(OverlaySize size) {
    switch (size) {
    case OverlaySize::kTiny: return "TINY";
    case OverlaySize::kSmall: return "SMALL";
    case OverlaySize::kMedium: return "MEDIUM";
    case OverlaySize::kLarge: return "LARGE";
    case OverlaySize::kHuge: return "HUGE";
    case OverlaySize::kCount: break;
    }
    return "?";
}

// The background before or after the chosen one, where empty means none.  A saved
// file that is gone counts as none.
std::string step_background(const Settings& settings, int direction) {
    const std::vector<std::string>& files = settings.background_files;
    const int count = static_cast<int>(files.size()) + 1;
    const auto found = std::find(files.begin(), files.end(), settings.background);
    const int index = found == files.end() ? 0 : 1 + static_cast<int>(found - files.begin());
    const int next = (index + direction + count) % count;
    return next == 0 ? std::string() : files[static_cast<std::size_t>(next - 1)];
}

const char* sample_name(int sample) {
    return sample == 0 ? "THIS GAME"
        : sample <= kStageCount ? stage_name(sample) : boss_name(sample - kStageCount);
}

std::string swap_name(int steps) {
    return steps == 0 ? "OFF" : "SWAP " + std::to_string(steps);
}

// The palette before or after the chosen one.  A saved .pal file that is gone
// counts as the first palette.
std::string step_palette(const Settings& settings, int direction) {
    const std::vector<std::string>& names = settings.palette_names;
    const int count = static_cast<int>(names.size());
    const auto found = std::find(names.begin(), names.end(), settings.palette);
    const int index = found == names.end() ? 0 : static_cast<int>(found - names.begin());
    return names[static_cast<std::size_t>((index + direction + count) % count)];
}

const char* filter_name(Filter value) {
    switch (value) {
    case Filter::kNearest: return "NEAREST";
    case Filter::kSharp: return "SHARP";
    case Filter::kSmooth: return "SMOOTH";
    case Filter::kCount: break;
    }
    return "?";
}

// One saved setting, seen as an integer.
struct Field {
    const char* name;
    int low;
    int high;
    int (*get)(const Settings&);
    void (*set)(Settings&, int);
};

#define RECCA_BOOL_FIELD(name, member) \
    {name, 0, 1, [](const Settings& s) { return s.member ? 1 : 0; }, \
     [](Settings& s, int v) { s.member = v != 0; }}
#define RECCA_ENUM_FIELD(name, member, type) \
    {name, 0, static_cast<int>(type::kCount) - 1, \
     [](const Settings& s) { return static_cast<int>(s.member); }, \
     [](Settings& s, int v) { s.member = static_cast<type>(v); }}
#define RECCA_INT_FIELD(name, member, low, high) \
    {name, low, high, [](const Settings& s) { return s.member; }, \
     [](Settings& s, int v) { s.member = v; }}

const Field kFields[] = {
    RECCA_ENUM_FIELD("scaling", scaling, Scaling),
    RECCA_ENUM_FIELD("aspect", aspect, Aspect),
    RECCA_ENUM_FIELD("filter", filter, Filter),
    RECCA_INT_FIELD("scanlines", look.scanlines, 0, kScanlineMax),
    RECCA_ENUM_FIELD("dots", look.dots, Dots),
    RECCA_INT_FIELD("glow", look.glow, 0, kGlowMax),
    RECCA_BOOL_FIELD("curved", look.curved),
    RECCA_BOOL_FIELD("smoothed_tiles", smoothed_tiles),
    RECCA_ENUM_FIELD("stereo", channels.stereo, StereoMix),
    RECCA_BOOL_FIELD("remove_pops", channels.no_pops),
    RECCA_BOOL_FIELD("smooth_triangle", channels.smooth_triangle),
    RECCA_BOOL_FIELD("soft_noise", channels.soft_noise),
    RECCA_BOOL_FIELD("clone_pulses", channels.swapped_duty),
    RECCA_ENUM_FIELD("sound_output", stage.output, OutputStage),
    RECCA_INT_FIELD("bass", stage.bass, 0, kStageMax),
    RECCA_INT_FIELD("room", stage.room, 0, kStageMax),
    RECCA_BOOL_FIELD("reduce_flashing", reduce_flashing),
    RECCA_ENUM_FIELD("jukebox_show", jukebox.show, JukeboxShow),
    RECCA_ENUM_FIELD("jukebox_view", jukebox.view, JukeboxView),
    RECCA_ENUM_FIELD("jukebox_order", jukebox.order, JukeboxOrder),
    RECCA_BOOL_FIELD("crop_edges", crop_edges),
    RECCA_ENUM_FIELD("hide_status", status_line, StatusLine),
    RECCA_INT_FIELD("status_before", status_before, 0, static_cast<int>(StatusLine::kCount)),
    RECCA_BOOL_FIELD("no_flicker", no_flicker),
    RECCA_BOOL_FIELD("hd_pack", hd_pack_enabled),
    RECCA_BOOL_FIELD("custom_sprites", custom_sprites),
    RECCA_ENUM_FIELD("overlay_text", overlay_size, OverlaySize),
    RECCA_INT_FIELD("overlay_font", overlay_font, 0, kFaceCount - 1),
    RECCA_ENUM_FIELD("overlay_boxes", overlay_look.boxes, BoxStyle),
    RECCA_ENUM_FIELD("overlay_shape", overlay_look.shape, BoxShape),
    RECCA_INT_FIELD("overlay_frame", overlay_look.frame, 0, kFrameMax),
    RECCA_INT_FIELD("overlay_outline", overlay_look.outline, 0, kOutlineMax),
    RECCA_INT_FIELD("overlay_text_color", overlay_look.text_color, 0, kOverlayColorCount),
    RECCA_INT_FIELD("overlay_name_color", overlay_look.name_color, 0, kOverlayColorCount),
    RECCA_INT_FIELD("overlay_box_color", overlay_look.box_color, 0, kOverlayColorCount),
    RECCA_INT_FIELD("overlay_frame_color", overlay_look.frame_color, 0, kOverlayColorCount),
    RECCA_INT_FIELD("overlay_frame_color_2", overlay_look.frame_color_2, 0, kOverlayColorCount),
    RECCA_ENUM_FIELD("overlay_frame_style", overlay_look.frame_style, FrameStyle),
    RECCA_INT_FIELD("music_width", music_width, 0, kMusicWidthCount - 1),
    RECCA_ENUM_FIELD("message_in", message_in, MessageMotion),
    RECCA_ENUM_FIELD("message_out", message_out, MessageMotion),
    RECCA_BOOL_FIELD("overlay_beside", overlay_beside),
    RECCA_INT_FIELD("overlay_grid", overlay_grid, 0, kGridCount - 1),
    RECCA_ENUM_FIELD("picture_side", picture_side, Side),
    RECCA_INT_FIELD("picture_size", picture_size, kPictureSizeMin, kPictureSizeMax),
    RECCA_BOOL_FIELD("overlay_labels", overlay_labels),
    RECCA_INT_FIELD("main_color", main_color, 0, kUiColorCount - 1),
    RECCA_INT_FIELD("second_color", second_color, 0, kUiColorCount - 1),
    RECCA_BOOL_FIELD("motion", motion),
    RECCA_INT_FIELD("swap_background", swap.background, 0, kHueCount - 1),
    RECCA_INT_FIELD("swap_sprites", swap.sprites, 0, kHueCount - 1),
    RECCA_INT_FIELD("volume", volume, 0, kVolumeMax),
    RECCA_INT_FIELD("music_volume", music_volume, 0, kVolumeMax),
    RECCA_INT_FIELD("effects_volume", effects_volume, 0, kVolumeMax),
    RECCA_ENUM_FIELD("random_music", music_rules.random, RandomMusic),
    RECCA_BOOL_FIELD("another_music", music_rules.another),
    RECCA_BOOL_FIELD("listen", listen),
    RECCA_ENUM_FIELD("pad_a", pad_map[0], PadAction),
    RECCA_ENUM_FIELD("pad_b", pad_map[1], PadAction),
    RECCA_ENUM_FIELD("pad_x", pad_map[2], PadAction),
    RECCA_ENUM_FIELD("pad_y", pad_map[3], PadAction),
    RECCA_ENUM_FIELD("pad_l", pad_map[4], PadAction),
    RECCA_ENUM_FIELD("pad_r", pad_map[5], PadAction),
    RECCA_ENUM_FIELD("pad_zl", pad_map[6], PadAction),
    RECCA_ENUM_FIELD("pad_zr", pad_map[7], PadAction),
    RECCA_ENUM_FIELD("pad_plus", pad_map[8], PadAction),
    RECCA_ENUM_FIELD("pad_minus", pad_map[9], PadAction),
    RECCA_ENUM_FIELD("pad_left_stick", pad_map[10], PadAction),
    RECCA_ENUM_FIELD("pad_right_stick", pad_map[11], PadAction),
    RECCA_BOOL_FIELD("stick", stick),
    RECCA_ENUM_FIELD("tate_mode", turn, Turn),
    RECCA_BOOL_FIELD("turn_controls", turn_controls),
    RECCA_ENUM_FIELD("rumble", rumble, Rumble),
    RECCA_ENUM_FIELD("start_mode", boot.mode, StartMode),
    RECCA_INT_FIELD("start_stage", boot.stage, 1, kStageCount),
    RECCA_INT_FIELD("start_boss", boot.boss, 1, kBossCount),
    RECCA_INT_FIELD("start_part", boot.part, 0, 99),
    RECCA_INT_FIELD("start_weapon", boot.weapon, 0, kWeaponCount),
    RECCA_INT_FIELD("start_weapon_level", boot.weapon_level, 1, kWeaponLevels),
    RECCA_INT_FIELD("start_option", boot.option, 0, kOptionCount),
    RECCA_INT_FIELD("time_limit", boot.time_limit, 0, kTimeLimitSteps - 1),
    RECCA_BOOL_FIELD("intro", show_intro),
    RECCA_BOOL_FIELD("logo_screen", show_logo),
    RECCA_BOOL_FIELD("open_last_mode", open_last_mode),
    RECCA_BOOL_FIELD("logging", logging),
    RECCA_BOOL_FIELD("no_slowdown", no_slowdown),
    RECCA_BOOL_FIELD("infinite_lives", infinite_lives),
    RECCA_BOOL_FIELD("enemy_00", enemy_00),
    RECCA_BOOL_FIELD("enemy_3e", enemy_3e),
    RECCA_BOOL_FIELD("hitboxes", hitboxes),
    RECCA_BOOL_FIELD("autofire", autofire),
    RECCA_INT_FIELD("bullet_speed", bullet_speed, 0, kBulletSpeeds - 1),
    RECCA_BOOL_FIELD("small_ship", small_ship),
    RECCA_ENUM_FIELD("random_kind", random_kind, RandomKind),
    {"random_code", 0, static_cast<int>(kRandomParts | kRandomBits),
     [](const Settings& s) { return static_cast<int>(s.boot.random); },
     [](Settings& s, int v) { s.boot.random = static_cast<std::uint32_t>(v); }},
    RECCA_INT_FIELD("state_slot", state_slot, 0, kStateSlots - 1),
};

// The settings that are text: a palette name, a background file, and for each game track with other music
// "music_<track>=<song> <file>".  The overlay is OverlayLayout::to_text().
constexpr char kPaletteField[] = "palette";
constexpr char kBackgroundField[] = "background";
constexpr char kMusicField[] = "music_";
constexpr char kMusicFolderField[] = "random_folder";
constexpr char kOverlayField[] = "overlay";
constexpr char kOwnOverlayField[] = "own_overlay";
constexpr char kVersionField[] = "version"; // of the settings, missing before 2
constexpr char kVersion[] = "3";
constexpr char kOldFpsField[] = "show_fps"; // read only: from before the overlay

void read_music_field(const std::string& name, const std::string& value, Settings& settings) {
    const int track = track_index(
        static_cast<std::uint8_t>(std::strtol(name.c_str() + sizeof(kMusicField) - 1u,
                                              nullptr, 10)));
    const std::size_t space = value.find(' ');
    const long song = std::strtol(value.c_str(), nullptr, 10);
    if (track >= 0 && space != std::string::npos && space + 1u < value.size() && song >= 0
        && song <= 255) {
        settings.music[static_cast<std::size_t>(track)] =
            MusicChoice{value.substr(space + 1u), static_cast<int>(song)};
    }
}

#undef RECCA_BOOL_FIELD
#undef RECCA_ENUM_FIELD
#undef RECCA_INT_FIELD

} // namespace

std::string settings_to_text(const Settings& settings) {
    std::string text = std::string(kVersionField) + "=" + kVersion + "\n";
    for (const Field& field : kFields) {
        text += std::string(field.name) + "=" + std::to_string(field.get(settings)) + "\n";
    }
    for (int track = 0; track < kTrackCount; ++track) {
        const MusicChoice& choice = settings.music[static_cast<std::size_t>(track)];
        if (!choice.file.empty()) {
            text += kMusicField + std::to_string(game_track(track).id) + "="
                + std::to_string(choice.song) + " " + choice.file + "\n";
        }
    }
    text += std::string(kOverlayField) + "=" + settings.overlay.to_text() + "\n";
    text += std::string(kOwnOverlayField) + "=" + settings.own_overlay.to_text() + "\n";
    text += std::string(kMusicFolderField) + "=" + settings.music_rules.folder + "\n";
    return text + kBackgroundField + "=" + settings.background + "\n" + kPaletteField + "="
        + settings.palette + "\n";
}

void settings_from_text(const std::string& text, Settings& settings) {
    std::size_t start = 0;
    int version = text.empty() ? 3 : 1;
    while (start < text.size()) {
        const std::size_t end = std::min(text.find('\n', start), text.size());
        const std::string line = text.substr(start, end - start);
        start = end + 1u;
        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) {
            continue;
        }
        const std::string name = line.substr(0, equals);
        const std::string text_value =
            line.substr(equals + 1u, line.find('\r', equals) - equals - 1u);
        if (name == kPaletteField) {
            if (!text_value.empty()) {
                settings.palette = text_value;
            }
            continue;
        }
        if (name == kVersionField) {
            version = static_cast<int>(std::strtol(text_value.c_str(), nullptr, 10));
            continue;
        }
        if (name == kMusicFolderField) {
            settings.music_rules.folder =
                !text_value.empty() && text_value.back() == '/' ? text_value : kWholeFolder;
            continue;
        }
        if (name == kOldFpsField && text_value == "1") {
            settings.overlay.item(OverlayPart::kFps).place = Place::kTopLeft;
            continue;
        }
        if (name == kOverlayField) {
            settings.overlay.from_text(text_value);
            continue;
        }
        if (name == kOwnOverlayField) {
            settings.own_overlay.from_text(text_value);
            continue;
        }
        if (name == kBackgroundField) {
            settings.background = text_value;
            continue;
        }
        read_music_field(name, text_value, settings);
        const char* digits = line.c_str() + equals + 1u;
        char* parsed_end = nullptr;
        const long value = std::strtol(digits, &parsed_end, 10);
        if (parsed_end == digits) {
            continue;
        }
        for (const Field& field : kFields) {
            if (line.compare(0, equals, field.name) == 0 && value >= field.low
                && value <= field.high) {
                field.set(settings, static_cast<int>(value));
            }
        }
    }
    // Two buttons that did nothing before now change the music.
    for (const PadButton button : {PadButton::kZL, PadButton::kZR}) {
        PadAction& action = settings.pad_map[static_cast<std::size_t>(button)];
        if (version < 2 && action == PadAction::kNone) {
            action = kDefaultPadMap[static_cast<std::size_t>(button)];
        }
    }
    // Pressing the right stick did nothing either, and now it goes back in time.
    PadAction& stick = settings.pad_map[static_cast<std::size_t>(PadButton::kRightStick)];
    if (version < 3 && stick == PadAction::kNone
        && std::find(settings.pad_map.begin(), settings.pad_map.end(), PadAction::kRewind)
            == settings.pad_map.end()) {
        stick = PadAction::kRewind;
    }
}

bool load_settings(const std::string& path, Settings& settings) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return false;
    }
    std::string text;
    char buffer[2048];
    std::size_t size = 0;
    while ((size = std::fread(buffer, 1, sizeof(buffer), file)) > 0u) {
        text.append(buffer, size);
    }
    std::fclose(file);
    settings_from_text(text, settings);
    return true;
}

bool save_settings(const std::string& path, const Settings& settings) {
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) {
        return false;
    }
    const std::string text = settings_to_text(settings);
    const bool written = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    return std::fclose(file) == 0 && written;
}

void OptionsMenu::show(MenuPage page, int selected) {
    page_ = page;
    selected_ = selected;
    exit_armed_ = false;
}

void OptionsMenu::open() {
    open_ = true;
    show(MenuPage::kMain, 0);
}

void OptionsMenu::close() {
    open_ = false;
    joining_ = false;
}

std::vector<MenuItem> OptionsMenu::items(const Settings& settings) const {
    std::vector<MenuItem> result;
    switch (page_) {
    case MenuPage::kMain:
        result = {MenuItem::kResume, MenuItem::kRetry, MenuItem::kVideo, MenuItem::kAudio, MenuItem::kPlay,
                  MenuItem::kColors, MenuItem::kOverlay, MenuItem::kControls,
                  MenuItem::kOptions, MenuItem::kSaveState, MenuItem::kLoadState,
                  MenuItem::kReplays, MenuItem::kReset, MenuItem::kExit};
        if (!random_run_.empty()) {
            result.insert(result.begin() + 2, {MenuItem::kSameCode, MenuItem::kNewCode,
                                               MenuItem::kEndRandom});
        }
        break;
    case MenuPage::kPlay:
        result = {MenuItem::kStageSelect, MenuItem::kBossPractice};
        if (settings.can_shuffle) {
            result.insert(result.end(), {MenuItem::kBossRush, MenuItem::kRandom});
        }
        result.insert(result.end(), {MenuItem::kScoreAttack, MenuItem::kTimeAttack,
                                     MenuItem::kZankiMode, MenuItem::kSoundTest, MenuItem::kBack});
        break;
    case MenuPage::kOptions:
        result = {MenuItem::kIntro, MenuItem::kLogoScreen, MenuItem::kOpenLastMode,
                  MenuItem::kNoSlowdown, MenuItem::kInfiniteLives, MenuItem::kAssists,
                  MenuItem::kHitboxes,
                  MenuItem::kUnusedEnemies, MenuItem::kLook, MenuItem::kLogging,
                  MenuItem::kManual, MenuItem::kBack};
        break;
    case MenuPage::kManual: // only its pages
        result = {MenuItem::kBack};
        break;
    case MenuPage::kAssists:
        result = {MenuItem::kAutofire, MenuItem::kBulletSpeed, MenuItem::kSmallShip, MenuItem::kBack};
        break;
    case MenuPage::kReplays:
        if (settings.can_save_replay) {
            result.push_back(MenuItem::kSaveReplay);
        }
        if (!settings.replay_titles.empty()) {
            result.insert(result.end(), {MenuItem::kReplay, MenuItem::kWatchReplay});
        }
        result.push_back(MenuItem::kBack);
        break;
    case MenuPage::kRandom:
        result = {MenuItem::kRandomKind, MenuItem::kRandomCode};
        if (settings.can_type) {
            result.push_back(MenuItem::kTypeCode);
        }
        if (settings.random_kind != RandomKind::kToday) {
            result.insert(result.end(), {MenuItem::kShuffleEnemies, MenuItem::kShuffleStages,
                                         MenuItem::kShuffleBosses, MenuItem::kShuffleMusic,
                                         MenuItem::kShuffleColors});
        }
        result.insert(result.end(), {MenuItem::kInfiniteLives, MenuItem::kStartGame, MenuItem::kBack});
        break;
    case MenuPage::kUnusedEnemies:
        result = {MenuItem::kEnemy00, MenuItem::kEnemy3E, MenuItem::kBack};
        break;
    case MenuPage::kExperimental:
        result = {MenuItem::kStereo, MenuItem::kOutput, MenuItem::kBass, MenuItem::kRoom,
                  MenuItem::kSmoothTriangle, MenuItem::kSoftNoise, MenuItem::kClonePulses,
                  MenuItem::kJukebox, MenuItem::kBack};
        break;
    case MenuPage::kJukebox:
        result = {MenuItem::kBack}; // the rest is in Jukebox
        break;
    case MenuPage::kLook:
        result = {MenuItem::kTheme, MenuItem::kMainColor, MenuItem::kSecondColor,
                  MenuItem::kMotion, MenuItem::kBack};
        break;
    case MenuPage::kVideo:
        result = {MenuItem::kScaling, MenuItem::kAspect, MenuItem::kPictureSide,
                  MenuItem::kPictureSize, MenuItem::kFilters,
                  MenuItem::kCropEdges, MenuItem::kStatusLine, MenuItem::kNoFlicker,
                  MenuItem::kReduceFlashing};
        if (settings.has_hd_pack) {
            result.push_back(MenuItem::kHdPack);
        }
        if (settings.has_custom_sprites) {
            result.push_back(MenuItem::kCustomSprites);
        }
        result.insert(result.end(), {MenuItem::kTurn, MenuItem::kBackground,
                                     MenuItem::kBack});
        break;
    case MenuPage::kFilters:
        result = {MenuItem::kScreenLook, MenuItem::kScanlines, MenuItem::kDots,
                  MenuItem::kGlow, MenuItem::kCurved, MenuItem::kFilter,
                  MenuItem::kSmoothedTiles, MenuItem::kBack};
        break;
    case MenuPage::kOverlay:
        result = {MenuItem::kLayout, MenuItem::kArrange, MenuItem::kBeside};
        for (int part = 0; part < static_cast<int>(kOverlayParts); ++part) {
            result.push_back(item_for(static_cast<OverlayPart>(part)));
        }
        result.insert(result.end(), {MenuItem::kOverlayText, MenuItem::kBack});
        break;
    case MenuPage::kOverlayText:
        result = {MenuItem::kOverlayFont, MenuItem::kOverlaySize, MenuItem::kLabels,
                  MenuItem::kOutline, MenuItem::kTextColor, MenuItem::kNameColor,
                  MenuItem::kBoxes};
        if (settings.overlay_look.boxes != BoxStyle::kNone) {
            result.insert(result.end(), {MenuItem::kBoxShape, MenuItem::kBoxColor,
                                         MenuItem::kFrameWidth});
            if (settings.overlay_look.frame > 0) {
                result.push_back(MenuItem::kFrameStyle);
            }
        }
        result.push_back(MenuItem::kFrameColor);
        if (settings.overlay_look.boxes != BoxStyle::kNone && settings.overlay_look.frame > 0
            && two_colors(settings.overlay_look.frame_style)) {
            result.push_back(MenuItem::kFrameColor2);
        }
        result.push_back(MenuItem::kBack);
        break;
    case MenuPage::kArrange:
        result = {MenuItem::kBack}; // the rest is in arrange()
        break;
    case MenuPage::kOverlayPart: {
        result = {MenuItem::kPlace};
        const OverlayItem& item = settings.overlay.item(part_);
        if (part_ == OverlayPart::kMusic) {
            result.push_back(MenuItem::kMusicWidth);
        }
        if (item.place != Place::kOff && part_ == OverlayPart::kMessage) {
            result.insert(result.end(), {MenuItem::kMessageIn, MenuItem::kMessageOut,
                                         MenuItem::kPartSize, MenuItem::kMovePart});
            if (item.pinned) {
                result.push_back(MenuItem::kPutBack);
            }
        } else if (item.place != Place::kOff) {
            result.insert(result.end(), {MenuItem::kOrder, MenuItem::kJoin, MenuItem::kPartSize,
                                         MenuItem::kMovePart});
            if (settings.overlay.item(settings.overlay.leader(part_)).pinned) {
                result.push_back(MenuItem::kPutBack);
            }
        }
        result.push_back(MenuItem::kBack);
        break;
    }
    case MenuPage::kColors:
        result = {MenuItem::kPalette, MenuItem::kSwapBackground, MenuItem::kSwapSprites,
                  MenuItem::kSample, MenuItem::kBack};
        break;
    case MenuPage::kAudio:
        result = {MenuItem::kVolume, MenuItem::kMusicVolume, MenuItem::kEffectsVolume,
                  MenuItem::kChangeMusic, MenuItem::kNoPops, MenuItem::kExperimental,
                  MenuItem::kBack};
        break;
    case MenuPage::kMusic: {
        result = {MenuItem::kTrack, MenuItem::kMusicFile};
        const MusicFile* const file = music_file(settings);
        if (file != nullptr && file->songs > 1) {
            result.push_back(MenuItem::kSong);
        }
        result.insert(result.end(), {MenuItem::kUseMusic, MenuItem::kListen,
                                     MenuItem::kRandomMusic});
        if (settings.music_rules.random == RandomMusic::kFolder) {
            result.push_back(MenuItem::kMusicFolder);
        }
        result.insert(result.end(), {MenuItem::kAtEnd, MenuItem::kBack});
        break;
    }
    case MenuPage::kControls:
        result = {MenuItem::kPadButtons, MenuItem::kStick, MenuItem::kTurnControls,
                  MenuItem::kRumble, MenuItem::kBack};
        break;
    case MenuPage::kPadButtons:
        for (unsigned button = 0; button < kPadButtonCount; ++button) {
            result.push_back(static_cast<MenuItem>(static_cast<unsigned>(MenuItem::kPadA) + button));
        }
        result.insert(result.end(), {MenuItem::kPadDefaults, MenuItem::kBack});
        break;
    case MenuPage::kStageSelect:
    case MenuPage::kBossPractice:
    case MenuPage::kBossRush:
        if (page_ != MenuPage::kBossRush) {
            result = {page_ == MenuPage::kStageSelect ? MenuItem::kStage : MenuItem::kBoss};
        }
        if (page_ == MenuPage::kStageSelect && part_count(settings.boot.stage) > 0) {
            result.push_back(MenuItem::kPart);
        }
        result.push_back(MenuItem::kWeapon);
        if (settings.boot.weapon > 0) {
            result.push_back(MenuItem::kWeaponLevel);
        }
        result.insert(result.end(), {MenuItem::kOption, MenuItem::kInfiniteLives,
                                     MenuItem::kStartGame, MenuItem::kBack});
        break;
    case MenuPage::kTimeAttack:
        result = {MenuItem::kTimeLimit, MenuItem::kInfiniteLives, MenuItem::kStartGame,
                  MenuItem::kBack};
        break;
    case MenuPage::kScoreAttack:
    case MenuPage::kZankiMode:
        result = {MenuItem::kInfiniteLives, MenuItem::kStartGame, MenuItem::kBack};
        break;
    }
    return result;
}

MenuItem OptionsMenu::selected_item(const Settings& settings) const {
    const std::vector<MenuItem> visible = items(settings);
    const int last = static_cast<int>(visible.size()) - 1;
    return visible[static_cast<std::size_t>(std::clamp(selected_, 0, last))];
}

void OptionsMenu::move(const Settings& settings, int delta) {
    const int count = static_cast<int>(items(settings).size());
    selected_ = ((selected_ + delta) % count + count) % count;
    exit_armed_ = false;
}

void OptionsMenu::set_track(const Settings& settings, int track) {
    track_ = track;
    music_ = settings.music[static_cast<std::size_t>(track)];
    if (settings.music_files != nullptr && music_.is_one_file()
        && settings.music_files->find(music_.file) < 0) {
        music_ = MusicChoice{}; // the saved file is gone
    }
}

const MusicFile* OptionsMenu::music_file(const Settings& settings) const {
    if (!music_.is_one_file()) {
        return nullptr;
    }
    if (settings.music_files == nullptr) {
        music_file_ = {}; // not known yet
        return &music_file_;
    }
    if (music_file_.name != music_.file) {
        music_file_ = settings.music_files->read(music_.file);
    }
    return &music_file_;
}

void OptionsMenu::back(Settings& settings) {
    if (page_ == MenuPage::kMain) {
        close();
        return;
    }
    if (page_ == MenuPage::kArrange) {
        if (joining_) {
            end_join(settings, false);
            return;
        }
        if (carrying_) {
            carrying_ = false; // put it back where it was
            settings.overlay = start_;
            settings.status_line = start_line_;
            settings.status_before = start_before_;
            if (!arrange_from_part_) {
                return;
            }
        }
        if (arrange_from_part_) {
            part_ = opened_part_;
        }
        show(arrange_from_part_ ? MenuPage::kOverlayPart : MenuPage::kOverlay, 0);
        const std::vector<MenuItem> visible = items(settings);
        selected_ = static_cast<int>(
            std::find(visible.begin(), visible.end(),
                      arrange_from_part_ ? MenuItem::kMovePart : MenuItem::kArrange)
            - visible.begin());
        return;
    }
    const ModeWindow* const window = mode_window(page_);
    const MenuItem opener = window != nullptr ? window->opener
        : page_ == MenuPage::kPlay ? MenuItem::kPlay
        : page_ == MenuPage::kOptions ? MenuItem::kOptions
        : page_ == MenuPage::kVideo ? MenuItem::kVideo
        : page_ == MenuPage::kFilters ? MenuItem::kFilters
        : page_ == MenuPage::kExperimental ? MenuItem::kExperimental
        : page_ == MenuPage::kJukebox ? (picking_ == Jukebox::Picking::kMusic ? MenuItem::kMusicFile
            : picking_ == Jukebox::Picking::kFolder ? MenuItem::kMusicFolder
                                                    : MenuItem::kJukebox)
        : page_ == MenuPage::kColors ? MenuItem::kColors
        : page_ == MenuPage::kAudio ? MenuItem::kAudio
        : page_ == MenuPage::kMusic ? MenuItem::kChangeMusic
        : page_ == MenuPage::kOverlay ? MenuItem::kOverlay
        : page_ == MenuPage::kOverlayPart ? item_for(part_)
        : page_ == MenuPage::kOverlayText ? MenuItem::kOverlayText
        : page_ == MenuPage::kPadButtons ? MenuItem::kPadButtons
        : page_ == MenuPage::kUnusedEnemies ? MenuItem::kUnusedEnemies
        : page_ == MenuPage::kAssists ? MenuItem::kAssists
        : page_ == MenuPage::kManual ? MenuItem::kManual
        : page_ == MenuPage::kReplays ? MenuItem::kReplays
        : page_ == MenuPage::kLook ? MenuItem::kLook : MenuItem::kControls;
    show(window != nullptr ? MenuPage::kPlay
         : page_ == MenuPage::kMusic ? MenuPage::kAudio
         : page_ == MenuPage::kFilters ? MenuPage::kVideo
         : page_ == MenuPage::kJukebox
             ? (picking_ != Jukebox::Picking::kNo ? MenuPage::kMusic : MenuPage::kExperimental)
         : page_ == MenuPage::kExperimental ? MenuPage::kAudio
         : page_ == MenuPage::kPadButtons ? MenuPage::kControls
         : page_ == MenuPage::kOverlayPart || page_ == MenuPage::kOverlayText
             ? MenuPage::kOverlay
         : page_ == MenuPage::kLook || page_ == MenuPage::kUnusedEnemies || page_ == MenuPage::kAssists
                 || page_ == MenuPage::kManual
             ? MenuPage::kOptions : MenuPage::kMain, 0);
    const std::vector<MenuItem> visible = items(settings);
    selected_ = static_cast<int>(
        std::find(visible.begin(), visible.end(), opener) - visible.begin());
}

MenuAction OptionsMenu::start(Settings& settings, StartMode mode) {
    settings.boot.mode = mode;
    if (mode == StartMode::kRandom) {
        settings.boot.random = settings.random_kind == RandomKind::kToday ? code_of_today()
            : settings.random_kind == RandomKind::kNew ? new_random_code(settings.boot.random)
                                                       : settings.boot.random;
    }
    close();
    return MenuAction::kStartGame;
}

void OptionsMenu::choose(const Settings& settings, OverlayPart part) {
    part_ = settings.overlay.leader(part);
}

void OptionsMenu::put(Settings& settings, const Area& box, const Area& screen) {
    const bool was_there = in_status_line(settings.overlay.item(part_).place);
    settings.overlay.pin(part_, box, screen);
    if (was_there && !uses_status_line(settings)) {
        follow_status_line(settings);
    }
}

void OptionsMenu::choose_next(const Settings& settings, int direction) {
    // The next box that is on.  Joined parts move with the first one.
    const auto& all = settings.overlay.items();
    const int count = static_cast<int>(all.size());
    const auto movable = [&](const OverlayItem& item) {
        return item.place != Place::kOff && settings.overlay.leader(item.part) == item.part;
    };
    int at = 0;
    while (all[static_cast<std::size_t>(at)].part != part_) {
        ++at;
    }
    for (int tries = 0; tries < count; ++tries) {
        at = (at + direction + count) % count;
        if (movable(all[static_cast<std::size_t>(at)])) {
            part_ = all[static_cast<std::size_t>(at)].part;
            return;
        }
    }
}

// A choice that was in use stays in use when it changes.
void OptionsMenu::change_music(Settings& settings, const MusicChoice& music) {
    MusicChoice& used = settings.music[static_cast<std::size_t>(track_)];
    if (used == music_ && !music_.file.empty()) {
        used = music;
    }
    music_ = music;
}

void OptionsMenu::take_music(Settings& settings, const MusicChoice& music) {
    if (picking_ == Jukebox::Picking::kFolder) {
        settings.music_rules.folder = music.file;
    } else {
        music_ = music;
        if (music_.song == 0) { // the menu shows it by its number
            const MusicFile* const file = music_file(settings);
            music_.song = file == nullptr ? 0 : file->first_song;
        }
        settings.music[static_cast<std::size_t>(track_)] = music_;
    }
    back(settings);
}

void OptionsMenu::step_grid(Settings& settings, int direction) {
    settings.overlay_grid = step_int(settings.overlay_grid, direction, 0, kGridCount - 1, 1);
}

void OptionsMenu::resize(Settings& settings, int direction) {
    OverlayItem& item = settings.overlay.item(part_);
    if (item.place == Place::kOff) {
        return;
    }
    const int usual = static_cast<int>(settings.overlay_size) + (part_ == OverlayPart::kMessage ? 2 : 1);
    const int size = item.size > 0 ? item.size : usual;
    item.size = std::clamp(size + direction, 1, static_cast<int>(OverlaySize::kCount));
}

void OptionsMenu::start_join(const Settings& settings) {
    if (part_ == OverlayPart::kMessage || settings.overlay.item(part_).place == Place::kOff) {
        return;
    }
    joining_ = true;
    join_found_ = side_chosen_ = false;
    join_part_ = part_;
    before_join_ = settings.overlay;
    line_before_join_ = settings.status_line;
    status_before_join_ = settings.status_before;
}

void OptionsMenu::show_join(Settings& settings) {
    settings.overlay = before_join_;
    settings.status_line = line_before_join_;
    settings.status_before = status_before_join_;
    if (join_found_) {
        const bool in_front = join_side_ == Side::kAbove || join_side_ == Side::kLeft;
        const bool below = join_side_ == Side::kBelow || join_side_ == Side::kAbove;
        const bool was_there = uses_status_line(settings);
        settings.overlay.attach(join_part_, join_other_, below ? Join::kBelow : Join::kBeside,
                                in_front);
        if (uses_status_line(settings) || was_there) {
            follow_status_line(settings);
        }
    }
    part_ = settings.overlay.leader(join_part_);
}

void OptionsMenu::join_with(Settings& settings, OverlayPart other, Side side) {
    if (!joining_) {
        return;
    }
    join_found_ = true;
    join_other_ = other;
    join_side_ = side_chosen_ ? join_side_ : side;
    show_join(settings);
}

void OptionsMenu::turn_join(Settings& settings) {
    if (joining_ && join_found_) {
        side_chosen_ = true;
        join_side_ = step_enum(join_side_, 1);
        show_join(settings);
    }
}

void OptionsMenu::take_out(Settings& settings, const Area& from, const Area& screen) {
    const OverlayPart gone = before_join_.last(join_part_);
    if (!joining_ || gone == before_join_.leader(join_part_)) {
        return;
    }
    join_found_ = false;
    show_join(settings);
    joining_ = false;
    if (!carrying_) {
        carrying_ = true;
        start_ = settings.overlay;
        start_line_ = settings.status_line;
        start_before_ = settings.status_before;
    }
    settings.overlay.take_out(join_part_);
    part_ = gone;
    put(settings, from, screen);
}

void OptionsMenu::end_join(Settings& settings, bool keep) {
    if (!keep) {
        join_found_ = false;
        show_join(settings);
    }
    joining_ = false;
    if (keep && join_found_ && carrying_) {
        carrying_ = false;
        if (arrange_from_part_) {
            back(settings);
        }
    }
}

std::string OptionsMenu::join_text() const {
    const std::string name = label(item_for(join_part_));
    if (!join_found_) {
        return name;
    }
    const char* const side = join_side_ == Side::kBelow ? " BELOW "
        : join_side_ == Side::kRight ? " TO THE RIGHT OF "
        : join_side_ == Side::kAbove ? " ABOVE " : " TO THE LEFT OF ";
    return name + side + label(item_for(join_other_));
}

MenuAction OptionsMenu::activate(Settings& settings) {
    if (page_ == MenuPage::kArrange) {
        if (joining_) {
            end_join(settings, true);
            return MenuAction::kNone;
        }
        if (settings.overlay.item(part_).place != Place::kOff) {
            carrying_ = !carrying_;
            start_ = settings.overlay;
            start_line_ = settings.status_line;
            start_before_ = settings.status_before;
            if (!carrying_ && arrange_from_part_) {
                back(settings);
            }
        }
        return MenuAction::kNone;
    }
    const MenuItem item = selected_item(settings);
    for (const ModeWindow& window : kModeWindows) {
        if (item == window.opener) {
            show(window.page, 0);
            return MenuAction::kNone;
        }
        if (item == MenuItem::kStartGame && page_ == window.page) {
            return start(settings, window.mode);
        }
    }
    if (const int part = overlay_part(item); part >= 0) {
        part_ = static_cast<OverlayPart>(part);
        show(MenuPage::kOverlayPart, 0);
        return MenuAction::kNone;
    }
    switch (item) {
    case MenuItem::kPlay:
        show(MenuPage::kPlay, 0);
        return MenuAction::kNone;
    case MenuItem::kOptions:
        show(MenuPage::kOptions, 0);
        return MenuAction::kNone;
    case MenuItem::kChangeMusic:
        show(MenuPage::kMusic, 0);
        return MenuAction::kNone;
    case MenuItem::kSoundTest:
        return start(settings, StartMode::kSoundTest);
    case MenuItem::kResume:
        close();
        return MenuAction::kNone;
    case MenuItem::kArrange:
    case MenuItem::kMovePart:
        arrange_from_part_ = item == MenuItem::kMovePart;
        opened_part_ = part_;
        part_ = settings.overlay.leader(part_);
        carrying_ = false;
        show(MenuPage::kArrange, 0);
        if (arrange_from_part_) {
            return activate(settings); // pick it up at once
        }
        if (settings.overlay.item(part_).place == Place::kOff) {
            choose_next(settings, 1);
        }
        return MenuAction::kNone;
    case MenuItem::kOverlayText:
        show(MenuPage::kOverlayText, 0);
        return MenuAction::kNone;
    case MenuItem::kPadButtons:
        show(MenuPage::kPadButtons, 0);
        return MenuAction::kNone;
    case MenuItem::kUnusedEnemies:
        show(MenuPage::kUnusedEnemies, 0);
        return MenuAction::kNone;
    case MenuItem::kManual:
        show(MenuPage::kManual, 0);
        return MenuAction::kNone;
    case MenuItem::kAssists:
        show(MenuPage::kAssists, 0);
        return MenuAction::kNone;
    case MenuItem::kReplays:
        settings.replay = 0;
        show(MenuPage::kReplays, 0);
        return MenuAction::kNone;
    case MenuItem::kRetry:
        close();
        return MenuAction::kRetry;
    case MenuItem::kEndRandom:
        close();
        return MenuAction::kEndRandom;
    case MenuItem::kSameCode:
        close();
        return MenuAction::kSameCode;
    case MenuItem::kNewCode:
        close();
        return MenuAction::kNewCode;
    case MenuItem::kSaveReplay:
        close();
        return MenuAction::kSaveReplay;
    case MenuItem::kWatchReplay:
        close();
        return MenuAction::kWatchReplay;
    case MenuItem::kVideo:
        show(MenuPage::kVideo, 0);
        return MenuAction::kNone;
    case MenuItem::kOverlay:
        show(MenuPage::kOverlay, 0);
        return MenuAction::kNone;
    case MenuItem::kExperimental:
        show(MenuPage::kExperimental, 0);
        return MenuAction::kNone;
    case MenuItem::kMusicFile:
    case MenuItem::kMusicFolder:
    case MenuItem::kJukebox:
        picking_ = item == MenuItem::kMusicFile ? Jukebox::Picking::kMusic
            : item == MenuItem::kMusicFolder ? Jukebox::Picking::kFolder : Jukebox::Picking::kNo;
        show(MenuPage::kJukebox, 0);
        return MenuAction::kNone;
    case MenuItem::kFilters:
        show(MenuPage::kFilters, 0);
        return MenuAction::kNone;
    case MenuItem::kLook:
        show(MenuPage::kLook, 0);
        return MenuAction::kNone;
    case MenuItem::kColors:
        show(MenuPage::kColors, 0);
        return MenuAction::kNone;
    case MenuItem::kAudio:
        show(MenuPage::kAudio, 0);
        return MenuAction::kNone;
    case MenuItem::kControls:
        show(MenuPage::kControls, 0);
        return MenuAction::kNone;
    case MenuItem::kBack:
        back(settings);
        return MenuAction::kNone;
    case MenuItem::kSaveState:
        close();
        return MenuAction::kSaveState;
    case MenuItem::kLoadState:
        if (settings.state_titles[static_cast<std::size_t>(settings.state_slot)].empty()) {
            return MenuAction::kNone;
        }
        close();
        return MenuAction::kLoadState;
    case MenuItem::kReset:
        close();
        return MenuAction::kReset;
    case MenuItem::kExit:
        if (!exit_armed_) {
            exit_armed_ = true;
            return MenuAction::kNone;
        }
        close();
        return MenuAction::kExit;
    default:
        adjust(settings, 1);
        return MenuAction::kNone;
    }
}

void OptionsMenu::adjust(Settings& settings, int direction) {
    const MenuItem item = selected_item(settings);
    if (bool* const checked = checkbox_setting(settings, item)) {
        *checked = !*checked;
        return;
    }
    if (const std::uint32_t bit = random_part(item); bit != 0u) {
        settings.boot.random ^= bit;
        return;
    }
    if (const int part = overlay_part(item); part >= 0) {
        step_place(settings, static_cast<OverlayPart>(part), direction);
        return;
    }
    if (const int button = pad_button(item); button >= 0) {
        // One button always opens the menu, otherwise this page could not be reached.
        if (!only_menu_button(settings.pad_map, static_cast<std::size_t>(button))) {
            PadAction& action = settings.pad_map[static_cast<std::size_t>(button)];
            action = step_enum(action, direction);
        }
        return;
    }
    if (int* const color = overlay_color(settings, item)) {
        *color = step_int(*color, direction, 0, kOverlayColorCount, 1);
        return;
    }
    switch (item) {
    case MenuItem::kPadDefaults:
        settings.pad_map = kDefaultPadMap;
        break;
    case MenuItem::kBulletSpeed:
        settings.bullet_speed = step_int(settings.bullet_speed, direction, 0, kBulletSpeeds - 1, 1);
        break;
    case MenuItem::kSaveState:
    case MenuItem::kLoadState:
        settings.state_slot = step_int(settings.state_slot, direction, 0, kStateSlots - 1, 1);
        break;
    case MenuItem::kReplay:
        settings.replay = step_int(settings.replay, direction, 0,
                                   static_cast<int>(settings.replay_titles.size()) - 1, 1);
        break;
    case MenuItem::kRandomKind:
        settings.random_kind = step_enum(settings.random_kind, direction);
        break;
    case MenuItem::kRandomCode:
        settings.boot.random = new_random_code(settings.boot.random);
        settings.random_kind = RandomKind::kCode;
        break;
    case MenuItem::kPictureSide:
        settings.picture_side = step_enum(settings.picture_side, direction);
        break;
    case MenuItem::kPictureSize:
        settings.picture_size = step_int(settings.picture_size, direction, kPictureSizeMin,
                                         kPictureSizeMax, kPictureSizeStep);
        break;
    case MenuItem::kRumble:
        settings.rumble = step_enum(settings.rumble, direction);
        break;
    case MenuItem::kPart:
        settings.boot.part =
            step_int(settings.boot.part, direction, 0, part_count(settings.boot.stage), 1);
        break;
    case MenuItem::kWeapon:
        settings.boot.weapon = step_int(settings.boot.weapon, direction, 0, kWeaponCount, 1);
        break;
    case MenuItem::kWeaponLevel:
        settings.boot.weapon_level =
            step_int(settings.boot.weapon_level, direction, 1, kWeaponLevels, 1);
        break;
    case MenuItem::kOption:
        settings.boot.option = step_int(settings.boot.option, direction, 0, kOptionCount, 1);
        break;
    case MenuItem::kBoxShape:
        settings.overlay_look.shape = step_enum(settings.overlay_look.shape, direction);
        break;
    case MenuItem::kFrameStyle:
        settings.overlay_look.frame_style = step_enum(settings.overlay_look.frame_style, direction);
        break;
    case MenuItem::kMusicWidth:
        settings.music_width = step_int(settings.music_width, direction, 0, kMusicWidthCount - 1, 1);
        break;
    case MenuItem::kMessageIn:
        settings.message_in = step_enum(settings.message_in, direction);
        break;
    case MenuItem::kMessageOut:
        settings.message_out = step_enum(settings.message_out, direction);
        break;
    case MenuItem::kFrameWidth:
        settings.overlay_look.frame =
            step_int(settings.overlay_look.frame, direction, 0, kFrameMax, 1);
        break;
    case MenuItem::kOutline:
        settings.overlay_look.outline =
            step_int(settings.overlay_look.outline, direction, 0, kOutlineMax, 1);
        break;
    case MenuItem::kAtEnd:
        settings.music_rules.another = !settings.music_rules.another;
        break;
    case MenuItem::kOverlayFont:
        settings.overlay_font = step_int(settings.overlay_font, direction, 0, kFaceCount - 1, 1);
        break;
    case MenuItem::kPartSize: {
        int& size = settings.overlay.item(settings.overlay.leader(part_)).size;
        size = step_int(size, direction, 0, static_cast<int>(OverlaySize::kCount), 1);
        break;
    }
    case MenuItem::kPutBack: {
        settings.overlay.item(settings.overlay.leader(part_)).pinned = false;
        selected_ = 0;
        break;
    }
    case MenuItem::kStatusLine:
        settings.status_line = step_enum(settings.status_line, direction);
        settings.status_before = 0; // this is what the user wants
        break;
    case MenuItem::kScaling:
        settings.scaling = step_enum(settings.scaling, direction);
        break;
    case MenuItem::kAspect:
        settings.aspect = step_enum(settings.aspect, direction);
        break;
    case MenuItem::kTurn:
        settings.turn = step_enum(settings.turn, direction);
        break;
    case MenuItem::kFilter:
        settings.filter = step_enum(settings.filter, direction);
        break;
    case MenuItem::kScanlines:
        settings.look.scanlines = step_int(settings.look.scanlines, direction, 0, kScanlineMax,
                                           kScanlineStep);
        break;
    case MenuItem::kStereo:
        settings.channels.stereo = step_enum(settings.channels.stereo, direction);
        break;
    case MenuItem::kOutput:
        settings.stage.output = step_enum(settings.stage.output, direction);
        break;
    case MenuItem::kBass:
        settings.stage.bass = step_int(settings.stage.bass, direction, 0, kStageMax, 1);
        break;
    case MenuItem::kRoom:
        settings.stage.room = step_int(settings.stage.room, direction, 0, kStageMax, 1);
        break;
    case MenuItem::kDots:
        settings.look.dots = step_enum(settings.look.dots, direction);
        break;
    case MenuItem::kGlow:
        settings.look.glow = step_int(settings.look.glow, direction, 0, kGlowMax, 1);
        break;
    case MenuItem::kScreenLook:
        settings.look = kLooks[step_int(look_number(settings), direction, 0, kLookCount - 1,
                                        1)].look;
        break;
    case MenuItem::kPalette:
        settings.palette = step_palette(settings, direction);
        break;
    case MenuItem::kSwapBackground:
        settings.swap.background =
            step_int(settings.swap.background, direction, 0, kHueCount - 1, 1);
        break;
    case MenuItem::kSwapSprites:
        settings.swap.sprites = step_int(settings.swap.sprites, direction, 0, kHueCount - 1, 1);
        break;
    case MenuItem::kVolume:
        settings.volume = std::clamp(settings.volume + direction, 0, kVolumeMax);
        break;
    case MenuItem::kMusicVolume:
        settings.music_volume = std::clamp(settings.music_volume + direction, 0, kVolumeMax);
        break;
    case MenuItem::kEffectsVolume:
        settings.effects_volume =
            std::clamp(settings.effects_volume + direction, 0, kVolumeMax);
        break;
    case MenuItem::kTrack:
        set_track(settings, step_int(track_, direction, 0, kTrackCount - 1, 1));
        break;
    case MenuItem::kMusicFile:
        change_music(settings, step_music_file(settings, music_, direction));
        break;
    case MenuItem::kSong:
        change_music(settings, {music_.file, step_int(music_.song, direction, 1,
                                                      music_file(settings)->songs, 1)});
        break;
    case MenuItem::kUseMusic: {
        MusicChoice& used = settings.music[static_cast<std::size_t>(track_)];
        used = used == music_ ? MusicChoice{} : music_;
        break;
    }
    case MenuItem::kRandomMusic:
        settings.music_rules.random = step_enum(settings.music_rules.random, direction);
        break;
    case MenuItem::kBackground:
        settings.background = step_background(settings, direction);
        break;
    case MenuItem::kPlace: {
        step_place(settings, part_, direction);
        break;
    }
    case MenuItem::kOrder:
        settings.overlay.move(part_, direction);
        break;
    case MenuItem::kJoin: {
        if (settings.overlay.before(part_) != part_) {
            settings.overlay.set_joined(
                part_, step_enum(settings.overlay.item(part_).joined, direction));
        }
        break;
    }
    case MenuItem::kLayout:
        step_layout(settings, direction);
        break;
    case MenuItem::kBoxes:
        settings.overlay_look.boxes = step_enum(settings.overlay_look.boxes, direction);
        break;
    case MenuItem::kOverlaySize:
        settings.overlay_size = step_enum(settings.overlay_size, direction);
        break;
    case MenuItem::kTheme: {
        const NamedTheme& theme =
            kThemes[step_int(theme_number(settings), direction, 0, kThemeCount - 1, 1)];
        settings.main_color = theme.main;
        settings.second_color = theme.second;
        break;
    }
    case MenuItem::kMainColor:
        settings.main_color = step_int(settings.main_color, direction, 0, kUiColorCount - 1, 1);
        break;
    case MenuItem::kSecondColor:
        settings.second_color =
            step_int(settings.second_color, direction, 0, kUiColorCount - 1, 1);
        break;
    case MenuItem::kSample:
        sample_ = step_int(sample_, direction, 0, kSampleCount - 1, 1);
        break;
    case MenuItem::kTimeLimit:
        settings.boot.time_limit =
            step_int(settings.boot.time_limit, direction, 0, kTimeLimitSteps - 1, 1);
        break;
    case MenuItem::kStage:
        settings.boot.stage = step_int(settings.boot.stage, direction, 1, kStageCount, 1);
        settings.boot.part = 0;
        break;
    case MenuItem::kBoss:
        settings.boot.boss = step_int(settings.boot.boss, direction, 1, kBossCount, 1);
        break;
    default:
        break;
    }
}

std::string OptionsMenu::title() const {
    if (page_ == MenuPage::kMain && !random_run_.empty()) {
        return "RANDOM GAME  " + random_run_;
    }
    switch (page_) {
    case MenuPage::kMain: return "RECCA - PAUSED";
    case MenuPage::kVideo: return "VIDEO";
    case MenuPage::kFilters: return "FILTERS";
    case MenuPage::kExperimental: return "EXPERIMENTAL";
    case MenuPage::kJukebox: return picking_ == Jukebox::Picking::kMusic ? "CHOOSE MUSIC"
            : picking_ == Jukebox::Picking::kFolder ? "CHOOSE A FOLDER" : "JUKEBOX";
    case MenuPage::kOverlay: return "OVERLAY";
    case MenuPage::kOverlayPart: return label(item_for(part_));
    case MenuPage::kLook: return "MENU LOOK";
    case MenuPage::kOverlayText: return "TEXT";
    case MenuPage::kArrange: return "MOVE ON SCREEN";
    case MenuPage::kPadButtons: return "BUTTONS";
    case MenuPage::kUnusedEnemies: return "UNUSED ENEMIES";
    case MenuPage::kColors: return "PALETTES";
    case MenuPage::kAudio: return "AUDIO";
    case MenuPage::kMusic: return "CHANGE MUSIC";
    case MenuPage::kControls: return "CONTROLS";
    case MenuPage::kPlay: return "GAME MODE";
    case MenuPage::kOptions: return "OPTIONS";
    case MenuPage::kStageSelect: return "STAGE SELECT";
    case MenuPage::kBossPractice: return "BOSS PRACTICE";
    case MenuPage::kScoreAttack: return "SCORE ATTACK";
    case MenuPage::kTimeAttack: return "TIME ATTACK";
    case MenuPage::kZankiMode: return "ZANKI MODE";
    case MenuPage::kRandom: return "RANDOM GAME";
    case MenuPage::kBossRush: return "BOSS RUSH";
    case MenuPage::kReplays: return "REPLAYS";
    case MenuPage::kAssists: return "ASSISTS";
    case MenuPage::kManual: return "MANUAL";
    }
    return "?";
}

const char* OptionsMenu::label(MenuItem item) const {
    if (const int button = pad_button(item); button >= 0) {
        return pad_button_name(static_cast<PadButton>(button));
    }
    switch (item) {
    case MenuItem::kResume: return "RESUME";
    case MenuItem::kVideo: return "VIDEO";
    case MenuItem::kColors: return "PALETTES";
    case MenuItem::kAudio: return "AUDIO";
    case MenuItem::kControls: return "CONTROLS";
    case MenuItem::kPlay: return "GAME MODE";
    case MenuItem::kOptions: return "OPTIONS";
    case MenuItem::kStageSelect: return "STAGE SELECT";
    case MenuItem::kBossPractice: return "BOSS PRACTICE";
    case MenuItem::kScoreAttack: return "SCORE ATTACK";
    case MenuItem::kTimeAttack: return "TIME ATTACK";
    case MenuItem::kZankiMode: return "ZANKI MODE";
    case MenuItem::kRandom: return "RANDOM GAME";
    case MenuItem::kBossRush: return "BOSS RUSH";
    case MenuItem::kRandomKind: return "WHICH GAME";
    case MenuItem::kRandomCode: return "CODE";
    case MenuItem::kTypeCode: return "ENTER A CODE";
    case MenuItem::kEndRandom: return "BACK TO THE NORMAL GAME";
    case MenuItem::kShuffleEnemies: return "OTHER ENEMIES";
    case MenuItem::kShuffleStages: return "OTHER STAGE ORDER";
    case MenuItem::kShuffleBosses: return "OTHER BOSSES";
    case MenuItem::kShuffleMusic: return "OTHER MUSIC";
    case MenuItem::kShuffleColors: return "OTHER COLORS";
    case MenuItem::kRetry: return "RETRY";
    case MenuItem::kSameCode: return "SAME CODE FROM THE START";
    case MenuItem::kNewCode: return "TRY A NEW CODE";
    case MenuItem::kReplays: return "REPLAYS";
    case MenuItem::kSaveReplay: return "SAVE THIS GAME";
    case MenuItem::kReplay: return "REPLAY";
    case MenuItem::kWatchReplay: return "WATCH IT";
    case MenuItem::kAssists: return "ASSISTS";
    case MenuItem::kManual: return "MANUAL";
    case MenuItem::kAutofire: return "AUTOFIRE";
    case MenuItem::kBulletSpeed: return "ENEMY SHOTS";
    case MenuItem::kSmallShip: return "SMALL HIT BOX";
    case MenuItem::kSoundTest: return "SOUND TEST";
    case MenuItem::kTimeLimit: return "SCORE GOAL";
    case MenuItem::kIntro: return "ORIGINAL INTRO";
    case MenuItem::kLogoScreen: return "LOGO SCREEN - ALTERNATIVE INTRO";
    case MenuItem::kUnusedEnemies: return "UNUSED ENEMIES";
    case MenuItem::kOpenLastMode: return "OPEN LAST MODE";
    case MenuItem::kEnemy00: return "ENEMY 00";
    case MenuItem::kEnemy3E: return "ENEMY 3E";
    case MenuItem::kSample: return "SAMPLE";
    case MenuItem::kMusicVolume: return "MUSIC";
    case MenuItem::kEffectsVolume: return "SOUND EFFECTS";
    case MenuItem::kChangeMusic: return "CHANGE MUSIC";
    case MenuItem::kTrack: return "GAME TRACK";
    case MenuItem::kMusicFile: return "PLAY INSTEAD";
    case MenuItem::kSong: return "SONG";
    case MenuItem::kUseMusic: return "USE IT";
    case MenuItem::kRandomMusic: return "ALL OTHER TRACKS";
    case MenuItem::kMusicFolder: return "THE FOLDER";
    case MenuItem::kAtEnd: return "WHEN A TUNE ENDS";
    case MenuItem::kPictureSide: return "PLACE ON THE SCREEN";
    case MenuItem::kPictureSize: return "SIZE";
    case MenuItem::kRumble: return "RUMBLE";
    case MenuItem::kPart: return "PART";
    case MenuItem::kWeapon: return "WEAPON";
    case MenuItem::kWeaponLevel: return "WEAPON LEVEL";
    case MenuItem::kOption: return "OPTIONS";
    case MenuItem::kHitboxes: return "SHOW HIT BOXES";
    case MenuItem::kBossHealth: return "BOSS";
    case MenuItem::kMessage: return "MESSAGES";
    case MenuItem::kMessageIn: return "COMES IN";
    case MenuItem::kMessageOut: return "GOES OUT";
    case MenuItem::kMusicWidth: return "WIDTH";
    case MenuItem::kFrameStyle: return "FRAME STYLE";
    case MenuItem::kFrameColor2: return "FRAME COLOR 2";
    case MenuItem::kBeside: return "BESIDE THE GAME";
    case MenuItem::kBoxShape: return "SHAPE";
    case MenuItem::kFrameWidth: return "FRAME";
    case MenuItem::kOutline: return "TEXT OUTLINE";
    case MenuItem::kTextColor: return "TEXT COLOR";
    case MenuItem::kNameColor: return "NAME COLOR";
    case MenuItem::kBoxColor: return "BOX COLOR";
    case MenuItem::kFrameColor: return "FRAME COLOR";
    case MenuItem::kListen: return "LISTEN HERE";
    case MenuItem::kSaveState: return "SAVE STATE";
    case MenuItem::kLoadState: return "LOAD STATE";
    case MenuItem::kReset: return "RESET";
    case MenuItem::kExit: return exit_armed_ ? "EXIT - PRESS AGAIN" : "EXIT";
    case MenuItem::kScaling: return "SCALING";
    case MenuItem::kAspect: return "ASPECT";
    case MenuItem::kFilters: return "FILTERS";
    case MenuItem::kExperimental: return "EXPERIMENTAL";
    case MenuItem::kStereo: return "STEREO";
    case MenuItem::kOutput: return "SOUND OUTPUT";
    case MenuItem::kBass: return "BASS BOOST";
    case MenuItem::kRoom: return "ROOM";
    case MenuItem::kSmoothTriangle: return "SMOOTH TRIANGLE";
    case MenuItem::kSoftNoise: return "SOFT NOISE";
    case MenuItem::kClonePulses: return "CLONE PULSES";
    case MenuItem::kReduceFlashing: return "REDUCE FLASHING";
    case MenuItem::kJukebox: return "JUKEBOX";
    case MenuItem::kScreenLook: return "LOOK";
    case MenuItem::kDots: return "DOTS";
    case MenuItem::kGlow: return "GLOW";
    case MenuItem::kCurved: return "CURVED";
    case MenuItem::kSmoothedTiles: return "SMOOTHED TILES";
    case MenuItem::kFilter: return "PIXELS";
    case MenuItem::kTurn: return "TATE MODE";
    case MenuItem::kTurnControls: return "TURN WITH TATE MODE";
    case MenuItem::kScanlines: return "SCANLINES";
    case MenuItem::kCropEdges: return "CROP EDGES";
    case MenuItem::kNoFlicker: return "NO FLICKER (NO SPRITE LIMIT)";
    case MenuItem::kHdPack: return "HD PACK";
    case MenuItem::kCustomSprites: return "CUSTOM SPRITES";
    case MenuItem::kBackground: return "BACKGROUND";
    case MenuItem::kOverlay: return "OVERLAY";
    case MenuItem::kFps: return "FPS";
    case MenuItem::kMusicName: return "MUSIC";
    case MenuItem::kScore: return "SCORE";
    case MenuItem::kHighScore: return "HIGH SCORE";
    case MenuItem::kLives: return "LIVES";
    case MenuItem::kEnergy: return "ENERGY";
    case MenuItem::kSpeed: return "SPEED";
    case MenuItem::kTime: return "TIME";
    case MenuItem::kButtons: return "BUTTONS";
    case MenuItem::kLayout: return "PRESET";
    case MenuItem::kArrange: return "MOVE ON SCREEN";
    case MenuItem::kOverlayText: return "TEXT AND BOXES";
    case MenuItem::kOverlayFont: return "FONT";
    case MenuItem::kPartSize: return "SIZE";
    case MenuItem::kMovePart: return "MOVE ON SCREEN";
    case MenuItem::kPutBack: return "MOVE BACK";
    case MenuItem::kNoPops: return "REMOVE POPS";
    case MenuItem::kBoxes: return "BOXES";
    case MenuItem::kLabels: return "NAMES";
    case MenuItem::kPlace: return "PLACE";
    case MenuItem::kOrder: return "ORDER";
    case MenuItem::kJoin: return "JOIN";
    case MenuItem::kStatusLine: return "STATUS LINE";
    case MenuItem::kOverlaySize: return "SIZE";
    case MenuItem::kLogging: return "WRITE A LOG";
    case MenuItem::kLook: return "MENU LOOK";
    case MenuItem::kTheme: return "THEME";
    case MenuItem::kMainColor: return "MAIN COLOR";
    case MenuItem::kSecondColor: return "SECOND COLOR";
    case MenuItem::kMotion: return "MOTION";
    case MenuItem::kPalette: return "PALETTE";
    case MenuItem::kSwapBackground: return "BACKGROUND";
    case MenuItem::kSwapSprites: return "SPRITES";
    case MenuItem::kVolume: return "MAIN VOLUME";
    case MenuItem::kPadButtons: return "BUTTONS";
    case MenuItem::kPadDefaults: return "BACK TO NORMAL";
    case MenuItem::kStick: return "LEFT STICK";
    case MenuItem::kStage: return "STAGE";
    case MenuItem::kBoss: return "BOSS";
    case MenuItem::kNoSlowdown: return "NO SLOWDOWN";
    case MenuItem::kInfiniteLives: return "INFINITE LIVES";
    case MenuItem::kStartGame: return "START";
    case MenuItem::kBack: return "BACK";
    default: break;
    }
    return "?";
}

std::string OptionsMenu::value(const Settings& settings, MenuItem item) const {
    if (const bool* const checked = checkbox_setting(settings, item)) {
        return checkbox(*checked);
    }
    if (const int part = overlay_part(item); part >= 0) {
        return place_name(settings.overlay.item(static_cast<OverlayPart>(part)).place);
    }
    if (const int button = pad_button(item); button >= 0) {
        return pad_action_name(settings.pad_map[static_cast<std::size_t>(button)]);
    }
    if (const int* const color = overlay_color(const_cast<Settings&>(settings), item)) {
        return *color == 0 ? "THEME" : kOverlayColors[*color - 1].name;
    }
    if (const std::uint32_t bit = random_part(item); bit != 0u) {
        return checkbox((settings.boot.random & bit) != 0u);
    }
    switch (item) {
    case MenuItem::kSaveState:
    case MenuItem::kLoadState: {
        const std::string& saved = settings.state_titles[static_cast<std::size_t>(settings.state_slot)];
        return std::to_string(settings.state_slot + 1) + ": " + (saved.empty() ? "EMPTY" : saved);
    }
    case MenuItem::kReplay:
        return settings.replay_titles.empty() ? "-"
            : settings.replay_titles[static_cast<std::size_t>(settings.replay)];
    case MenuItem::kBulletSpeed:
        return settings.bullet_speed == 0 ? "NORMAL SPEED"
            : settings.bullet_speed == 1 ? "75% SPEED" : "50% SPEED";
    case MenuItem::kRandomKind:
        return settings.random_kind == RandomKind::kNew ? "A NEW ONE"
            : settings.random_kind == RandomKind::kToday ? "TODAY'S GAME" : "THIS CODE";
    case MenuItem::kRandomCode:
        return settings.random_kind == RandomKind::kToday ? random_code_text(code_of_today())
            : settings.random_kind == RandomKind::kCode ? random_code_text(settings.boot.random)
            : (settings.boot.random & kRandomBits) == 0u ? "-"
                                                         : random_code_text(settings.boot.random) + " (LAST)";
    case MenuItem::kMusicFolder: return fit_name(choice_title({settings.music_rules.folder, 0}), kFileChars);
    case MenuItem::kAtEnd: return settings.music_rules.another ? "ANOTHER ONE" : "THE SAME AGAIN";
    case MenuItem::kPictureSide:
        return settings.scaling == Scaling::kStretch ? "-" : side_name(settings.picture_side);
    case MenuItem::kPictureSize:
        return settings.scaling == Scaling::kStretch ? "-" : std::to_string(settings.picture_size) + "%";
    case MenuItem::kRumble: return rumble_name(settings.rumble);
    case MenuItem::kPart: return part_name(settings.boot);
    case MenuItem::kWeapon: return weapon_name(settings.boot.weapon);
    case MenuItem::kWeaponLevel: return std::to_string(settings.boot.weapon_level);
    case MenuItem::kOption: return option_name(settings.boot.option);
    case MenuItem::kBoxShape: return shape_name(settings.overlay_look.shape);
    case MenuItem::kFrameWidth: return strength(settings.overlay_look.frame);
    case MenuItem::kFrameStyle: return frame_style_name(settings.overlay_look.frame_style);
    case MenuItem::kMessageIn: return message_motion_name(settings.message_in);
    case MenuItem::kMessageOut: return message_motion_name(settings.message_out);
    case MenuItem::kMusicWidth:
        return settings.music_width == 0 ? "THE WHOLE NAME"
            : std::to_string(kMusicWidths[settings.music_width]) + " LETTERS";
    case MenuItem::kOutline: return strength(settings.overlay_look.outline);
    case MenuItem::kOverlayFont: return kFaceNames[settings.overlay_font];
    case MenuItem::kPartSize: {
        const int size = settings.overlay.item(settings.overlay.leader(part_)).size;
        return size == 0 ? "LIKE THE OTHERS" : size_name(static_cast<OverlaySize>(size - 1));
    }
    case MenuItem::kScaling: return scaling_name(settings.scaling);
    case MenuItem::kAspect:
        return settings.scaling == Scaling::kStretch ? "-" : aspect_name(settings.aspect);
    case MenuItem::kFilter: return filter_name(settings.filter);
    case MenuItem::kTurn:
        return settings.turn == Turn::kOff ? "OFF"
            : settings.turn == Turn::kLeft ? "TOP TO THE LEFT" : "TOP TO THE RIGHT";
    case MenuItem::kScanlines:
        return settings.look.scanlines == 0
            ? "OFF" : std::to_string(settings.look.scanlines) + "%";
    case MenuItem::kStereo: return stereo_name(settings.channels.stereo);
    case MenuItem::kOutput: return output_name(settings.stage.output);
    case MenuItem::kBass: return strength(settings.stage.bass);
    case MenuItem::kRoom: return strength(settings.stage.room);
    case MenuItem::kDots: return dots_name(settings.look.dots);
    case MenuItem::kGlow: return strength(settings.look.glow);
    case MenuItem::kScreenLook: {
        const int number = look_number(settings);
        return number < 0 ? "YOUR OWN" : kLooks[number].name;
    }
    case MenuItem::kPalette: return step_palette(settings, 0).substr(0, kNameChars);
    case MenuItem::kSwapBackground: return swap_name(settings.swap.background);
    case MenuItem::kSwapSprites: return swap_name(settings.swap.sprites);
    case MenuItem::kSample: return sample_name(sample_);
    case MenuItem::kVolume: return percent(settings.volume);
    case MenuItem::kBackground: {
        const std::string file = step_background(settings, 0);
        return file.empty() ? "NONE" : fit_name(file, kFileChars);
    }
    case MenuItem::kPlace: return place_name(settings.overlay.item(part_).place);
    case MenuItem::kStatusLine: return status_line_name(settings.status_line);
    case MenuItem::kOrder:
        return std::to_string(settings.overlay.position(part_)) + " OF "
            + std::to_string(settings.overlay.count_at(settings.overlay.item(part_).place));
    case MenuItem::kJoin: {
        const OverlayPart before = settings.overlay.before(part_);
        const Join joined = settings.overlay.item(part_).joined;
        return before == part_ ? "-" : joined == Join::kNo ? "NOTHING"
            : std::string(joined == Join::kBeside ? "BESIDE " : "BELOW ") + label(item_for(before));
    }
    case MenuItem::kLayout: {
        const int number = layout_number(settings);
        return number < 0 ? "YOUR OWN" : kLayouts[number].name;
    }
    case MenuItem::kBoxes:
        return box_name(settings.overlay_look.boxes);
    case MenuItem::kOverlaySize:
        return size_name(settings.overlay_size);
    case MenuItem::kTheme: {
        const int number = theme_number(settings);
        return number < 0 ? "YOUR OWN" : kThemes[number].name;
    }
    case MenuItem::kMainColor: return kUiColors[settings.main_color].name;
    case MenuItem::kSecondColor: return kUiColors[settings.second_color].name;
    case MenuItem::kTrack:
        return std::to_string(game_track(track_).id) + " " + game_track(track_).name;
    case MenuItem::kMusicFile: return fit_name(choice_title(music_), kFileChars);
    case MenuItem::kSong: {
        const MusicFile* const file = music_file(settings);
        return std::to_string(music_.song) + " OF "
            + std::to_string(file == nullptr ? 1 : file->songs);
    }
    case MenuItem::kUseMusic:
        return checkbox(settings.music[static_cast<std::size_t>(track_)] == music_);
    case MenuItem::kRandomMusic: return random_music_name(settings.music_rules.random);
    case MenuItem::kMusicVolume: return percent(settings.music_volume);
    case MenuItem::kEffectsVolume: return percent(settings.effects_volume);
    case MenuItem::kStage: return stage_name(settings.boot.stage);
    case MenuItem::kBoss: return boss_name(settings.boot.boss);
    case MenuItem::kTimeLimit:
        return std::to_string(time_limit_score(settings.boot.time_limit));
    default: return std::string();
    }
}

const char* const* OptionsMenu::story(const Settings& settings) const {
    static constexpr const char* kStory00[] = {
        "FLIES IN CURVES AND LEAVES A TRAIL OF", "BLUE SHOTS BEHIND IT.", "",
        "NUMBER $00 IN THE LIST OF ENEMIES. IT WORKS,", "BUT NO STAGE USES IT.", "",
        "TURNED ON, IT REPLACES THE FIRST WAVE", "OF STAGE 1.", nullptr};
    static constexpr const char* kStory3E[] = {
        "ROUND AND PINK. DRIFTS STRAIGHT DOWN", "THE SCREEN.", "",
        "NUMBER $3E IN THE LIST OF ENEMIES. IT WORKS,", "BUT NO STAGE USES IT.", "",
        "TURNED ON, IT REPLACES THE SECOND WAVE", "OF STAGE 1.", nullptr};
    const MenuItem item = selected_item(settings);
    return page_ != MenuPage::kUnusedEnemies ? nullptr
        : item == MenuItem::kEnemy3E ? kStory3E : kStory00;
}

const char* OptionsMenu::help(const Settings& settings) const {
    const MenuItem selected = selected_item(settings);
    if (const int button = pad_button(selected); button >= 0) {
        return only_menu_button(settings.pad_map, static_cast<std::size_t>(button))
            ? "SET ANOTHER BUTTON TO MENU FIRST" : "WHAT THIS BUTTON DOES IN THE GAME";
    }
    switch (selected) {
    case MenuItem::kResume: return "BACK TO THE GAME";
    case MenuItem::kVideo: return "SCALING, FILTERS, BACKGROUND, TATE MODE";
    case MenuItem::kColors: return "PALETTES AND COLOR SWAPS";
    case MenuItem::kAudio: return "VOLUME, YOUR OWN MUSIC, STEREO, JUKEBOX";
    case MenuItem::kControls: return "BUTTONS AND STICK";
    case MenuItem::kPlay: return "STAGES, BOSSES AND THE OTHER MODES";
    case MenuItem::kOptions: return "INTROS, INFINITE LIVES, UNUSED ENEMIES";
    case MenuItem::kStageSelect: return "START FROM ANY STAGE";
    case MenuItem::kBossPractice: return "FIGHT ONE BOSS OF YOUR CHOICE";
    case MenuItem::kScoreAttack: return "THE BEST SCORE IN TWO MINUTES";
    case MenuItem::kTimeAttack: return "AGAINST THE CLOCK, 5 MINUTES AT MOST";
    case MenuItem::kZankiMode: return "HIDDEN MODE: START WITH 50 LIVES";
    case MenuItem::kRandom: return "OTHER ENEMIES, STAGES AND BOSSES, BY A CODE";
    case MenuItem::kBossRush: return "ALL 12 BOSSES IN A ROW, AGAINST THE CLOCK";
    case MenuItem::kRandomKind: return "TODAY'S GAME IS THE SAME FOR EVERYBODY";
    case MenuItem::kRandomCode:
        return settings.can_type ? "THE SAME CODE IS THE SAME GAME.   LEFT, RIGHT: A NEW ONE"
                                 : "SAME CODE, SAME GAME.  LEFT, RIGHT: NEW";
    case MenuItem::kShuffleEnemies: return "OTHER ENEMIES FROM THE SAME SIDE IN EACH WAVE";
    case MenuItem::kShuffleStages: return "STAGES AND AREAS MIXED, STAGE 4 AND AREA 7 LAST";
    case MenuItem::kShuffleBosses: return "ALL BUT THE FINAL BOSS CHANGE PLACES";
    case MenuItem::kShuffleMusic: return "THE STAGES' MUSIC CHANGES PLACES";
    case MenuItem::kShuffleColors: return "BACKGROUND AND SPRITES IN OTHER COLORS";
    case MenuItem::kStartGame: {
        if (settings.records == nullptr) {
            return "LEAVES THE CURRENT GAME";
        }
        const std::uint32_t code = settings.random_kind == RandomKind::kToday ? code_of_today()
                                                                              : settings.boot.random;
        if (page_ == MenuPage::kBossRush && settings.records->rush_time(settings.boot) > 0u) {
            help_text_ = "BEST TIME WITH THIS SHIP: " + time_text(settings.records->rush_time(settings.boot));
            return help_text_.c_str();
        }
        if (page_ == MenuPage::kRandom && settings.random_kind != RandomKind::kNew
            && settings.records->random_score(code) > 0u) {
            help_text_ = "BEST SCORE WITH THIS CODE: " + std::to_string(settings.records->random_score(code));
            return help_text_.c_str();
        }
        return "LEAVES THE CURRENT GAME";
    }
    case MenuItem::kRetry: return "BACK TO THE START OF THIS STAGE, BOSS OR PART";
    case MenuItem::kTypeCode:
        return settings.typed_wrong ? "THAT WAS NOT A CODE.  IT HAS 6 LETTERS AND DIGITS"
                                    : "FROM A FRIEND.  IT SETS ALL OF THE CHOICES BELOW, TOO";
    case MenuItem::kEndRandom: return "THE TITLE SCREEN, WITHOUT ANYTHING RANDOM";
    case MenuItem::kSameCode: return "THE SAME RANDOM GAME ONCE MORE";
    case MenuItem::kNewCode: return "ANOTHER RANDOM GAME WITH THE SAME CHOICES";
    case MenuItem::kReplays: return "SAVE THIS GAME AS A REPLAY, OR WATCH ONE";
    case MenuItem::kSaveReplay: return "FROM ITS START, OR FROM THE LAST RETRY OR LOAD";
    case MenuItem::kReplay: return "LEFT AND RIGHT: ANOTHER ONE";
    case MenuItem::kWatchReplay: return "HOLD A OR B TO WATCH IT FASTER";
    case MenuItem::kManual: return "THE BOOKLET THAT CAME WITH THE GAME";
    case MenuItem::kAssists: return "AUTOFIRE, SLOWER SHOTS, SMALL HIT BOX";
    case MenuItem::kAutofire: return "HOLD B TO CHARGE THE BOMB, LET GO TO DROP IT";
    case MenuItem::kBulletSpeed: return "WITH ASSISTS THE BEST SCORES ARE KEPT APART";
    case MenuItem::kSmallShip: return "SHOTS HIT ONLY THE MIDDLE OF THE SHIP";
    case MenuItem::kSoundTest: return "HIDDEN SCREEN: ALL MUSIC AND SOUNDS";
    case MenuItem::kTimeLimit: return "BELOW THIS AT 2:00 THE RUN ENDS";
    case MenuItem::kIntro: return "PLAY THE INTRO AT LAUNCH AND AFTER RESET";
    case MenuItem::kLogoScreen: return "UNUSED IN THE ORIGINAL, SHOWN BEFORE THE TITLE";
    case MenuItem::kOpenLastMode: return "START YOUR LAST MODE AT ONCE AT LAUNCH";
    case MenuItem::kEnemy00: return "FROM THE NEXT START OF STAGE 1";
    case MenuItem::kEnemy3E: return "FROM THE NEXT START OF STAGE 1";
    case MenuItem::kSample: return "WHAT THE PICTURE SHOWS";
    case MenuItem::kMusicVolume: return "LEFT AND RIGHT TO CHANGE";
    case MenuItem::kEffectsVolume: return "SHOTS, EXPLOSIONS AND OTHER SOUNDS";
    case MenuItem::kChangeMusic: return "PLAY YOUR OWN FILES INSTEAD OF THE GAME'S MUSIC";
    case MenuItem::kTrack: return game_track(track_).place;
    case MenuItem::kMusicFile:
        return settings.music_files == nullptr ? "STILL READING THE MUSIC FOLDER"
            : settings.music_files->files.empty() ? "PUT .NSF AND .MP3 FILES IN THE MUSIC FOLDER"
                                                  : "A: CHOOSE A FILE, A FOLDER OR YOUR FAVORITES";
    case MenuItem::kSong: return "THE SONG NUMBER INSIDE THE FILE";
    case MenuItem::kUseMusic: return "PLAY THIS WHEN THE GAME PLAYS THE TRACK ABOVE";
    case MenuItem::kRandomMusic: return "WHAT PLAYS FOR THE TRACKS WITHOUT A CHOICE";
    case MenuItem::kMusicFolder: return "ANY FILE IN IT, ALSO FROM THE FOLDERS INSIDE";
    case MenuItem::kAtEnd:
        return settings.music_rules.another ? "FROM THE SAME FOLDER OR LIST. CHIP TUNES GET 2:30"
                                            : "IT STARTS AGAIN UNTIL THE GAME CHANGES ITS TRACK";
    case MenuItem::kPictureSide: return "MOVE THE GAME TO MAKE ROOM FOR THE OVERLAY";
    case MenuItem::kPictureSize:
        return settings.scaling == Scaling::kInteger ? "INTEGER GOES TO THE NEXT WHOLE SIZE BELOW"
                                                     : "OF THE HEIGHT OF THE SCREEN";
    case MenuItem::kRumble: return "EXPLOSIONS AND LOST SHIPS. THE CONSOLE HAS TO ALLOW IT, TOO";
    case MenuItem::kPart: return "FROM HERE ON. IT CAN TAKE SOME SECONDS TO GET THERE";
    case MenuItem::kWeapon: return "WHAT THE SHIP HAS AT THE START";
    case MenuItem::kWeaponLevel: return "3 IS THE STRONGEST";
    case MenuItem::kOption: return "THE TWO SMALL SHIPS BESIDE YOU";
    case MenuItem::kHitboxes: return "WHAT IS HIT WHEN IT TOUCHES: YOU, ENEMIES, SHOTS";
    case MenuItem::kBeside: return "KEEPS THE OVERLAY OFF THE GAME IF THERE IS ROOM";
    case MenuItem::kBoxShape: return "THE CORNERS OF THE BOXES";
    case MenuItem::kFrameWidth: return "HOW THICK THE LINE AROUND A BOX IS";
    case MenuItem::kOutline: return "DARK LINE AROUND THE LETTERS";
    case MenuItem::kTextColor: return "NUMBERS AND NAMES OF TRACKS";
    case MenuItem::kNameColor: return "WORDS LIKE SCORE, AND THE GLOW";
    case MenuItem::kBoxColor: return "BEHIND THE TEXT";
    case MenuItem::kFrameColor: return "THE LINE, AND THE MARKS IN A BOX";
    case MenuItem::kListen: return "PLAY THE CHOICE WHILE THIS PAGE IS OPEN";
    case MenuItem::kSaveState: return "LEFT AND RIGHT: ANOTHER OF THE 8 PLACES";
    case MenuItem::kLoadState: return "BACK TO THE SAVED MOMENT, ALSO ANOTHER DAY";
    case MenuItem::kReset: return "RESTART FROM POWER-ON";
    case MenuItem::kExit: return "SAVE SETTINGS AND LEAVE";
    case MenuItem::kScaling: return "INTEGER KEEPS ALL PIXELS THE SAME SIZE";
    case MenuItem::kAspect: return "PIXEL SHAPE";
    case MenuItem::kTurn: return "FOR A SCREEN ON ITS SIDE, BEST WITH FIT SCREEN";
    case MenuItem::kTurnControls: return "FOR A CONTROLLER ON ITS SIDE, LIKE HANDHELD MODE";
    case MenuItem::kFilter: return "SHARP SUITS FIT SCREEN AND 4:3";
    case MenuItem::kFilters: return "LOOKS OF OLD SCREENS AND SMOOTHED TILES";
    case MenuItem::kScreenLook: return "READY-MADE, OR MIX YOUR OWN";
    case MenuItem::kExperimental: return "STEREO, OTHER SOUND OPTIONS AND THE JUKEBOX";
    case MenuItem::kStereo:
        switch (settings.channels.stereo) {
        case StereoMix::kSoft: return "PULSES A LITTLE APART, BASS IN THE MIDDLE";
        case StereoMix::kWide: return "PULSE 1 AND TRIANGLE LEFT, PULSE 2 AND NOISE RIGHT";
        case StereoMix::kPins: return "PULSES LEFT, THE REST RIGHT, LIKE A STEREO MOD";
        default: return "THE ORIGINAL IS MONO";
        }
    case MenuItem::kOutput:
        switch (settings.stage.output) {
        case OutputStage::kFamicom: return "THROUGH THE AMPLIFIER OF A FAMICOM";
        case OutputStage::kNes: return "THROUGH THE FILTERS OF AN NES: SOFTER, LESS BASS";
        default: return "STRAIGHT FROM THE CHIP, FULL BASS AND TREBLE";
        }
    case MenuItem::kBass: return "MORE BELOW 120 HZ";
    case MenuItem::kRoom: return "A LITTLE ECHO, BEST WITH HEADPHONES";
    case MenuItem::kSmoothTriangle: return "ROUNDER BASS WITHOUT THE CHIP'S 32 STEPS";
    case MenuItem::kSoftNoise: return "LESS HISS IN DRUMS AND EXPLOSIONS";
    case MenuItem::kClonePulses: return "THE SWAPPED TONES OF MANY CONSOLE CLONES";
    case MenuItem::kReduceFlashing: return "SOFTENS SUDDEN CHANGES IN BRIGHTNESS";
    case MenuItem::kJukebox: return "YOUR MUSIC FOLDER AND THE GAME'S OWN TRACKS";
    case MenuItem::kScanlines: return "DARKNESS BETWEEN THE LINES";
    case MenuItem::kDots:
        return settings.look.dots == Dots::kGrille ? "COLOR STRIPES OF AN ARCADE TUBE"
            : settings.look.dots == Dots::kSlots ? "COLOR SLOTS OF A TV TUBE"
            : settings.look.dots == Dots::kPixels ? "PIXEL GRID OF A HANDHELD"
            : "WHAT THE SCREEN IS MADE OF";
    case MenuItem::kGlow: return "LIGHT AROUND BRIGHT PARTS";
    case MenuItem::kCurved: return "THE SHAPE OF A TUBE";
    case MenuItem::kSmoothedTiles: return "ROUNDER SHAPES, MORE DETAIL";
    case MenuItem::kCropEdges: return "HIDE 8 LINES AT TOP AND BOTTOM";
    case MenuItem::kNoFlicker: return "SHOW ALL SPRITES, NOT JUST 8 PER LINE";
    case MenuItem::kHdPack: return "REPLACEMENT GRAPHICS";
    case MenuItem::kCustomSprites: return "USE YOUR EDITED CHR_SHEET.PNG";
    case MenuItem::kBackground:
        return settings.background_files.empty()
            ? "PUT .PNG AND .JPG FILES IN THE BACKGROUND FOLDER"
            : "FILLS THE SCREEN AROUND THE GAME";
    case MenuItem::kOverlay: return "SCORE, LIVES, ENERGY AND MORE ON THE SCREEN";
    case MenuItem::kFps:
    case MenuItem::kMusicName:
    case MenuItem::kScore:
    case MenuItem::kHighScore:
    case MenuItem::kLives:
    case MenuItem::kEnergy:
    case MenuItem::kSpeed:
    case MenuItem::kTime:
    case MenuItem::kBossHealth:
    case MenuItem::kButtons: return "LEFT AND RIGHT: PLACE     A: ORDER, JOIN, SIZE, MOVE";
    case MenuItem::kMessage: return "SUCH AS THE NAME OF THE NEXT TUNE     A: MOTION, SIZE, MOVE";
    case MenuItem::kMessageIn: return "HOW A MESSAGE APPEARS";
    case MenuItem::kMessageOut: return "HOW A MESSAGE GOES AWAY";
    case MenuItem::kMusicWidth: return "A LONGER NAME MOVES THROUGH THE BOX";
    case MenuItem::kFrameStyle: return "THE LINE AROUND EACH BOX";
    case MenuItem::kLayout: return "A START; CHANGE EACH PART BELOW AS YOU LIKE";
    case MenuItem::kBoxes: return "WHAT IS BEHIND THE TEXT";
    case MenuItem::kLabels: return "SCORE 0001200 OR JUST 0001200";
    case MenuItem::kPlace:
        return in_status_line(settings.overlay.item(part_).place)
                && settings.status_line != StatusLine::kCovered
            ? "NEEDS VIDEO, STATUS LINE: COVERED" : "WHERE IT IS ON THE SCREEN";
    case MenuItem::kOrder: return "1 IS AT THE TOP OF THOSE AT THE SAME PLACE";
    case MenuItem::kJoin: return settings.overlay.before(part_) == part_
            ? "ONLY WITH ANOTHER PART BEFORE IT AT THE SAME PLACE" : "IN ONE BOX WITH THE PART BEFORE IT";
    case MenuItem::kStatusLine:
        return settings.status_line == StatusLine::kCutOff
            ? "BIGGER PICTURE WHILE YOU PLAY, WITH FIT SCREEN"
            : settings.status_line == StatusLine::kCovered
                ? "HIDDEN, WITH ROOM FOR THE OVERLAY" : "THE GAME'S OWN, UNDER THE FIELD";
    case MenuItem::kOverlaySize: return "SIZE OF THE TEXT";
    case MenuItem::kLogging: return "HOW THE GAME RUNS, IN RECCA.LOG.  OFF: ONLY ERRORS";
    case MenuItem::kLook: return "COLORS AND MOTION OF THIS MENU AND THE OVERLAY";
    case MenuItem::kTheme: return "RECCA HAS THE COLORS OF THE LOGO";
    case MenuItem::kMainColor: return "BARS, FRAMES AND THE LOGO";
    case MenuItem::kSecondColor: return "VALUES, LABELS AND THE LOGO'S OUTLINE";
    case MenuItem::kMotion: return "SLIDE AND FADE INSTEAD OF JUMPING";
    case MenuItem::kPalette: return "YOUR .PAL FILES COME AFTER THE BUILT-IN 12";
    case MenuItem::kSwapBackground: return "NEW COLORS FOR SCENERY AND BIG BOSSES";
    case MenuItem::kSwapSprites: return "NEW COLORS FOR SHIPS, SHOTS AND ENEMIES";
    case MenuItem::kVolume: return "EVERYTHING TOGETHER";
    case MenuItem::kPadButtons: return "CHOOSE WHAT EACH BUTTON DOES";
    case MenuItem::kPadDefaults: return "L, R: MENU   ZL, ZR: MUSIC   RIGHT STICK: REWIND";
    case MenuItem::kUnusedEnemies: return "TWO ENEMIES THAT NO STAGE USES";
    case MenuItem::kNoPops: return "SOFTER START AND END OF NOTES";
    case MenuItem::kArrange: return "PUT BOXES ANYWHERE, RESIZE AND JOIN THEM";
    case MenuItem::kMovePart: return "PUT IT ANYWHERE WITH THE DIRECTIONS";
    case MenuItem::kPutBack: return "TO WHERE PLACE AND ORDER PUT IT";
    case MenuItem::kPartSize: return "OF THIS BOX ONLY";
    case MenuItem::kOverlayText: return "FONT, SIZE, BOXES AND NAMES";
    case MenuItem::kOverlayFont: return "THE LETTERS OF THE OVERLAY";
    case MenuItem::kStick: return "MOVE WITH THE LEFT STICK";
    case MenuItem::kStage: return "AREAS ARE THE SECOND QUEST";
    case MenuItem::kBoss: return boss_place(settings.boot.boss);
    case MenuItem::kNoSlowdown: return "FULL SPEED IN BUSY SCENES. OFF = NES";
    case MenuItem::kInfiniteLives: return "LIVES NEVER RUN OUT, IN EVERY MODE";
    case MenuItem::kBack: return "";
    default: break;
    }
    return "";
}

bool OptionsMenu::is_checkbox(MenuItem item) {
    Settings settings;
    return item == MenuItem::kUseMusic || random_part(item) != 0u || checkbox_setting(settings, item) != nullptr;
}

bool OptionsMenu::opens_page(MenuItem item) {
    switch (item) {
    case MenuItem::kPlay:
    case MenuItem::kOptions:
    case MenuItem::kVideo:
    case MenuItem::kColors:
    case MenuItem::kAudio:
    case MenuItem::kControls:
    case MenuItem::kStageSelect:
    case MenuItem::kBossPractice:
    case MenuItem::kScoreAttack:
    case MenuItem::kTimeAttack:
    case MenuItem::kZankiMode:
    case MenuItem::kRandom:
    case MenuItem::kBossRush:
    case MenuItem::kReplays:
    case MenuItem::kAssists:
    case MenuItem::kManual:
    case MenuItem::kFilters:
    case MenuItem::kExperimental:
    case MenuItem::kJukebox:
    case MenuItem::kOverlay:
    case MenuItem::kOverlayText:
    case MenuItem::kArrange:
    case MenuItem::kMovePart:
    case MenuItem::kPadButtons:
    case MenuItem::kUnusedEnemies:
    case MenuItem::kChangeMusic:
    case MenuItem::kMusicFolder:
    case MenuItem::kLook: return true;
    default: return false;
    }
}

float OptionsMenu::level(const Settings& settings, MenuItem item) {
    const int steps = item == MenuItem::kVolume ? settings.volume
        : item == MenuItem::kMusicVolume ? settings.music_volume
        : item == MenuItem::kEffectsVolume ? settings.effects_volume : -1;
    return static_cast<float>(steps) / kVolumeMax;
}

MenuPicture OptionsMenu::picture(const Settings& settings) const {
    MenuPicture result;
    result.boot = settings.boot;
    if (const ModeWindow* const window = mode_window(page_)) {
        result.shown = true;
        result.boot.mode = window->mode;
        if (window->mode == StartMode::kRandom && settings.random_kind == RandomKind::kToday) {
            result.boot.random = code_of_today();
        }
        if (!starts_a_stage(window->mode) || window->mode == StartMode::kRandom) {
            result.boot.weapon = result.boot.option = 0;
        }
    } else if (page_ == MenuPage::kColors) {
        result.shown = true;
        result.current_game = sample_ == 0;
        const bool boss = sample_ > kStageCount;
        result.boot.mode = boss ? StartMode::kBossPractice : StartMode::kNormal;
        (boss ? result.boot.boss : result.boot.stage) = boss ? sample_ - kStageCount : sample_;
    }
    if (page_ == MenuPage::kUnusedEnemies) {
        result.shown = true;
        result.boot.mode = StartMode::kNormal;
        result.boot.stage = 1;
        result.boot.unused_enemy = selected_item(settings) == MenuItem::kEnemy3E ? 2 : 1;
    }
    result.overlay = page_ == MenuPage::kOverlay || page_ == MenuPage::kOverlayPart
        || page_ == MenuPage::kOverlayText;
    result.arrange = page_ == MenuPage::kArrange;
    result.shown = result.shown || result.overlay;
    result.live = page_ == MenuPage::kFilters;
    return result;
}

} // namespace recca::platform
