#include "platform/boot.hpp"

#include "platform/input.hpp"
#include "platform/random_game.hpp"
#include "runtime/dispatch.hpp"
#include "runtime/game_info.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <iterator>
#include <memory>
#include <utility>

namespace recca::platform {
namespace {

// RAM used by the original game.
constexpr std::size_t kSelectedMode = 0x002Fu;  // title cursor: 0 normal, 1 score, 2 time
constexpr std::size_t kStageIndex = 0x01B5u;    // first stage, 0..11 (set by the sound test)
constexpr std::size_t kLimitPlace = 0x07FBu;    // Time Attack limit: number of zeros
constexpr std::size_t kLimitDigit = 0x07FCu;    // and the digit before them, as a tile
constexpr std::size_t kLivesCode = 0x07FDu;     // kLivesCodeOn = lives never run out
constexpr std::size_t kWarmMarker = 0x07FFu;    // kWarmValue once the score table exists
constexpr std::size_t kEnemyPhase = 0x05B1u;    // 32 slots, what an enemy is doing
constexpr std::uint8_t kSecondQuest = 4u;       // stage number of area 1
constexpr std::uint8_t kLivesCodeOn = 0xF8u;
constexpr std::uint8_t kWarmValue = 0x39u;

constexpr std::uint32_t kStageRunning = 960u;   // the stage script has started

// The stage scripts are in banks 8 and 9, which the game maps from $8000 on.
constexpr std::size_t kScriptBank = 8u;
constexpr std::uint8_t kCommandWait = 0x67u; // with the number of ticks behind it

// Bits of the flags of the ship and its options.
constexpr std::uint8_t kInvincible = 0x40u;
constexpr std::uint8_t kOptionFlags = 0x8Bu; // in use, second tile page, palette 3
constexpr std::uint8_t kOptionType = 2u;
constexpr std::ptrdiff_t kEnemySlots = 32;

constexpr int kDigitsPerPlace = 9;  // 1..9
constexpr int kFirstPlace = 2;      // limits start at 100
constexpr std::uint8_t kZeroTile = 0x20u;

struct RamRange {
    std::size_t start;
    std::size_t size;
};
constexpr RamRange kScoreRanges[] = {
    {0x07F4u, 7u}, // normal game
    {0x00F0u, 7u}, // Score Attack
    {0x00F7u, 6u}, // Time Attack
};

// Fixed points after power-on.  The intro always takes the same time.
constexpr std::uint32_t kTitleFrame = 640u;      // the title loop ($DAE7) is running
constexpr std::uint32_t kStartReleased = 660u;   // START has been seen; title fades out
constexpr std::uint32_t kModeChosen = 712u;      // the game has read the held buttons ($D444)

void run_to_frame(Machine& machine, std::uint32_t frame, std::uint8_t buttons) {
    machine.controller_state = buttons;
    while (machine.frame < frame) {
        run_block(machine);
        if (machine.apu.pending_samples() > Apu::kSampleRate / 4u) {
            (void)machine.apu.take_samples();
        }
    }
}

void set_script(Machine& machine, std::uint16_t script) {
    machine.ram[game::kScriptPtr] = static_cast<std::uint8_t>(script & 0xFFu);
    machine.ram[game::kScriptPtr + 1u] = static_cast<std::uint8_t>(script >> 8u);
    machine.ram[game::kScriptWait] = 0;
}

int script_position(const Machine& machine) {
    return machine.ram[game::kScriptPtr] + machine.ram[game::kScriptPtr + 1u] * 0x100;
}

void run_one_frame(Machine& machine) {
    const std::uint32_t frame = machine.frame;
    while (machine.frame == frame) {
        run_block(machine);
    }
    if (machine.apu.pending_samples() > Apu::kSampleRate / 4u) {
        (void)machine.apu.take_samples();
    }
}

// Let the stage run without the player until its script is at a part.  Nothing hurts the
// ship, and what does not leave by itself goes after a while: bosses, or enemies that
// the script waits for.
void run_to_part(Machine& machine, std::uint16_t script, const BootProgress& progress) {
    constexpr std::uint32_t kLongest = 60000u; // frames, twice as long as any stage
    constexpr int kPatience = 300;
    // The script stops at a waiting command in place of the part's first one.
    const std::size_t place = kScriptBank * 0x2000u + script - 0x8000u;
    const std::array<std::uint8_t, 2> command{machine.prg[place], machine.prg[place + 1u]};
    machine.prg[place] = kCommandWait;
    machine.prg[place + 1u] = 1u;
    const std::uint32_t start = machine.frame;
    int position = 0;
    int same = 0;
    while (script_position(machine) != script + 2 && machine.frame - start < kLongest) {
        machine.ram[game::kShipFlags] |= kInvincible;
        machine.ram[game::kShipTimer] = 0x40u;
        run_one_frame(machine);
        same = script_position(machine) == position ? same + 1 : 0;
        position = script_position(machine);
        if (same > kPatience && machine.ram[game::kScriptWait] == 0u) {
            std::fill_n(machine.ram.begin() + game::kEnemyFlags, kEnemySlots, std::uint8_t{0});
            machine.ram[game::kScriptRunning] = 1u;
            same = 0;
        }
        if (progress && !progress()) {
            break;
        }
    }
    machine.prg[place] = command[0];
    machine.prg[place + 1u] = command[1];
    set_script(machine, script);
    machine.ram[game::kShipTimer] = 0x60u; // a moment to look around
    machine.ram[game::kCharge] = 0u;
    machine.ram[game::kShipX] = 128u; // where every life starts
    machine.ram[game::kShipY] = 176u;
}

void start_boss(Machine& machine, int boss) {
    run_to_frame(machine, kStageRunning, 0);
    set_script(machine, game_info().fights[static_cast<std::size_t>(boss - 1)]);
}

// Call the logo screen from the end of the intro, like a JSR that returns there.
// The game then goes on to the title screen.
void call_logo_screen(Machine& machine) {
    machine.push(static_cast<std::uint8_t>((game_info().intro_end - 1u) >> 8u));
    machine.push(static_cast<std::uint8_t>((game_info().intro_end - 1u) & 0xFFu));
    machine.pc = game_info().logo_screen;
}

void start_logo_screen(Machine& machine) {
    machine.controller_state = 0;
    while (machine.pc != game_info().intro_end && machine.frame < kTitleFrame) {
        run_block(machine);
    }
    if (machine.pc == game_info().intro_end) {
        call_logo_screen(machine);
    }
}

void place_enemy(Machine& machine, const PrgRom& original, std::size_t formation,
                 std::uint8_t enemy, bool on) {
    machine.prg[formation] = on ? std::uint8_t{1} : original[formation];
    machine.prg[formation + 1u] = on ? enemy : original[formation + 1u];
}

// Buttons to hold while the game reads the chosen mode.
std::uint8_t held_code(StartMode mode) {
    switch (mode) {
    case StartMode::kZankiAttack:
        return button_bit(Button::kA) | button_bit(Button::kB)
            | button_bit(Button::kSelect) | button_bit(Button::kStart)
            | button_bit(Button::kUp);
    case StartMode::kSoundTest:
        return button_bit(Button::kA) | button_bit(Button::kSelect);
    default:
        return 0;
    }
}

// From the title screen into a game.
void start_mode(Machine& machine, const BootOptions& options, const BootProgress& progress) {
    const int boss = std::clamp(options.boss, 1, kBossCount);
    const bool practice = options.mode == StartMode::kBossPractice;
    machine.ram[kSelectedMode] = options.mode == StartMode::kScoreAttack ? 1u
        : options.mode == StartMode::kTimeAttack ? 2u : 0u;
    if (starts_a_stage(options.mode)) {
        const int stage = practice ? game::kFights[boss - 1].stage
            : options.mode == StartMode::kNormal ? std::clamp(options.stage, 1, kStageCount) : 1;
        machine.ram[kStageIndex] = static_cast<std::uint8_t>(stage - 1);
    }
    run_to_frame(machine, kStartReleased, button_bit(Button::kStart));
    run_to_frame(machine, kModeChosen, held_code(options.mode));
    if (practice) {
        start_boss(machine, boss);
    } else if (const StagePart* const part = stage_part(options)) {
        run_to_part(machine, part->script, progress);
    } else {
        return; // the start of a stage takes the ship's weapons away
    }
    take_loadout(machine, options);
}

// Frames to play before the picture is taken, chosen by eye: the boss is in view,
// or the first enemies of a stage are.
constexpr unsigned kModeFrames = 800u;
constexpr unsigned kStageFrames[] = {
    800, 800, 500, 800, 600, 700, 500, 1000, 900, 900, 900, 1000,
};
constexpr unsigned kBossFrames[] = {
    200, 200, 300, 500, 500, 400, 900, 600, 500, 500, 200, 900,
};
static_assert(std::size(kStageFrames) == kStageCount);
static_assert(std::size(kBossFrames) == kBossCount);

constexpr unsigned kUnusedEnemyFrames[] = {335, 460};
static_assert(std::size(kUnusedEnemyFrames) == 2u);

unsigned frames_after(const StagePart& part) {
    constexpr unsigned kPartFrames = 150u;
    for (std::size_t boss = 0; boss < kFightCount; ++boss) {
        if (game::kFights[boss].enemy == part.enemy) {
            return kBossFrames[boss];
        }
    }
    return kPartFrames;
}

unsigned frames_to_play(const BootOptions& options) {
    if (options.unused_enemy > 0) {
        return kUnusedEnemyFrames[std::min(options.unused_enemy, 2) - 1];
    }
    switch (options.mode) {
    case StartMode::kNormal:
        if (const StagePart* const part = stage_part(options)) {
            return frames_after(*part);
        }
        return kStageFrames[std::clamp(options.stage, 1, kStageCount) - 1];
    case StartMode::kBossPractice:
        return kBossFrames[std::clamp(options.boss, 1, kBossCount) - 1];
    default:
        return kModeFrames;
    }
}

} // namespace

const char* start_mode_name(StartMode mode) {
    switch (mode) {
    case StartMode::kIntro:
        return "INTRO";
    case StartMode::kTitle:
        return "TITLE SCREEN";
    case StartMode::kNormal:
        return "NORMAL GAME";
    case StartMode::kScoreAttack:
        return "SCORE ATTACK";
    case StartMode::kTimeAttack:
        return "TIME ATTACK";
    case StartMode::kZankiAttack:
        return "ZANKI MODE";
    case StartMode::kSoundTest:
        return "SOUND TEST";
    case StartMode::kBossPractice:
        return "BOSS PRACTICE";
    case StartMode::kLogoScreen:
        return "LOGO SCREEN";
    case StartMode::kRandom:
        return "RANDOM GAME";
    case StartMode::kBossRush:
        return "BOSS RUSH";
    case StartMode::kCount:
        break;
    }
    return "?";
}

const char* stage_name(int stage) {
    constexpr const char* kNames[] = {
        "STAGE 1", "STAGE 2", "STAGE 3", "STAGE 4",
        "AREA 1", "AREA 2", "AREA 3", "AREA 4", "AREA 5", "AREA 6", "AREA 7", "ENDING",
    };
    static_assert(std::size(kNames) == kStageCount);
    return kNames[std::clamp(stage, 1, kStageCount) - 1];
}

const char* boss_name(int boss) {
    return game::kFights[std::clamp(boss, 1, kBossCount) - 1].name;
}

const char* boss_place(int boss) {
    return game::kFights[std::clamp(boss, 1, kBossCount) - 1].place;
}

int time_limit_score(int step) {
    int score = 1 + step % kDigitsPerPlace;
    for (int zero = 0; zero < kFirstPlace + step / kDigitsPerPlace; ++zero) {
        score *= 10;
    }
    return score;
}

void place_unused_enemies(Machine& machine, const PrgRom& original, bool enemy_00,
                          bool enemy_3e) {
    place_enemy(machine, original, game_info().formations[0], 0x00u, enemy_00);
    place_enemy(machine, original, game_info().formations[1], 0x3Eu, enemy_3e);
}

bool finish_intro(Machine& machine, const BootOptions& options, bool& show_logo) {
    if (show_logo && machine.pc == game_info().intro_end) {
        show_logo = false;
        call_logo_screen(machine);
    }
    if (machine.frame < kTitleFrame) {
        return false;
    }
    write_time_limit(machine, options.time_limit);
    return true;
}

const char* weapon_name(int weapon) {
    constexpr const char* kNames[] = {"AS AT THE START", "VULCAN", "LASER", "BEAM", "FIVE WAY",
                                      "HOMING"};
    static_assert(std::size(kNames) == kWeaponCount + 1);
    return kNames[std::clamp(weapon, 0, kWeaponCount)];
}

const char* option_name(int option) {
    constexpr const char* kNames[] = {"NONE", "F - FORWARD", "B - BACKWARD", "C - STEERED",
                                      "R - ROTATE", "S - SEARCH"};
    static_assert(std::size(kNames) == kOptionCount + 1);
    return kNames[std::clamp(option, 0, kOptionCount)];
}

int part_count(int stage) {
    const std::vector<StagePart>& parts = game_info().parts;
    return static_cast<int>(std::count_if(parts.begin(), parts.end(), [stage](const StagePart& part) {
        return part.stage == stage;
    }));
}

const StagePart* stage_part(const BootOptions& options) {
    int left = options.mode == StartMode::kNormal ? options.part : 0;
    for (const StagePart& part : game_info().parts) {
        if (part.stage == options.stage && left > 0 && --left == 0) {
            return &part;
        }
    }
    return nullptr;
}

bool starts_a_stage(StartMode mode) {
    return mode == StartMode::kNormal || mode == StartMode::kBossPractice
        || mode == StartMode::kRandom || mode == StartMode::kBossRush;
}

bool ship_is_ready(const Machine& machine) {
    return machine.frame >= kStageRunning;
}

void take_loadout(Machine& machine, const BootOptions& options) {
    machine.ram[game::kMainWeapon] =
        static_cast<std::uint8_t>(std::clamp(options.weapon, 1, kWeaponCount) - 1);
    machine.ram[game::kMainWeaponLevel] = options.weapon == 0
        ? std::uint8_t{0} : static_cast<std::uint8_t>(std::clamp(options.weapon_level, 1, kWeaponLevels) - 1);
    // The two options circle around the ship, one on each side.
    const std::array<std::uint8_t, 2> angles{0x20u, 0x60u};
    const bool any = options.option > 0;
    for (std::size_t slot = 1; slot <= angles.size(); ++slot) {
        machine.ram[game::kShipFlags + slot] = any ? kOptionFlags : std::uint8_t{0};
        machine.ram[game::kShipType + slot] = kOptionType;
        machine.ram[game::kShipTimer + slot] = angles[slot - 1u];
    }
    machine.ram[game::kOptionType] = any
        ? static_cast<std::uint8_t>(std::min(options.option, kOptionCount) - 1) : std::uint8_t{0};
}

namespace {

// Run a machine without recording anything.
void run_unseen(Machine& machine, const std::function<void()>& run) {
    // The registers keep updating while nothing is recorded, so the first
    // visible frame starts from the right picture and sound state.
    const bool record_video = std::exchange(machine.record_video, false);
    const bool defer_audio = std::exchange(machine.defer_audio, false);
    const auto input = std::exchange(machine.input_for_frame, nullptr);
    run();
    machine.controller_state = 0;
    machine.record_video = record_video;
    machine.defer_audio = defer_audio;
    machine.input_for_frame = input;
    machine.video_frame.start = machine.video;
    machine.video_frame.events.clear();
    (void)machine.apu.take_samples();
}

} // namespace

void boot_game(Machine& machine, const BootOptions& options, const HighScores* scores,
               const BootProgress& progress) {
    machine.power_on();
    machine.no_slowdown = false; // the steps below count on the original timing
    if (options.mode == StartMode::kIntro) {
        return;
    }

    run_unseen(machine, [&] {
        if (options.mode == StartMode::kLogoScreen) {
            start_logo_screen(machine);
            return;
        }
        run_to_frame(machine, kTitleFrame, 0);
        write_time_limit(machine, options.time_limit);
        if (scores != nullptr) {
            write_high_scores(machine, *scores);
        }
        if (options.mode != StartMode::kTitle) {
            start_mode(machine, options, progress);
        }
    });
}

void write_time_limit(Machine& machine, int step) {
    const int value = std::clamp(step, 0, kTimeLimitSteps - 1);
    machine.ram[kLimitPlace] =
        static_cast<std::uint8_t>(kFirstPlace + value / kDigitsPerPlace);
    machine.ram[kLimitDigit] =
        static_cast<std::uint8_t>(kZeroTile + 1 + value % kDigitsPerPlace);
}

bool waits_for_reset(const Machine& machine) {
    constexpr std::uint8_t kInUse = 0x80u;
    constexpr std::uint8_t kLastBoss = 0x6Au;
    constexpr std::uint8_t kTextDone = 3u;
    if (machine.ram[kStageIndex] != kSecondQuest) {
        return false;
    }
    for (std::size_t slot = 0; slot < static_cast<std::size_t>(kEnemySlots); ++slot) {
        if ((machine.ram[game::kEnemyFlags + slot] & kInUse) != 0u
            && machine.ram[game::kEnemyType + slot] == kLastBoss
            && machine.ram[kEnemyPhase + slot] == kTextDone) {
            return true;
        }
    }
    return false;
}

void reset_to_title(Machine& machine) {
    machine.no_slowdown = false;
    machine.press_reset();
    run_unseen(machine, [&machine] {
        constexpr std::uint32_t kFadeIn = 60u; // the title picture is loaded and visible
        machine.controller_state = 0;
        while (machine.pc != game_info().intro_end && machine.frame < kTitleFrame) {
            run_block(machine);
            if (machine.apu.pending_samples() > Apu::kSampleRate / 4u) {
                (void)machine.apu.take_samples();
            }
        }
        run_to_frame(machine, machine.frame + kFadeIn, 0);
    });
}

VideoFrame make_preview(const PrgRom& original, const ChrImage& chr, const BootOptions& options,
                        const BootProgress& progress) {
    const auto machine = std::make_unique<Machine>();
    machine->prg = original;
    machine->chr = chr;
    place_unused_enemies(*machine, original, options.unused_enemy == 1,
                         options.unused_enemy == 2);
    if (options.mode == StartMode::kRandom) {
        shuffle_game(machine->prg, options.random);
    } else if (options.mode == StartMode::kBossRush) {
        write_boss_rush(machine->prg);
    }
    boot_game(*machine, options, nullptr, progress);

    const std::uint32_t last = machine->frame + frames_to_play(options);
    VideoFrame picture;
    machine->on_video_frame = [&picture](Machine&, const VideoFrame& frame) {
        picture = frame;
    };
    while (machine->frame < last) {
        // A picture needs one whole recorded frame.
        machine->record_video = machine->frame + 2u >= last;
        set_infinite_lives(*machine, true);
        run_block(*machine);
    }
    return picture;
}

void set_infinite_lives(Machine& machine, bool on) {
    machine.ram[kLivesCode] = on ? kLivesCodeOn : 0u;
}

bool read_high_scores(const Machine& machine, HighScores& scores) {
    if (machine.ram[kWarmMarker] != kWarmValue) {
        return false;
    }
    auto out = scores.begin();
    for (const RamRange& range : kScoreRanges) {
        out = std::copy_n(machine.ram.begin() + static_cast<std::ptrdiff_t>(range.start),
                          range.size, out);
    }
    return true;
}

void write_high_scores(Machine& machine, const HighScores& scores) {
    auto in = scores.begin();
    for (const RamRange& range : kScoreRanges) {
        std::copy_n(in, range.size,
                    machine.ram.begin() + static_cast<std::ptrdiff_t>(range.start));
        in += static_cast<std::ptrdiff_t>(range.size);
    }
}

bool valid_high_scores(const HighScores& scores) {
    // Digit tiles are $20-$29.
    return std::all_of(scores.begin(), scores.end(), [](std::uint8_t digit) {
        return digit >= 0x20u && digit <= 0x29u;
    });
}

bool load_high_scores(const std::string& path, HighScores& scores) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return false;
    }
    HighScores loaded{};
    const bool complete =
        std::fread(loaded.data(), 1, loaded.size(), file) == loaded.size();
    std::fclose(file);
    if (!complete || !valid_high_scores(loaded)) {
        return false;
    }
    scores = loaded;
    return true;
}

bool save_high_scores(const std::string& path, const HighScores& scores) {
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) {
        return false;
    }
    const bool written =
        std::fwrite(scores.data(), 1, scores.size(), file) == scores.size();
    return std::fclose(file) == 0 && written;
}

} // namespace recca::platform
