#ifndef RECCA_PLATFORM_GAME_RUN_HPP
#define RECCA_PLATFORM_GAME_RUN_HPP

#include "platform/boot.hpp"
#include "runtime/machine.hpp"

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace recca::platform {

// What was chosen when a game was started.  The program is changed for it.
struct RunRules {
    BootOptions boot;
    bool enemy_00 = false;
    bool enemy_3e = false;
    bool show_logo = false;
};

// What the player's settings do during a frame, as bits.
enum RunFlag : std::uint8_t {
    kRunNoSlowdown = 1u,
    kRunInfiniteLives = 2u,
    kRunSmallShip = 4u,    // bullets hit only the middle of the ship
    kRunBullets75 = 8u,    // enemy shots at 75% or 50% of their speed
    kRunBullets50 = 16u,
};
constexpr std::uint8_t kRunAssists = kRunSmallShip | kRunBullets75 | kRunBullets50;

// One game from its start: the machine and all that is done to it from outside.  The same
// rules, start and input always give the same game, so replays work.
class GameRun {
public:
    explicit GameRun(Machine& machine) : machine_(machine) {}

    // The program for these rules.  base is the unedited one.
    void prepare(const PrgRom& base, const RunRules& rules);
    const RunRules& rules() const { return rules_; }
    // The machine was started with the rules by boot_game().
    void begin();
    // It is somewhere else, in the same game.
    void begin_title();

    // Play one frame.  after_block runs after each block of code.  Returns false if the
    // machine does not go on.
    bool play(std::uint8_t buttons, std::uint8_t flags, const std::function<void()>& after_block = {});

    // The machine and the rest of the state.  Between two frames only.
    using Snapshot = std::vector<std::uint8_t>;
    Snapshot save() const;
    // For the same rules.  Keeps what the music is doing if the track is the same.
    bool load(const Snapshot& snapshot);

    // Frames of the boss rush so far, without pauses.
    std::uint32_t rush_frames() const { return state_.rush_frames; }
    // A stage began in the last frame.
    bool stage_began() const { return stage_began_; }
    std::uint16_t stage_script() const { return state_.stage; }

private:
    struct State {
        bool loadout_pending = false; // take_loadout() once the stage runs
        bool own_loadout = false;     // and again for each new ship
        bool ship_lost = false;
        bool in_intro = false;        // finish_intro() is still needed
        bool logo_pending = false;
        bool lives_forced = false;
        std::uint8_t flags = 0;       // of the last frame
        std::uint32_t rush_frames = 0;
        std::uint16_t stage = 0;      // the script address of the last one that began
    };

    Machine& machine_;
    RunRules rules_;
    State state_;
    std::uint8_t ship_size_ = 0;      // in the unedited program
    bool stage_began_ = false;

    template <class Visit>
    static void visit(State& state, const Visit& visit);
    void apply_flags(std::uint8_t flags);
    void keep_loadout();
    void watch_stage();
};

// The input of a game from a snapshot on.
struct Recording {
    RunRules rules;
    GameRun::Snapshot start;
    struct Input {
        std::uint8_t buttons = 0;
        std::uint8_t flags = 0;
        std::uint32_t frames = 0;
    };
    std::vector<Input> input;
    std::uint32_t frames = 0;

    void add(std::uint8_t buttons, std::uint8_t flags);
    void cut(std::uint32_t length); // forget everything after this many frames
};

// Goes through a recording.
class ReplayReader {
public:
    explicit ReplayReader(const Recording& recording) : recording_(recording) {}
    bool next(std::uint8_t& buttons, std::uint8_t& flags); // false at the end
    int percent() const;

private:
    const Recording& recording_;
    std::size_t at_ = 0;
    std::uint32_t used_ = 0;
    std::uint32_t done_ = 0;
};

// The last half minute, for going back.
class RewindBuffer {
public:
    // Call before each frame.
    void add(const GameRun& run, std::uint32_t recorded_frames);
    // The newest snapshot, and forget it, except for the last one.
    bool back(GameRun::Snapshot& snapshot, std::uint32_t& recorded_frames);
    void clear();
    float level() const; // 0..1

private:
    static constexpr unsigned kEvery = 2u;        // frames
    static constexpr std::size_t kMost = 900u;    // 30 seconds, about 12 MB
    struct Moment {
        GameRun::Snapshot snapshot;
        std::uint32_t recorded_frames = 0;
    };
    std::deque<Moment> moments_;
    unsigned count_ = 0;
};

// Files.  game is GameInfo::content_hash; a file from another game is refused.
struct SavedGame {
    std::string title; // for the menu
    bool assisted = false;
    Recording recording; // a saved state has no input
};
bool save_game(const std::string& path, const std::string& game, const SavedGame& saved);
bool load_game(const std::string& path, const std::string& game, SavedGame& saved,
               bool title_only = false);

// The clock of the game and what is being played: "STAGE 2  01:23".
std::string describe_run(const Machine& machine, const RunRules& rules);
std::string time_text(std::uint32_t frames); // "1:23.45"

} // namespace recca::platform

#endif // RECCA_PLATFORM_GAME_RUN_HPP
