#ifndef RECCA_PLATFORM_RANDOM_GAME_HPP
#define RECCA_PLATFORM_RANDOM_GAME_HPP

#include "platform/boot.hpp"
#include "video/palette.hpp"

#include <cstdint>
#include <string>

namespace recca::platform {

// The random game changes the stage script in the machine's copy of the program.  All of it
// follows from one number, so the same number is the same game on every console.  The number
// is 25 random bits, and one bit for each thing that is shuffled.
enum RandomPart : std::uint32_t {
    kRandomEnemies = 1u << 25u, // each wave has other enemies from the same side
    kRandomStages = 1u << 26u,  // stages 1 to 3 and areas 1 to 6 in another order
    kRandomBosses = 1u << 27u,
    kRandomMusic = 1u << 28u,
    kRandomColors = 1u << 29u,
};
constexpr std::uint32_t kRandomParts = kRandomEnemies | kRandomStages | kRandomBosses
    | kRandomMusic | kRandomColors;
constexpr std::uint32_t kRandomBits = (1u << 25u) - 1u;

// "K7Q-X2M": without letters that look like digits.
std::string random_code_text(std::uint32_t code);
// Accepts lower case, any spaces and dashes, and O, I and L for the digits.
bool read_random_code(const std::string& text, std::uint32_t& code);
// parts: RandomPart bits.
std::uint32_t new_random_code(std::uint32_t parts);
// The game of a day is the same for everybody.
std::uint32_t daily_code(int year, int month, int day);
std::uint32_t code_of_today();

// prg must be the unedited program of the original game.
void shuffle_game(PrgRom& prg, std::uint32_t code);
// Other colors in each stage.  stage: the address of its script.
ColorSwap random_colors(std::uint32_t code, std::uint16_t stage = 0);
// For the choice among the player's own music files; 0 if the code leaves the music alone.
std::uint32_t random_music_seed(std::uint32_t code);

// Put a script with all bosses in place of stage 1.
void write_boss_rush(PrgRom& prg);
// 1..kBossCount during a fight, 0 between two of them.
int rush_fight(const Machine& machine);
bool rush_is_over(const Machine& machine);

} // namespace recca::platform

#endif // RECCA_PLATFORM_RANDOM_GAME_HPP
