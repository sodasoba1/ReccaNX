#include "platform/rom_data.hpp"

#include "platform/file_picker.hpp"
#include "platform/sha256.hpp"
#include "video/chr_sheet.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <system_error>
#include <vector>

namespace recca::platform {
namespace {

// iNES header plus an optional 512-byte trainer.
constexpr std::uintmax_t kMinRomFile = 16u + kRomPrgSize + kRomChrSize;
constexpr std::uintmax_t kMaxRomFile = kMinRomFile + 512u;

void set_detail(std::string* detail, const std::string& text) {
    if (detail != nullptr) {
        *detail = text;
    }
}

bool read_exact(const std::string& path, std::size_t size, std::vector<u8>& out) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return false;
    }
    out.assign(size, 0u);
    const bool complete = std::fread(out.data(), 1, size, file) == size
        && std::fgetc(file) == EOF;
    std::fclose(file);
    return complete;
}

bool write_file(const std::string& path, const u8* data, std::size_t size) {
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) {
        return false;
    }
    const bool written = std::fwrite(data, 1, size, file) == size;
    return std::fclose(file) == 0 && written;
}

} // namespace

std::string join_path(const std::string& directory, const std::string& name) {
    if (directory.empty() || directory.back() == '/') {
        return directory + name;
    }
    return directory + "/" + name;
}

bool file_exists(const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return false;
    }
    std::fclose(file);
    return true;
}

std::string chr_sheet_path(const std::string& directory) {
    return join_path(directory, "chr_sheet.png");
}

bool load_extracted_rom(const std::string& directory, RomImage& out,
                        std::string* detail) {
    std::vector<u8> prg;
    std::vector<u8> chr;
    if (!read_exact(join_path(directory, "prg.bin"), kRomPrgSize, prg)
        || !read_exact(join_path(directory, "chr.bin"), kRomChrSize, chr)) {
        set_detail(detail, "prg.bin or chr.bin is missing or has the wrong size");
        return false;
    }
    if (hex_digest(sha256(prg)) != kReccaPrgSha256
        || hex_digest(sha256(chr)) != kReccaChrSha256) {
        set_detail(detail, "prg.bin or chr.bin does not match the supported dump");
        return false;
    }
    std::copy(prg.begin(), prg.end(), out.prg.begin());
    std::copy(chr.begin(), chr.end(), out.chr.begin());
    return true;
}

bool extract_rom_data(const std::string& directory, const RomImage& image,
                      std::string* detail) {
    std::error_code code;
    // One level only: create_directories() would also probe "sdmc:", which is
    // not a path on Switch.  The writes below decide whether it is usable.
    std::filesystem::create_directory(directory, code);
    if (!write_file(join_path(directory, "prg.bin"), image.prg.data(), image.prg.size())
        || !write_file(join_path(directory, "chr.bin"), image.chr.data(),
                       image.chr.size())) {
        set_detail(detail, "cannot write to " + directory
            + (code ? ": " + code.message() : std::string()));
        return false;
    }
    const std::string sheet = chr_sheet_path(directory);
    if (file_exists(sheet)) {
        return true;
    }
    // Write under a temporary name so that an interrupted first run does not
    // leave a broken sheet that later runs would keep.
    const std::string partial = sheet + ".tmp";
    std::string error;
    if (!export_chr_sheet_file(partial, image.chr, &error)) {
        std::remove(partial.c_str());
        set_detail(detail, error);
        return false;
    }
    if (std::rename(partial.c_str(), sheet.c_str()) != 0) {
        std::remove(partial.c_str());
        set_detail(detail, "cannot create " + sheet);
        return false;
    }
    return true;
}

std::string find_rom(const std::string& preferred_path, const std::string& directory) {
    if (!preferred_path.empty() && file_exists(preferred_path)) {
        return preferred_path;
    }
    std::vector<BrowserEntry> entries;
    if (directory.empty() || !list_directory(directory, ".nes", entries)) {
        return std::string();
    }
    const auto image = std::make_unique<RomImage>();
    for (const BrowserEntry& item : entries) {
        if (item.directory) {
            continue;
        }
        const std::string path = join_path(directory, item.name);
        std::error_code code;
        const std::uintmax_t size = std::filesystem::file_size(path, code);
        if (code || size < kMinRomFile || size > kMaxRomFile) {
            continue;
        }
        if (load_rom(path, *image) == RomLoadError::kNone) {
            return path;
        }
    }
    return std::string();
}

} // namespace recca::platform
