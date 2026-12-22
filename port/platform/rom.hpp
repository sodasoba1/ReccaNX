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

// SHA-256 of the supported Recca dump.  The port reads the user's own file,
// verifies this hash and keeps only the PRG/CHR contents in memory; it never
// writes ROM data back to disk or into the repository.
constexpr const char* kReccaRomSha256 =
    "b4197f6d0bb517d5144bfe799e1c03c9ff07048b72884a4487821f1711a59d25";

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

// Verify the SHA-256 of the complete file, then extract PRG and CHR.
RomLoadError parse_rom(const std::vector<u8>& bytes, RomImage& out,
                       std::string* detail = nullptr);

// Read path from disk and parse it.  The file itself must be the user's own
// dump; on success the image holds a copy of its PRG and CHR banks.
RomLoadError load_rom(const std::string& path, RomImage& out,
                      std::string* detail = nullptr);

} // namespace recca::platform

#endif // RECCA_PLATFORM_ROM_HPP
