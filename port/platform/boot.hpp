#ifndef RECCA_PLATFORM_BOOT_HPP
#define RECCA_PLATFORM_BOOT_HPP

#include "runtime/game_info.hpp"
#include "runtime/machine.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <string>

namespace recca::platform {

// Ways into the game that the original already has, some of them only through
// hidden button codes.  docs/PLAYER.md
// explains them.
enum class StartMode {
    kIntro,        // power on normally
    kTitle,        // straight to the title screen
    kNormal,
    kScoreAttack,
    kTimeAttack,
    kZankiAttack,  // hidden: 50 lives
    kSoundTest,    // hidden
    // Saved by number, so new modes go at the end.
    kBossPractice, // one boss, at once
    kLogoScreen,   // unused: nothing in the original leads to it
    // The next two change the stage script, see random_game.hpp.
    kRandom,
    kBossRush,     // all bosses, one after the other
    kCount,
};

constexpr int kStageCount = 12; // stage 12 is the ending
constexpr int kBossCount = static_cast<int>(kFightCount);
constexpr int kWeaponCount = 5;
constexpr int kWeaponLevels = 3;
constexpr int kOptionCount = 5;

// The score Time Attack wants at 2:00 is one digit and a number of zeros.  Steps
// run 100, 200 ... 900, 1000 ... 9000000.
constexpr int kTimeLimitSteps = 45;
constexpr int kDefaultTimeLimit = 18; // 10000, like the original

struct BootOptions {
    StartMode mode = StartMode::kNormal;
    int stage = 1; // 1..kStageCount, kNormal only
    int boss = 1;  // 1..kBossCount, kBossPractice only
    int part = 0;  // kNormal: 0 = the start of the stage, 1..part_count(stage)
    // What the ship has at the start of kNormal and kBossPractice; 0 = as in the game
    int weapon = 0;       // 0..kWeaponCount
    int weapon_level = 1; // 1..kWeaponLevels
    int option = 0;       // 0..kOptionCount
    std::uint32_t random = 31u << 25u; // kRandom: the code of the game, at first with all parts
    int time_limit = kDefaultTimeLimit; // step, 0..kTimeLimitSteps - 1
    // For make_preview(): show an unused enemy, 1 = number $00, 2 = number $3E.
    int unused_enemy = 0;
};

const char* start_mode_name(StartMode mode);
const char* stage_name(int stage);
const char* boss_name(int boss);
// Where in the game the boss is.
const char* boss_place(int boss);
int time_limit_score(int step);
const char* weapon_name(int weapon);
const char* option_name(int option);
int part_count(int stage);
// The part that options start with, nullptr for the start of the stage.
const StagePart* stage_part(const BootOptions& options);

// Give the ship the weapons of options.  boot_game() does it for a boss or a part; at the
// start of a stage call it once ship_is_ready().
// The modes that begin like a normal game, so the ship can have weapons.
bool starts_a_stage(StartMode mode);
bool ship_is_ready(const Machine& machine);
void take_loadout(Machine& machine, const BootOptions& options);

using PrgRom = decltype(Machine::prg);
using ChrImage = decltype(Machine::chr);

// Enemies 00 and 3E are in the game, but no stage uses them.  Put them in place of
// the first two formations of stage 1, by editing the stage script.  original must
// be the unedited PRG; false restores a formation.
void place_unused_enemies(Machine& machine, const PrgRom& original, bool enemy_00,
                          bool enemy_3e);

// The original's hidden infinite-lives flag.  The game clears it on the way to
// the title screen, so set it again every frame to keep it on.
void set_infinite_lives(Machine& machine, bool on);

// Work that is left when a game starts with the intro (kIntro).  Call before every
// run_block() until it returns true: the title screen has been reached.
// show_logo is cleared once the unused logo screen has been put after the intro.
bool finish_intro(Machine& machine, const BootOptions& options, bool& show_logo);

// The three best results the game keeps in RAM until power-off: normal score,
// Score Attack score and Time Attack time, as the game's own digit tiles.
using HighScores = std::array<std::uint8_t, 20>;

// False until the game has set up its score table after power-on.
bool read_high_scores(const Machine& machine, HighScores& scores);
void write_high_scores(Machine& machine, const HighScores& scores);
bool valid_high_scores(const HighScores& scores);
bool load_high_scores(const std::string& path, HighScores& scores);
bool save_high_scores(const std::string& path, const HighScores& scores);

// Power the machine on and run it, without pictures or sound, up to the point
// that options ask for.  The PRG and CHR must be loaded.  scores replaces the
// built-in score table unless it is null; kIntro ignores it, because the table
// does not exist yet when that mode returns.
// A part in the middle of a stage takes a few seconds.  progress runs after each frame of it
// and returns false to give up.
using BootProgress = std::function<bool()>;
void boot_game(Machine& machine, const BootOptions& options, const HighScores* scores,
               const BootProgress& progress = {});

// After the staff roll the game shows TO BE CONTINUED and waits for the console's RESET
// button.  Then NORMAL GAME starts with area 1.  True once the text is complete.
bool waits_for_reset(const Machine& machine);

// The score that Time Attack asks for, as a step of BootOptions::time_limit.
void write_time_limit(Machine& machine, int step);

// Press RESET and run up to the title screen, without pictures or sound.
void reset_to_title(Machine& machine);

// Play a game mode for a moment on a machine of its own and return one picture
// of it.  original must be the unedited PRG.
VideoFrame make_preview(const PrgRom& original, const ChrImage& chr, const BootOptions& options,
                        const BootProgress& progress = {});

} // namespace recca::platform

#endif // RECCA_PLATFORM_BOOT_HPP
