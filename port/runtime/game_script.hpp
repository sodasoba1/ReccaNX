// Written from the disassembly's docs/SCRIPT.md and labels.  The stage script of the original
// game: how long its commands are, and what the random game and the boss rush change.
#ifndef RECCA_RUNTIME_GAME_SCRIPT_HPP
#define RECCA_RUNTIME_GAME_SCRIPT_HPP

#include <cstddef>
#include <cstdint>

namespace recca::game {

// Bytes of each command with its operands.
constexpr std::uint8_t kCommandLength[128] = {
    3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3,
    3, 4, 3, 3, 3, 3, 3, 1, 3, 3, 3, 3, 3, 3, 4, 3,
    3, 3, 3, 3, 3, 3, 3, 1, 3, 3, 1, 3, 3, 3, 3, 3,
    1, 3, 3, 3, 3, 3, 3, 1, 3, 1, 1, 3, 3, 3, 3, 1,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 1, 2, 1, 2, 1, 2, 2, 4, 4, 4, 4, 1, 1, 1, 2,
    2, 1, 1, 5, 2, 1, 2, 2, 3, 1, 3, 2, 2, 2, 2, 1,
};

constexpr std::uint8_t kCommandShowText = 0x7Du;
constexpr std::uint8_t kCommandWait = 0x67u;
constexpr std::uint8_t kCommandCall = 0x78u;
constexpr std::uint8_t kCommandJump = 0x7Au;
constexpr std::uint8_t kCommandLoadMap = 0x7Cu;
constexpr std::uint8_t kCommandPlayMusic = 0x7Eu;
constexpr std::uint8_t kCommandStatusBarOn = 0x60u;
constexpr std::uint8_t kCommandScrollSpeed = 0x62u;
constexpr std::uint8_t kCommandFadeIn = 0x77u;
constexpr std::uint8_t kCommandSolidBackground = 0x74u;
constexpr std::uint8_t kCommandKillAll = 0x64u;
constexpr std::uint8_t kCommandSpeedMask = 0x6Fu;
constexpr std::uint8_t kCommandPulsePalette = 0x7Bu;

// The script without the fights, and the fights.
constexpr std::uint16_t kScriptStart = 0x97C8u;
constexpr std::uint16_t kScriptEnd = 0xBFD6u;
constexpr std::uint16_t kFightScriptStart = 0xFC87u;
constexpr std::uint16_t kFightScriptEnd = 0xFE54u;

// Subroutines of the script, one for each fight in the order of kFights.
constexpr std::uint16_t kFightScripts[] = {
    0xFD10u, // Boss1Arms
    0xFCC8u, // Boss2Gunship
    0xFD38u, // Boss3LaserWhip
    0xFCA8u, // Boss4Form1ClusterBomber
    0xFDA6u, // Boss4Form2Turrets
    0xFCEDu, // MiniBoss5Hatch
    0xFD5Cu, // MiniBoss6Cannon
    0xFD80u, // MiniBoss7Warper
    0xFDC9u, // MiniBoss8Beams
    0xFE12u, // MiniBoss9Rammer
    0xFDEEu, // MiniBoss10Tentacles
    0xFC87u, // FinalBoss
};
constexpr std::uint16_t kFirstStageScript = 0x982Eu;
constexpr std::uint16_t kInterlude = 0xA974u; // a map and music between two fights

// The commands that call the stages, without the last one of each quest.  The first stage has
// two halves.
constexpr std::uint16_t kStageCalls[] = {
    0x97FAu, 0x97FDu, 0x9800u, 0x9803u, // stages 1 to 3
    0x980Cu, 0x980Fu, 0x9812u, 0x9815u, 0x9818u, 0x981Bu, // areas 1 to 6
};

// Commands that make enemies which can take each other's place: they come from the same side
// and are about as strong.  Few of the heavy ones may be on the screen at the same time.
struct EnemyGroup {
    bool heavy;
    std::uint8_t count;
    std::uint8_t commands[20];
};
constexpr EnemyGroup kEnemyGroups[] = {
    {false, 19, {0x01u, 0x02u, 0x05u, 0x06u, 0x09u, 0x0Du, 0x1Fu, 0x20u, 0x21u, 0x22u, 0x23u, 0x25u, 0x32u, 0x33u, 0x34u, 0x38u, 0x3Bu, 0x3Cu, 0x3Du}}, // top, light
    {true, 8, {0x07u, 0x15u, 0x16u, 0x19u, 0x1Au, 0x1Bu, 0x1Cu, 0x1Du}}, // top, heavy
    {true, 3, {0x08u, 0x2Fu, 0x31u}}, // top, big
    {false, 4, {0x0Bu, 0x0Eu, 0x12u, 0x2Du}}, // left, light
    {false, 4, {0x0Cu, 0x0Fu, 0x13u, 0x2Eu}}, // right, light
    {false, 2, {0x0Au, 0x14u}}, // bottom, light
};

} // namespace recca::game

#endif // RECCA_RUNTIME_GAME_SCRIPT_HPP
