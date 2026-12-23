#ifndef RECCA_PLATFORM_ROM_HPP
#define RECCA_PLATFORM_ROM_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace recca::platform {

using u8 = std::uint8_t;

constexpr std::size_t kRomPrgSize = 0x20000;
constexpr std::size_t kRomChrSize = 0x20000;

// The port reads the user's own file, verifies the SHA-256 of its contents against
// game_info() and keeps only the PRG and CHR in memory.

struct RomImage {
    std::array<u8, kRomPrgSize> prg{};
    std::array<u8, kRomChrSize> chr{};
};

enum class RomLoadError {
    kNone = 0,
    kCannotOpen,
    kNotInes,
    kUnsupportedMapper,
    kUnexpectedSize,
    kHashMismatch,
};

const char* rom_error_text(RomLoadError error);

// Check the iNES header and extract 128 KiB PRG and 128 KiB CHR.  This does
// not check the hash; tests use it with synthetic images.
RomLoadError extract_rom(const std::vector<u8>& bytes, RomImage& out,
                         std::string* detail = nullptr);

// Whether these are the PRG and CHR of the game that this program was made for.
bool is_supported(const RomImage& image, std::string* detail = nullptr);

// Extract PRG and CHR and verify them.
RomLoadError parse_rom(const std::vector<u8>& bytes, RomImage& out,
                       std::string* detail = nullptr);

// Read path from disk and parse it.  The file itself must be the user's own
// dump; on success the image holds a copy of its PRG and CHR banks.
RomLoadError load_rom(const std::string& path, RomImage& out,
                      std::string* detail = nullptr);

} // namespace recca::platform

#endif // RECCA_PLATFORM_ROM_HPP
