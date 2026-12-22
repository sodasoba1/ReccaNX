#ifndef RECCA_PLATFORM_BOOT_HPP
#define RECCA_PLATFORM_BOOT_HPP

#include "runtime/machine.hpp"

#include <array>
#include <cstdint>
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
    kCount,
};

constexpr int kStageCount = 12; // stage 12 is the ending
constexpr int kBossCount = 11;

// The score Time Attack wants at 2:00 is one digit and a number of zeros.  Steps
// run 100, 200 ... 900, 1000 ... 9000000.
constexpr int kTimeLimitSteps = 45;
constexpr int kDefaultTimeLimit = 18; // 10000, like the original

struct BootOptions {
    StartMode mode = StartMode::kNormal;
    int stage = 1; // 1..kStageCount, kNormal only
    int boss = 1;  // 1..kBossCount, kBossPractice only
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
void boot_game(Machine& machine, const BootOptions& options, const HighScores* scores);

// Play a game mode for a moment on a machine of its own and return one picture
// of it.  original must be the unedited PRG.
VideoFrame make_preview(const PrgRom& original, const ChrImage& chr,
                               const BootOptions& options);

} // namespace recca::platform

#endif // RECCA_PLATFORM_BOOT_HPP
