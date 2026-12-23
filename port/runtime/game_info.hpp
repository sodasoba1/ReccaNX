#ifndef RECCA_RUNTIME_GAME_INFO_HPP
#define RECCA_RUNTIME_GAME_INFO_HPP

#include "runtime/game_addresses.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace recca {

constexpr std::size_t kFightCount = sizeof(game::kFights) / sizeof(game::kFights[0]);

// A place in a stage from which one can practise.
struct StagePart {
    int stage = 1;            // as in the menu, from 1
    std::uint16_t script = 0; // the command that starts it
    std::uint8_t enemy = 0;   // the first one, a number in kEnemyNames
};

// Where things are in the program of the game.  A changed game has them at other places:
// the disassembly's tools/export_port.py writes them into addresses.txt, and the kit
// puts that text into the finished program.
struct GameInfo {
    std::string content_hash; // SHA-256 of the ROM without its header
    std::uint16_t wait_frame = 0;     // the loop that waits for the next frame
    std::uint16_t wait_frame_end = 0; // its last byte
    std::uint16_t intro_end = 0;
    std::uint16_t logo_screen = 0;
    // In the PRG: two rows of enemies in stage 1, and the sizes of all objects
    std::array<std::size_t, 2> formations{};
    std::array<std::size_t, 4> hitboxes{}; // enemies' width and height, then bullets'
    std::array<std::uint16_t, kFightCount> fights{}; // in the order of game::kFights
    std::vector<StagePart> parts;

    // False if something is missing or does not fit.
    bool read(const std::string& text);
};

const GameInfo& game_info();
// The game is the original, so the names below are right.
bool original_game();

// Names from the disassembly, by bank and address.
struct GameLabel {
    std::uint8_t bank;
    std::uint16_t address;
    const char* name;
};
extern const GameLabel kGameLabels[];
extern const std::size_t kGameLabelCount;
// The routine or script that this address is in, or nullptr.  Does not allocate, because
// the crash report uses it.
const GameLabel* find_label(unsigned bank, unsigned address);
// "Name+$12", or "$1234 in bank 5" without a name.
std::string place_name(unsigned bank, unsigned address);

struct ObjectName {
    std::uint8_t number;
    const char* name;
};
extern const ObjectName kEnemyNames[];
extern const std::size_t kEnemyNameCount;
const char* enemy_name(unsigned number); // "UNKNOWN" if there is none

extern const char kOriginalGameInfo[]; // as text

} // namespace recca

#endif // RECCA_RUNTIME_GAME_INFO_HPP
