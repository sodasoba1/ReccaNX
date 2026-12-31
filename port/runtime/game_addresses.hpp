// Written by tools/export_port.py of the disassembly.  Do not edit.
// Numbers in the game's program, by the names that the disassembly uses.
#ifndef RECCA_RUNTIME_GAME_ADDRESSES_HPP
#define RECCA_RUNTIME_GAME_ADDRESSES_HPP

#include <cstddef>
#include <cstdint>

namespace recca::game {

// Work RAM.
constexpr std::size_t kSndRequestMusic = 0x0000u;
constexpr std::size_t kSndRequestSfx = 0x0001u;
constexpr std::size_t kGameFrame = 0x0053u;
constexpr std::size_t kPaused = 0x0054u;
constexpr std::size_t kStageScroll = 0x0061u;
constexpr std::size_t kScriptPtr = 0x006Fu;
constexpr std::size_t kScriptRunning = 0x0071u;
constexpr std::size_t kScriptWait = 0x0074u;
constexpr std::size_t kGameActive = 0x0085u;
constexpr std::size_t kMainWeapon = 0x0089u;
constexpr std::size_t kMainWeaponLevel = 0x008Au;
constexpr std::size_t kOptionType = 0x008Bu;
constexpr std::size_t kCharge = 0x008Eu;
constexpr std::size_t kShipFlags = 0x0098u;
constexpr std::size_t kShipTimer = 0x01A6u;
constexpr std::size_t kShipType = 0x009Cu;
constexpr std::size_t kShipX = 0x019Eu;
constexpr std::size_t kShipY = 0x01A2u;
constexpr std::size_t kShotFlags = 0x00A0u;
constexpr std::size_t kShotType = 0x03B1u;
constexpr std::size_t kShotX = 0x03E1u;
constexpr std::size_t kShotY = 0x0421u;
constexpr std::size_t kEnemyFlags = 0x00B0u;
constexpr std::size_t kEnemyType = 0x0471u;
constexpr std::size_t kEnemyX = 0x04D1u;
constexpr std::size_t kEnemyY = 0x0551u;
constexpr std::size_t kEnemyHp = 0x05D1u;
constexpr std::size_t kEnemyState = 0x0651u;
constexpr std::size_t kEnemyVx = 0x0511u;
constexpr std::size_t kEnemyAngle = 0x0631u;
constexpr std::size_t kEnemyFrame = 0x0491u;
constexpr std::size_t kBulletFlags = 0x0671u;
constexpr std::size_t kBulletType = 0x0691u;
constexpr std::size_t kBulletX = 0x0771u;
constexpr std::size_t kBulletY = 0x06F1u;
constexpr std::size_t kStartStage = 0x01B5u;
constexpr std::size_t kLives = 0x0086u;
constexpr std::size_t kDemoState = 0x07FEu;

// The fights of the boss practice; GameInfo has the places of their scripts.
struct Fight {
    int stage;
    std::uint8_t enemy;
    const char* name;
    const char* place;
};
constexpr Fight kFights[] = {
    {1, 0x62u, "ARMS", "FROM STAGE 1, FIRST BOSS"},
    {1, 0x60u, "GUNSHIP", "FROM STAGE 1, SECOND BOSS"},
    {2, 0x63u, "LASER WHIP", "FROM STAGE 2"},
    {3, 0x2Au, "CLUSTER BOMBER", "FROM STAGE 3, FIRST BOSS"},
    {3, 0x66u, "TURRETS", "FROM STAGE 3, SECOND BOSS"},
    {4, 0x61u, "HATCH", "FROM STAGE 4, SECOND BOSS"},
    {4, 0x64u, "CANNON", "FROM STAGE 4, FIFTH BOSS"},
    {4, 0x65u, "WARPER", "FROM STAGE 4, SIXTH BOSS"},
    {4, 0x67u, "BEAMS", "FROM STAGE 4, EIGHTH BOSS"},
    {4, 0x69u, "RAMMER", "FROM STAGE 4, NINTH BOSS"},
    {4, 0x68u, "TENTACLES", "FROM STAGE 4, TENTH BOSS"},
    {11, 0x27u, "FINAL BOSS", "FROM AREA 7, THE END OF THE GAME"},
};

// Numbers of sound effects, without their priority.
constexpr std::uint8_t kSfxCursor = 0x15u;
constexpr std::uint8_t kSfxStart = 0x16u;
constexpr std::uint8_t kSfxVulcan = 0x17u;
constexpr std::uint8_t kSfxLaser = 0x18u;
constexpr std::uint8_t kSfxHoming = 0x19u;
constexpr std::uint8_t kSfxBeam = 0x1Au;
constexpr std::uint8_t kSfxFiveWay = 0x1Bu;
constexpr std::uint8_t kSfxExplosionSmall = 0x20u;
constexpr std::uint8_t kSfxWreckSmall = 0x21u;
constexpr std::uint8_t kSfxBossBeam = 0x22u;
constexpr std::uint8_t kSfxExplosionBig = 0x23u;
constexpr std::uint8_t kSfxSpeed = 0x16u;
constexpr std::uint8_t kSfxBomb = 0x1Cu;
constexpr std::uint8_t kSfxItemPoints = 0x1Eu;
constexpr std::uint8_t kSfxItemWeapon = 0x1Fu;
constexpr std::uint8_t kSfxOneUp = 0x25u;
constexpr std::uint8_t kSfxPause = 0x13u;
constexpr std::uint8_t kSfxShipLost = 0x1Du;

} // namespace recca::game

#endif // RECCA_RUNTIME_GAME_ADDRESSES_HPP
