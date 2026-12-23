#include "platform/rom.hpp"

#include "platform/sha256.hpp"
#include "runtime/game_info.hpp"

#include <cstring>
#include <fstream>
#include <iterator>

namespace recca::platform {
namespace {

void set_detail(std::string* detail, std::string text) {
    if (detail != nullptr) {
        *detail = std::move(text);
    }
}

} // namespace

const char* rom_error_text(RomLoadError error) {
    switch (error) {
    case RomLoadError::kNone:
        return "ok";
    case RomLoadError::kCannotOpen:
        return "cannot open ROM file";
    case RomLoadError::kNotInes:
        return "not an iNES file";
    case RomLoadError::kUnsupportedMapper:
        return "unsupported mapper (expects MMC3 / mapper 4)";
    case RomLoadError::kUnexpectedSize:
        return "unexpected PRG or CHR size (expects 128 KiB PRG and 128 KiB CHR)";
    case RomLoadError::kHashMismatch:
        return "SHA-256 does not match the supported Recca dump";
    }
    return "unknown ROM error";
}

RomLoadError extract_rom(const std::vector<u8>& bytes, RomImage& out,
                         std::string* detail) {
    if (bytes.size() < 16u || std::memcmp(bytes.data(), "NES\x1a", 4u) != 0) {
        set_detail(detail, "missing iNES header");
        return RomLoadError::kNotInes;
    }
    const u8 flags6 = bytes[6];
    const u8 flags7 = bytes[7];
    const unsigned mapper = static_cast<unsigned>((flags6 >> 4u) & 0x0Fu)
        | static_cast<unsigned>(flags7 & 0xF0u);
    if (mapper != 4u) {
        set_detail(detail, "iNES mapper " + std::to_string(mapper) + " (expects 4)");
        return RomLoadError::kUnsupportedMapper;
    }

    unsigned prg_banks = bytes[4];
    unsigned chr_banks = bytes[5];
    if ((flags7 & 0x0Cu) == 0x08u) { // NES 2.0 header: 12-bit bank counts
        prg_banks |= static_cast<unsigned>(bytes[9] & 0x0Fu) << 8u;
        chr_banks |= static_cast<unsigned>((bytes[9] >> 4u) & 0x0Fu) << 8u;
    }
    if (prg_banks != 8u || chr_banks != 16u) {
        set_detail(detail, "PRG banks " + std::to_string(prg_banks)
            + ", CHR banks " + std::to_string(chr_banks)
            + " (expects 8 x 16 KiB PRG, 16 x 8 KiB CHR)");
        return RomLoadError::kUnexpectedSize;
    }

    const std::size_t header = 16u + ((flags6 & 0x04u) != 0u ? 512u : 0u);
    const std::size_t expected = header + kRomPrgSize + kRomChrSize;
    if (bytes.size() != expected) {
        set_detail(detail, "file has " + std::to_string(bytes.size())
            + " bytes (expects " + std::to_string(expected) + ")");
        return RomLoadError::kUnexpectedSize;
    }

    std::memcpy(out.prg.data(), bytes.data() + header, kRomPrgSize);
    std::memcpy(out.chr.data(), bytes.data() + header + kRomPrgSize, kRomChrSize);
    return RomLoadError::kNone;
}

bool is_supported(const RomImage& image, std::string* detail) {
    std::vector<u8> content(image.prg.begin(), image.prg.end());
    content.insert(content.end(), image.chr.begin(), image.chr.end());
    const std::string actual = hex_digest(sha256(content));
    if (actual == game_info().content_hash) {
        return true;
    }
    set_detail(detail, "SHA-256 of the contents " + actual + " (expects "
                           + game_info().content_hash + ")");
    return false;
}

RomLoadError parse_rom(const std::vector<u8>& bytes, RomImage& out,
                       std::string* detail) {
    if (bytes.size() < 16u || std::memcmp(bytes.data(), "NES\x1a", 4u) != 0) {
        set_detail(detail, "missing iNES header");
        return RomLoadError::kNotInes;
    }
    const RomLoadError error = extract_rom(bytes, out, detail);
    if (error != RomLoadError::kNone) {
        return error;
    }
    return is_supported(out, detail) ? RomLoadError::kNone : RomLoadError::kHashMismatch;
}

RomLoadError load_rom(const std::string& path, RomImage& out,
                      std::string* detail) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        set_detail(detail, "cannot open " + path);
        return RomLoadError::kCannotOpen;
    }
    const std::vector<u8> bytes((std::istreambuf_iterator<char>(input)),
                                std::istreambuf_iterator<char>());
    if (!input.eof() && input.fail()) {
        set_detail(detail, "cannot read " + path);
        return RomLoadError::kCannotOpen;
    }
    return parse_rom(bytes, out, detail);
}

} // namespace recca::platform
