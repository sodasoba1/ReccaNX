#include "platform/boot.hpp"

#include "platform/input.hpp"
#include "runtime/dispatch.hpp"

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
constexpr std::uint8_t kLivesCodeOn = 0xF8u;
constexpr std::uint8_t kWarmValue = 0x39u;

// The stage script: a list of commands for enemies, bosses and backgrounds.
constexpr std::size_t kScriptPointer = 0x006Fu; // two bytes, low first
constexpr std::size_t kScriptWait = 0x0074u;    // frames until the next command
constexpr std::uint32_t kStageRunning = 960u;   // the stage script has started

// Where each boss fight begins in the stage scripts, in the order of the game.
// Stage 4 is a boss rush; the four listed here meet the player for the first time.
struct Boss {
    int stage;
    std::uint16_t script;
    const char* place;
};
constexpr Boss kBosses[] = {
    {1, 0x996Eu, "FROM STAGE 1"},
    {2, 0xA098u, "FROM STAGE 2"},
    {3, 0xA343u, "FROM STAGE 3, FIRST BOSS"},
    {3, 0xA346u, "FROM STAGE 3, SECOND BOSS"},
    {4, 0xA39Eu, "FROM STAGE 4, FIRST BOSS"},
    {4, 0xA62Fu, "FROM STAGE 4, SIXTH BOSS"},
    {4, 0xA712u, "FROM STAGE 4, EIGHTH BOSS"},
    {4, 0xA7DDu, "FROM STAGE 4, LAST BOSS"},
    {5, 0xB1E3u, "FROM AREA 1"},
    {6, 0xB485u, "FROM AREA 2"},
    {11, 0xBFE4u, "FROM AREA 7, THE END OF THE GAME"},
};
static_assert(std::size(kBosses) == kBossCount);

// The first two formations of stage 1 in the PRG (bank 8, $9842 and $984A): how
// many enemies and which one.  All enemy commands have the same length.
constexpr std::size_t kFormation1 = 0x11842u;
constexpr std::size_t kFormation2 = 0x1184Au;

// The unused logo screen.  The intro ends at kIntroEnd; the routine was meant to
// be called there.
constexpr std::uint16_t kIntroEnd = 0xD4BFu;
constexpr std::uint16_t kLogoRoutine = 0xD4C7u;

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

void start_boss(Machine& machine, const Boss& boss) {
    run_to_frame(machine, kStageRunning, 0);
    machine.ram[kScriptPointer] = static_cast<std::uint8_t>(boss.script & 0xFFu);
    machine.ram[kScriptPointer + 1u] = static_cast<std::uint8_t>(boss.script >> 8u);
    machine.ram[kScriptWait] = 0;
}

// Call the logo screen from the end of the intro, like a JSR that returns there.
// The game then goes on to the title screen.
void call_logo_screen(Machine& machine) {
    machine.push(static_cast<std::uint8_t>((kIntroEnd - 1u) >> 8u));
    machine.push(static_cast<std::uint8_t>((kIntroEnd - 1u) & 0xFFu));
    machine.pc = kLogoRoutine;
}

void start_logo_screen(Machine& machine) {
    machine.controller_state = 0;
    while (machine.pc != kIntroEnd && machine.frame < kTitleFrame) {
        run_block(machine);
    }
    if (machine.pc == kIntroEnd) {
        call_logo_screen(machine);
    }
}

void write_time_limit(Machine& machine, int step) {
    const int value = std::clamp(step, 0, kTimeLimitSteps - 1);
    machine.ram[kLimitPlace] =
        static_cast<std::uint8_t>(kFirstPlace + value / kDigitsPerPlace);
    machine.ram[kLimitDigit] =
        static_cast<std::uint8_t>(kZeroTile + 1 + value % kDigitsPerPlace);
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
void start_mode(Machine& machine, const BootOptions& options) {
    const Boss& boss = kBosses[std::clamp(options.boss, 1, kBossCount) - 1];
    const bool practice = options.mode == StartMode::kBossPractice;
    machine.ram[kSelectedMode] = options.mode == StartMode::kScoreAttack ? 1u
        : options.mode == StartMode::kTimeAttack ? 2u : 0u;
    if (practice || options.mode == StartMode::kNormal) {
        const int stage = practice ? boss.stage : std::clamp(options.stage, 1, kStageCount);
        machine.ram[kStageIndex] = static_cast<std::uint8_t>(stage - 1);
    }
    run_to_frame(machine, kStartReleased, button_bit(Button::kStart));
    run_to_frame(machine, kModeChosen, held_code(options.mode));
    if (practice) {
        start_boss(machine, boss);
    }
}

// Frames to play before the picture is taken, chosen by eye: the boss is in view,
// or the first enemies of a stage are.
constexpr unsigned kModeFrames = 800u;
constexpr unsigned kStageFrames[] = {
    800, 800, 500, 800, 600, 700, 500, 1000, 900, 900, 900, 1000,
};
constexpr unsigned kBossFrames[] = {
    200, 300, 500, 500, 200, 600, 500, 200, 900, 400, 900,
};
static_assert(std::size(kStageFrames) == kStageCount);
static_assert(std::size(kBossFrames) == kBossCount);

constexpr unsigned kUnusedEnemyFrames[] = {335, 460};
static_assert(std::size(kUnusedEnemyFrames) == 2u);

unsigned frames_to_play(const BootOptions& options) {
    if (options.unused_enemy > 0) {
        return kUnusedEnemyFrames[std::min(options.unused_enemy, 2) - 1];
    }
    switch (options.mode) {
    case StartMode::kNormal:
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
    constexpr const char* kNames[] = {
        "BOSS 1", "BOSS 2", "BOSS 3", "BOSS 4", "BOSS 5", "BOSS 6",
        "BOSS 7", "BOSS 8", "BOSS 9", "BOSS 10", "FINAL BOSS",
    };
    static_assert(std::size(kNames) == kBossCount);
    return kNames[std::clamp(boss, 1, kBossCount) - 1];
}

const char* boss_place(int boss) {
    return kBosses[std::clamp(boss, 1, kBossCount) - 1].place;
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
    place_enemy(machine, original, kFormation1, 0x00u, enemy_00);
    place_enemy(machine, original, kFormation2, 0x3Eu, enemy_3e);
}

bool finish_intro(Machine& machine, const BootOptions& options, bool& show_logo) {
    if (show_logo && machine.pc == kIntroEnd) {
        show_logo = false;
        call_logo_screen(machine);
    }
    if (machine.frame < kTitleFrame) {
        return false;
    }
    write_time_limit(machine, options.time_limit);
    return true;
}

void boot_game(Machine& machine, const BootOptions& options, const HighScores* scores) {
    machine.power_on();
    machine.no_slowdown = false; // the steps below count on the original timing
    if (options.mode == StartMode::kIntro) {
        return;
    }

    // The registers keep updating while nothing is recorded, so the first
    // visible frame starts from the right picture and sound state.
    const bool record_video = std::exchange(machine.record_video, false);
    const bool defer_audio = std::exchange(machine.defer_audio, false);
    const auto input = std::exchange(machine.input_for_frame, nullptr);

    if (options.mode == StartMode::kLogoScreen) {
        start_logo_screen(machine);
    } else {
        run_to_frame(machine, kTitleFrame, 0);
        write_time_limit(machine, options.time_limit);
        if (scores != nullptr) {
            write_high_scores(machine, *scores);
        }
        if (options.mode != StartMode::kTitle) {
            start_mode(machine, options);
        }
    }

    machine.controller_state = 0;
    machine.record_video = record_video;
    machine.defer_audio = defer_audio;
    machine.input_for_frame = input;
    machine.video_frame.start = machine.video;
    machine.video_frame.events.clear();
    (void)machine.apu.take_samples();
}

VideoFrame make_preview(const PrgRom& original, const ChrImage& chr,
                               const BootOptions& options) {
    const auto machine = std::make_unique<Machine>();
    machine->prg = original;
    machine->chr = chr;
    place_unused_enemies(*machine, original, options.unused_enemy == 1,
                         options.unused_enemy == 2);
    boot_game(*machine, options, nullptr);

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
