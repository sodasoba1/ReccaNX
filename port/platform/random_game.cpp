#include "platform/random_game.hpp"

#include "runtime/game_info.hpp"
#include "runtime/game_script.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <ctime>
#include <iterator>
#include <utility>
#include <vector>

namespace recca::platform {
namespace {

constexpr char kDigits[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
constexpr int kCodeDigits = 6;
constexpr unsigned kDigitBits = 5u;

// The script is in banks 8 and 9 from $8000, and in bank 15 from $E000.
std::size_t script_offset(std::uint16_t address) {
    constexpr std::size_t kBank = 0x2000u;
    return address >= 0xE000u ? 15u * kBank + address - 0xE000u : 8u * kBank + address - 0x8000u;
}

// Our own, because the standard library's are not the same everywhere.
class Random {
public:
    explicit Random(std::uint32_t seed) : state_(seed) {}
    std::uint32_t next() {
        state_ += 0x9E3779B9u;
        std::uint32_t mixed = state_;
        mixed = (mixed ^ (mixed >> 16u)) * 0x21F0AAADu;
        mixed = (mixed ^ (mixed >> 15u)) * 0x735A2D97u;
        return mixed ^ (mixed >> 15u);
    }
    std::size_t below(std::size_t count) { return next() % static_cast<std::uint32_t>(count); }
    template <class List>
    void shuffle(List& list) {
        for (std::size_t left = std::size(list); left > 1u; --left) {
            std::swap(list[left - 1u], list[below(left)]);
        }
    }

private:
    std::uint32_t state_;
};

std::uint16_t read_address(const PrgRom& prg, std::size_t at) {
    return static_cast<std::uint16_t>(prg[at] | (prg[at + 1u] << 8u));
}

void write_address(PrgRom& prg, std::size_t at, std::uint16_t address) {
    prg[at] = static_cast<std::uint8_t>(address & 0xFFu);
    prg[at + 1u] = static_cast<std::uint8_t>(address >> 8u);
}

// Calls visit(offset, address) for each command between two addresses.
template <class Visit>
void each_command(const PrgRom& prg, std::uint16_t start, std::uint16_t end, const Visit& visit) {
    std::uint32_t address = start;
    while (address < end) {
        const std::size_t at = script_offset(static_cast<std::uint16_t>(address));
        const std::uint8_t length = game::kCommandLength[prg[at] & 0x7Fu];
        visit(at, static_cast<std::uint16_t>(address));
        address += length;
    }
}

int columns(const PrgRom& prg, std::size_t at) {
    int count = 0;
    for (unsigned mask = read_address(prg, at + 1u); mask != 0u; mask &= mask - 1u) {
        ++count;
    }
    return count;
}

// Within a part of a stage, all waves of one enemy become the same other one.  That keeps
// what makes a part look planned.
void shuffle_enemies(PrgRom& prg, Random random) {
    std::vector<std::uint16_t> starts;
    for (const StagePart& part : game_info().parts) {
        starts.push_back(part.script);
    }
    std::sort(starts.begin(), starts.end());
    constexpr std::size_t kCommands = 64u;
    std::array<std::uint8_t, kCommands> now{};
    std::array<bool, kCommands> heavy{};
    std::size_t next_part = 0;
    const auto draw = [&] {
        for (std::size_t command = 0; command < kCommands; ++command) {
            now[command] = static_cast<std::uint8_t>(command);
        }
        for (const game::EnemyGroup& group : game::kEnemyGroups) {
            for (std::size_t i = 0; i < group.count; ++i) {
                now[group.commands[i]] = group.commands[random.below(group.count)];
                heavy[group.commands[i]] = group.heavy;
            }
        }
    };
    draw();
    constexpr int kMostHeavy = 2; // more of them at once stay as they are
    each_command(prg, game::kScriptStart, game::kScriptEnd, [&](std::size_t at, std::uint16_t address) {
        while (next_part < starts.size() && starts[next_part] <= address) {
            ++next_part;
            draw();
        }
        if (prg[at] < kCommands && (!heavy[prg[at]] || columns(prg, at) <= kMostHeavy)) {
            prg[at] = now[prg[at]];
        }
    });
}

void shuffle_stages(PrgRom& prg, Random random) {
    std::vector<std::uint16_t> stages;
    for (const std::uint16_t call : game::kStageCalls) {
        stages.push_back(read_address(prg, script_offset(call) + 1u));
    }
    random.shuffle(stages);
    for (std::size_t i = 0; i < stages.size(); ++i) {
        write_address(prg, script_offset(game::kStageCalls[i]) + 1u, stages[i]);
    }
}

// Every boss is another one all the time, so stage 4 still has ten different ones.  The final
// boss stays where it is.
void shuffle_bosses(PrgRom& prg, Random random) {
    constexpr std::size_t kCount = std::size(game::kFightScripts) - 1u;
    std::array<std::uint16_t, kCount> bosses{};
    std::copy_n(std::begin(game::kFightScripts), kCount, bosses.begin());
    random.shuffle(bosses);
    each_command(prg, game::kScriptStart, game::kScriptEnd, [&](std::size_t at, std::uint16_t) {
        if (prg[at] != game::kCommandCall && prg[at] != game::kCommandJump) {
            return;
        }
        const auto* const end = std::begin(game::kFightScripts) + kCount;
        const auto* const found = std::find(std::begin(game::kFightScripts), end, read_address(prg, at + 1u));
        if (found != end) {
            write_address(prg, at + 1u,
                          bosses[static_cast<std::size_t>(found - std::begin(game::kFightScripts))]);
        }
    });
}

void shuffle_music(PrgRom& prg, Random random) {
    constexpr std::array<std::uint8_t, 10> kStageMusic{2, 3, 4, 5, 6, 7, 8, 9, 10, 15};
    std::array<std::uint8_t, 10> music = kStageMusic;
    random.shuffle(music);
    each_command(prg, game::kScriptStart, game::kScriptEnd, [&](std::size_t at, std::uint16_t) {
        if (prg[at] == game::kCommandPlayMusic) {
            const auto found = std::find(kStageMusic.begin(), kStageMusic.end(), prg[at + 1u]);
            if (found != kStageMusic.end()) {
                prg[at + 1u] = music[static_cast<std::size_t>(found - kStageMusic.begin())];
            }
        }
    });
}

// A sequence of its own for each part, so that turning one off does not change the others.
Random random_for(std::uint32_t code, std::uint32_t part) {
    return Random((code & kRandomBits) * 31u + part);
}

std::vector<std::uint8_t> rush_script(std::uint16_t& end) {
    std::vector<std::uint8_t> script{
        game::kCommandLoadMap, 4u, // stars
        game::kCommandStatusBarOn, game::kCommandScrollSpeed, 0x10u,
        game::kCommandPlayMusic, 7u, game::kCommandScrollSpeed, 1u,
        game::kCommandFadeIn, 0x70u, game::kCommandSolidBackground, 0u, game::kCommandWait, 4u,
    };
    const auto go = [&script](std::uint8_t command, std::uint16_t address) {
        script.insert(script.end(), {command, static_cast<std::uint8_t>(address & 0xFFu),
                                     static_cast<std::uint8_t>(address >> 8u)});
    };
    for (std::size_t fight = 0; fight < std::size(game::kFightScripts); ++fight) {
        go(game::kCommandCall, game::kFightScripts[fight]);
        if (fight + 1u < std::size(game::kFightScripts)) {
            go(game::kCommandCall, game::kInterlude);
        }
    }
    end = static_cast<std::uint16_t>(game::kFirstStageScript + script.size());
    script.insert(script.end(), {game::kCommandWait, 0xFFu});
    go(game::kCommandJump, end);
    return script;
}

} // namespace

std::string random_code_text(std::uint32_t code) {
    std::string text;
    for (int digit = kCodeDigits - 1; digit >= 0; --digit) {
        text += kDigits[(code >> (kDigitBits * static_cast<unsigned>(digit))) & 31u];
        text += digit == kCodeDigits / 2 ? "-" : "";
    }
    return text;
}

bool read_random_code(const std::string& text, std::uint32_t& code) {
    std::uint32_t result = 0;
    int digits = 0;
    for (char letter : text) {
        if (letter == ' ' || letter == '-') {
            continue;
        }
        letter = letter >= 'a' && letter <= 'z' ? static_cast<char>(letter - 'a' + 'A') : letter;
        letter = letter == 'O' ? '0' : letter == 'I' || letter == 'L' ? '1' : letter;
        const char* const end = kDigits + sizeof(kDigits) - 1u;
        const char* const found = std::find(kDigits, end, letter);
        if (found == end || ++digits > kCodeDigits) {
            return false;
        }
        result = (result << kDigitBits) | static_cast<std::uint32_t>(found - kDigits);
    }
    if (digits != kCodeDigits) {
        return false;
    }
    code = result;
    return true;
}

std::uint32_t new_random_code(std::uint32_t parts) {
    static std::uint32_t count = 0;
    const auto now = std::chrono::high_resolution_clock::now().time_since_epoch().count();
    const auto seconds = static_cast<std::uint32_t>(std::time(nullptr));
    Random random(static_cast<std::uint32_t>(now) ^ (seconds * 2654435761u) ^ (++count << 20u));
    return (random.next() & kRandomBits) | (parts & kRandomParts);
}

std::uint32_t daily_code(int year, int month, int day) {
    Random random(static_cast<std::uint32_t>(year * 10000 + month * 100 + day));
    return (random.next() & kRandomBits) | kRandomParts;
}

std::uint32_t code_of_today() {
    const std::time_t now = std::time(nullptr);
    const std::tm* const day = std::gmtime(&now); // the same day everywhere
    return day == nullptr ? daily_code(2000, 1, 1)
                          : daily_code(day->tm_year + 1900, day->tm_mon + 1, day->tm_mday);
}

void shuffle_game(PrgRom& prg, std::uint32_t code) {
    if ((code & kRandomEnemies) != 0u) {
        shuffle_enemies(prg, random_for(code, 1u));
    }
    if ((code & kRandomStages) != 0u) {
        shuffle_stages(prg, random_for(code, 2u));
    }
    if ((code & kRandomBosses) != 0u) {
        shuffle_bosses(prg, random_for(code, 3u));
    }
    if ((code & kRandomMusic) != 0u) {
        shuffle_music(prg, random_for(code, 4u));
    }
}

ColorSwap random_colors(std::uint32_t code, std::uint16_t stage) {
    ColorSwap result;
    if ((code & kRandomColors) != 0u) {
        constexpr std::size_t kSteps = 12u;
        Random random = random_for(code, 5u + 64u * stage);
        result.background = static_cast<int>(random.below(kSteps));
        result.sprites = static_cast<int>(random.below(kSteps));
    }
    return result;
}

std::uint32_t random_music_seed(std::uint32_t code) {
    return (code & kRandomMusic) == 0u ? 0u : random_for(code, 6u).next() | 1u;
}

void write_boss_rush(PrgRom& prg) {
    std::uint16_t end = 0;
    const std::vector<std::uint8_t> script = rush_script(end);
    std::copy(script.begin(), script.end(),
              prg.begin() + static_cast<std::ptrdiff_t>(script_offset(game::kFirstStageScript)));
}

int rush_fight(const Machine& machine) {
    const int at = machine.ram[game::kScriptPtr] + machine.ram[game::kScriptPtr + 1u] * 0x100;
    if (at < game::kFightScriptStart || at >= game::kFightScriptEnd) {
        return 0;
    }
    int fight = 0;
    int start = 0;
    for (std::size_t i = 0; i < std::size(game::kFightScripts); ++i) {
        if (game::kFightScripts[i] <= at && game::kFightScripts[i] > start) {
            start = game::kFightScripts[i];
            fight = static_cast<int>(i) + 1;
        }
    }
    return fight;
}

bool rush_is_over(const Machine& machine) {
    static const std::uint16_t end = [] {
        std::uint16_t address = 0;
        (void)rush_script(address);
        return address;
    }();
    const int at = machine.ram[game::kScriptPtr] + machine.ram[game::kScriptPtr + 1u] * 0x100;
    return at >= end && at < end + 5;
}

} // namespace recca::platform
