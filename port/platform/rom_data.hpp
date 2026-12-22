#ifndef RECCA_PLATFORM_ROM_DATA_HPP
#define RECCA_PLATFORM_ROM_DATA_HPP

#include "platform/rom.hpp"

#include <string>

namespace recca::platform {

// First-run extraction of the user's own ROM into a folder on their device:
//   prg.bin        128 KiB PRG
//   chr.bin        128 KiB CHR
//   chr_sheet.png  editable sprite sheet (video/chr_sheet.hpp format)
// Later runs start from prg.bin and chr.bin.  Nothing here is ever part of
// the repository or of a built program.
constexpr const char* kReccaPrgSha256 =
    "963193b9afa4b20550bf51a499999efe0ae17029b8b2897a52fab29c8566c605";
constexpr const char* kReccaChrSha256 =
    "d37c3a1fc728e60db0c39db1a5385e9cbf469976cab5eeab713239afbc3c19fb";

// Join a directory and a file name with exactly one '/'.
std::string join_path(const std::string& directory, const std::string& name);

bool file_exists(const std::string& path);

std::string chr_sheet_path(const std::string& directory);

// Load prg.bin and chr.bin and verify both hashes.  Missing, truncated or
// changed files return false; out is only written on success.
bool load_extracted_rom(const std::string& directory, RomImage& out,
                        std::string* detail = nullptr);

// Write prg.bin and chr.bin, and chr_sheet.png unless it already exists (it
// may hold the user's edits).
bool extract_rom_data(const std::string& directory, const RomImage& image,
                      std::string* detail = nullptr);

// Return preferred_path when it exists; otherwise the first .nes file in
// directory that is the supported dump.  Empty when there is none.
std::string find_rom(const std::string& preferred_path, const std::string& directory);

} // namespace recca::platform

#endif // RECCA_PLATFORM_ROM_DATA_HPP
