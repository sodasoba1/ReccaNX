#include "runtime/game_info.hpp"

#include <algorithm>
#include <cstdio>
#include <sstream>

// The kit writes the text of another game here; empty = the original.  It must stay in the
// file as it is, so it is not constant and the compiler may not look into it.
constexpr std::size_t kTextSize = 0x4000u;
extern "C" {
extern volatile char recca_game_text[kTextSize];
volatile char recca_game_text[kTextSize] = "RECCA GAME TEXT";
}

namespace recca {
namespace {

std::string text_from_kit() {
    std::string text;
    for (std::size_t i = 0; i < kTextSize && recca_game_text[i] != '\0'; ++i) {
        text += recca_game_text[i];
    }
    return text;
}

GameInfo load_info() {
    GameInfo info;
    if (!info.read(text_from_kit())) {
        info = {};
        (void)info.read(kOriginalGameInfo);
    }
    return info;
}

template <typename Numbers>
bool take(std::istringstream& words, Numbers& numbers) {
    for (auto& number : numbers) {
        unsigned long value = 0;
        if (!(words >> value)) {
            return false;
        }
        number = static_cast<typename Numbers::value_type>(value);
    }
    return true;
}

} // namespace

bool GameInfo::read(const std::string& text) {
    std::istringstream lines(text);
    std::string line;
    int found = 0;
    while (std::getline(lines, line)) {
        std::istringstream words(line);
        std::string kind;
        std::string name;
        words >> kind;
        if (kind == "rom") {
            words >> content_hash;
            continue;
        }
        if (kind != "info") {
            continue;
        }
        words >> name >> std::hex;
        std::array<std::uint16_t, 2> loop{};
        std::array<std::uint16_t, 1> place{};
        std::array<unsigned, 3> part{};
        bool good = true;
        if (name == "wait_frame") {
            good = take(words, loop);
            wait_frame = loop[0];
            wait_frame_end = loop[1];
        } else if (name == "intro_end") {
            good = take(words, place);
            intro_end = place[0];
        } else if (name == "logo_screen") {
            good = take(words, place);
            logo_screen = place[0];
        } else if (name == "formations") {
            good = take(words, formations);
        } else if (name == "hitboxes") {
            good = take(words, hitboxes);
        } else if (name == "fights") {
            good = take(words, fights);
        } else if (name == "part") {
            good = take(words, part);
            parts.push_back({static_cast<int>(part[0]), static_cast<std::uint16_t>(part[1]),
                             static_cast<std::uint8_t>(part[2])});
            continue;
        } else {
            continue; // from a newer version
        }
        if (!good) {
            return false;
        }
        ++found;
    }
    constexpr int kNeeded = 6;
    constexpr std::size_t kProgram = 0x20000u;
    const auto inside = [](std::size_t place) { return place < kProgram - 0x80u; };
    return found == kNeeded && content_hash.size() == 64u
        && std::all_of(formations.begin(), formations.end(), inside)
        && std::all_of(hitboxes.begin(), hitboxes.end(), inside);
}

const GameInfo& game_info() {
    static const GameInfo info = load_info();
    return info;
}

bool original_game() {
    static const bool original = [] {
        GameInfo first;
        return first.read(kOriginalGameInfo) && first.content_hash == game_info().content_hash;
    }();
    return original;
}

const GameLabel* find_label(unsigned bank, unsigned address) {
    const GameLabel* const end = kGameLabels + kGameLabelCount;
    const GameLabel* const after = std::upper_bound(
        kGameLabels, end, address + bank * 0x10000u, [](unsigned wanted, const GameLabel& label) {
            return wanted < label.address + label.bank * 0x10000u;
        });
    if (after == kGameLabels || (after - 1)->bank != bank) {
        return nullptr;
    }
    return after - 1;
}

std::string place_name(unsigned bank, unsigned address) {
    char text[96];
    const GameLabel* const label = original_game() ? find_label(bank, address) : nullptr;
    if (label == nullptr) {
        std::snprintf(text, sizeof(text), "$%04X in bank %u", address, bank);
    } else {
        std::snprintf(text, sizeof(text), "%s+$%X", label->name, address - label->address);
    }
    return text;
}

const char* enemy_name(unsigned number) {
    const ObjectName* const end = kEnemyNames + kEnemyNameCount;
    const ObjectName* const found = std::find_if(kEnemyNames, end, [number](const ObjectName& name) {
        return name.number == number;
    });
    return found == end ? "UNKNOWN" : found->name;
}

} // namespace recca
