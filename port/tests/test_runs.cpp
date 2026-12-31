// Saved states, rewinding, replays, the random game, the boss rush and the assists.  Most of
// it needs the ROM as the first argument.
#include "platform/game_run.hpp"
#include "platform/hitboxes.hpp"
#include "platform/input.hpp"
#include "platform/random_game.hpp"
#include "platform/records.hpp"
#include "platform/rom.hpp"
#include "runtime/dispatch.hpp"
#include "runtime/game_script.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <memory>
#include <set>
#include <string>

namespace {

using namespace recca::platform;
using recca::Machine;
namespace game = recca::game;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", message);
    }
}

struct Game {
    std::unique_ptr<Machine> machine = std::make_unique<Machine>();
    GameRun run{*machine};

    Game(const RomImage& rom, const BootOptions& options) {
        machine->chr = rom.chr;
        RunRules rules;
        rules.boot = options;
        run.prepare(rom.prg, rules);
        boot_game(*machine, options, nullptr);
        run.begin();
    }
    int script() const {
        return machine->ram[game::kScriptPtr] + machine->ram[game::kScriptPtr + 1u] * 0x100;
    }
    // Go on without harm.  What the script waits for goes away after a while.
    void drift() {
        machine->ram[game::kShipFlags] |= 0x40u;
        run.play(0, kRunNoSlowdown | kRunInfiniteLives);
        same_ = script() == position_ ? same_ + 1 : 0;
        position_ = script();
        if (same_ > 300 && machine->ram[game::kScriptWait] == 0u) {
            std::fill_n(machine->ram.begin() + game::kEnemyFlags, 32, std::uint8_t{0});
            machine->ram[game::kScriptRunning] = 1u;
            same_ = 0;
        }
    }

private:
    int same_ = 0;
    int position_ = 0;
};

std::uint8_t some_buttons(int frame) {
    const auto mixed = static_cast<unsigned>(frame / 9) * 2654435761u;
    return static_cast<std::uint8_t>((mixed >> 20u) & 0xF3u); // not START or SELECT
}

void test_codes() {
    std::uint32_t code = 0;
    for (const std::uint32_t wanted : {0u, 1u, kRandomParts, kRandomParts | kRandomBits, daily_code(2026, 12, 24)}) {
        check(read_random_code(random_code_text(wanted), code) && code == wanted, "code as text and back");
    }
    check(random_code_text(kRandomParts) == "Z00-000", "the first letter says what is shuffled");
    check(read_random_code(" zoi l00", code) && random_code_text(code) == "Z01-100", "typing errors");
    check(!read_random_code("ABC", code) && !read_random_code("ABCDEFG", code)
              && !read_random_code("AB*DEF", code), "not codes");
    check(daily_code(2026, 12, 24) != daily_code(2026, 12, 25), "every day another game");
    check((new_random_code(kRandomMusic) & kRandomParts) == kRandomMusic, "parts of a new code");
}

void test_records() {
    Records records;
    BootOptions ship;
    check(records.add_rush_time(ship, 9000u) && !records.add_rush_time(ship, 9001u)
              && records.add_rush_time(ship, 8000u), "a shorter time is better");
    ship.weapon = 2;
    check(records.rush_time(ship) == 0u, "each ship has its own time");
    check(records.add_random_score(5u, 100u) && !records.add_random_score(5u, 90u), "a higher score is better");
    for (std::uint32_t code = 100; code < 400u; ++code) {
        records.add_random_score(code, code);
    }
    check(records.random_score(5u) == 0u && records.random_score(399u) == 399u, "old games are forgotten");
    Records again;
    again.read(records.text() + "nonsense\nrush x\nrandom ??? 5\n");
    check(again.text() == records.text() && again.rush_time(BootOptions{}) == 8000u, "records as text and back");
    check(time_text(60u * 83u + 30u) == "1:23.50", "a time as text");
}

void test_replay(const RomImage& rom) {
    BootOptions options;
    options.mode = StartMode::kRandom;
    options.random = daily_code(2026, 12, 24);
    Game played(rom, options);
    Recording recording{played.run.rules(), played.run.save(), {}, 0u};
    RewindBuffer rewind;
    constexpr int kFrames = 5000;
    for (int frame = 0; frame < kFrames; ++frame) {
        const auto flags = static_cast<std::uint8_t>(
            kRunNoSlowdown | kRunInfiniteLives | (frame > 2500 ? kRunSmallShip | kRunBullets50 : 0));
        rewind.add(played.run, recording.frames);
        recording.add(some_buttons(frame), flags);
        played.run.play(some_buttons(frame), flags);
    }

    const std::string path = "test_runs.rcr";
    SavedGame saved{"A TITLE", true, recording};
    check(save_game(path, "game", saved) && save_game(path, "game", saved), "write, also over the old one");
    SavedGame title;
    SavedGame loaded;
    check(load_game(path, "game", title, true) && title.title == "A TITLE" && title.assisted, "read the title");
    check(!load_game(path, "another", loaded), "not from another game");
    check(load_game(path, "game", loaded) && loaded.recording.frames == recording.frames, "read a replay");
    std::remove(path.c_str());

    Game watched(rom, BootOptions{});
    watched.run.prepare(rom.prg, loaded.recording.rules);
    check(watched.run.load(loaded.recording.start), "go to the start");
    ReplayReader reader(loaded.recording);
    std::uint8_t buttons = 0;
    std::uint8_t flags = 0;
    while (reader.next(buttons, flags)) {
        watched.run.play(buttons, flags);
    }
    check(watched.machine->ram == played.machine->ram && watched.machine->video.vram == played.machine->video.vram
              && watched.machine->frame == played.machine->frame, "the replay is the same game");

    GameRun::Snapshot moment;
    std::uint32_t at = 0;
    for (int step = 0; step < 300; ++step) {
        check(rewind.back(moment, at), "go back");
    }
    check(at < recording.frames - 590u && played.run.load(moment), "ten seconds earlier");
    Recording cut = recording;
    cut.cut(at);
    check(cut.frames == at, "the recording ends there");
    ReplayReader rest(recording);
    for (std::uint32_t frame = 0; rest.next(buttons, flags); ++frame) {
        if (frame >= at) {
            played.run.play(buttons, flags);
        }
    }
    check(watched.machine->ram == played.machine->ram, "from there it is still the same game");
    moment.resize(moment.size() / 2u);
    check(!played.run.load(moment), "a broken state");
}

void test_random(const RomImage& rom) {
    auto prg = std::make_unique<PrgRom>(rom.prg);
    shuffle_game(*prg, 1234u);
    check(*prg == rom.prg, "nothing to shuffle");
    auto one = std::make_unique<PrgRom>(rom.prg);
    shuffle_game(*one, 1234u | kRandomEnemies);
    shuffle_game(*prg, 1234u | kRandomParts);
    check(*one != rom.prg && *one != *prg, "each part changes something");
    auto again = std::make_unique<PrgRom>(rom.prg);
    shuffle_game(*again, 1234u | kRandomParts);
    check(*again == *prg, "the same code is the same game");
    constexpr std::size_t kScriptBanks = 8u * 0x2000u;
    check(std::equal(rom.prg.begin(), rom.prg.begin() + kScriptBanks, prg->begin())
              && std::equal(rom.prg.begin() + kScriptBanks + 0x4000, rom.prg.end(), prg->begin() + kScriptBanks + 0x4000),
          "only the script changes");

    BootOptions options;
    options.mode = StartMode::kRandom;
    options.random = daily_code(2027, 1, 1);
    Game game_run(rom, options);
    constexpr int kEnding = 0xADAF;
    constexpr int kEndingEnd = 0xAE45;
    std::set<int> fights;
    int stages = 0;
    int frames = 0;
    for (; frames < 200000 && (game_run.script() < kEnding || game_run.script() >= kEndingEnd); ++frames) {
        game_run.drift();
        fights.insert(rush_fight(*game_run.machine));
        stages += game_run.run.stage_began() ? 1 : 0;
    }
    check(frames < 200000, "a random game reaches its ending");
    check(fights.count(kBossCount) == 1u && fights.size() >= 10u && stages >= 3, "with stages and bosses");
}

void test_boss_rush(const RomImage& rom) {
    BootOptions options;
    options.mode = StartMode::kBossRush;
    options.weapon = 2;
    options.weapon_level = 3;
    Game rush(rom, options);
    std::vector<int> order;
    int frames = 0;
    for (; frames < 60000 && !rush_is_over(*rush.machine); ++frames) {
        rush.drift();
        const int fight = rush_fight(*rush.machine);
        if (fight > 0 && (order.empty() || order.back() != fight)) {
            order.push_back(fight);
        }
    }
    check(rush.machine->ram[game::kMainWeapon] == 1u && rush.machine->ram[game::kMainWeaponLevel] == 2u, "the ship's weapon");
    bool in_order = order.size() == static_cast<std::size_t>(kBossCount);
    for (std::size_t i = 0; in_order && i < order.size(); ++i) {
        in_order = order[i] == static_cast<int>(i) + 1;
    }
    check(in_order, "all bosses, one after the other");
    const std::uint32_t time = rush.run.rush_frames();
    for (int frame = 0; frame < 700; ++frame) {
        rush.drift();
    }
    check(rush_is_over(*rush.machine) && rush.run.rush_frames() == time && time > 3000u, "the clock stops at the end");
}

void test_assists(const RomImage& rom) {
    // The way of one shot, with and without slower shots
    BootOptions options;
    options.mode = StartMode::kBossPractice;
    options.boss = 1;
    std::array<double, 3> way{};
    for (std::size_t speed = 0; speed < way.size(); ++speed) {
        Game fight(rom, options);
        constexpr std::array<int, 3> kSlower{0, kRunBullets75, kRunBullets50};
        const int slower = kSlower[speed];
        auto& ram = fight.machine->ram;
        for (int frame = 0; frame < 900; ++frame) {
            ram[game::kShipFlags] |= 0x40u;
            fight.run.play(0, kRunInfiniteLives);
        }
        constexpr std::size_t kSlot = 9u; // a plain shot of our own, straight down
        constexpr std::size_t kSpeedX = 0x07B1u;
        constexpr std::size_t kSpeedY = 0x0731u;
        std::fill_n(ram.begin() + game::kBulletFlags, 32, std::uint8_t{0});
        ram[game::kBulletType + kSlot] = 0u;
        ram[game::kBulletX + kSlot] = 20u;
        ram[game::kBulletY + kSlot] = 20u;
        ram[kSpeedX + kSlot] = 0u;
        ram[kSpeedY + kSlot] = 2u;
        ram[game::kBulletFlags + kSlot] = 0x90u; // in whole pixels
        for (int frame = 0; frame < 40; ++frame) {
            ram[game::kShipFlags] |= 0x40u;
            fight.run.play(0, static_cast<std::uint8_t>(kRunInfiniteLives | slower));
        }
        way[speed] = ram[game::kBulletY + kSlot] - 20.0;
    }
    check(way[0] > 40.0 && way[1] > way[0] * 0.7 && way[1] < way[0] * 0.8 && way[2] > way[0] * 0.45
              && way[2] < way[0] * 0.55, "slower shots");

    Game small(rom, BootOptions{});
    for (int frame = 0; frame < 300; ++frame) {
        small.run.play(0, kRunSmallShip);
    }
    const auto ship_size = [&small] {
        for (const HitBox& box : find_hitboxes(*small.machine)) {
            if (box.kind == HitBox::Kind::kShip) {
                return box.half_width;
            }
        }
        return 0.0f;
    };
    check(ship_size() == 1.0f, "a small hit box");
    small.run.play(0, 0);
    check(ship_size() == 3.0f && small.machine->prg == rom.prg, "and the usual one again");
}

} // namespace

int main(int argc, char** argv) {
    test_codes();
    test_records();
    if (argc > 1) {
        const auto rom = std::make_unique<RomImage>();
        if (load_rom(argv[1], *rom, nullptr) != RomLoadError::kNone) {
            std::fprintf(stderr, "cannot read %s\n", argv[1]);
            return 2;
        }
        test_replay(*rom);
        test_random(*rom);
        test_boss_rush(*rom);
        test_assists(*rom);
    }
    if (failures > 0) {
        std::fprintf(stderr, "test_runs: %d failure(s)\n", failures);
        return 1;
    }
    std::puts("test_runs: passed");
    return 0;
}
