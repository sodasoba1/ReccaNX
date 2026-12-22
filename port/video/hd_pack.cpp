#include "video/hd_pack.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>

namespace recca {

namespace {

bool parse_hex(const std::string& text, unsigned max_value, unsigned& value) {
    if (text.empty()) {
        return false;
    }
    unsigned result = 0;
    for (char c : text) {
        unsigned digit = 0;
        if (c >= '0' && c <= '9') {
            digit = static_cast<unsigned>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            digit = static_cast<unsigned>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            digit = static_cast<unsigned>(c - 'A' + 10);
        } else {
            return false;
        }
        result = result * 16u + digit;
        if (result > max_value) {
            return false;
        }
    }
    value = result;
    return true;
}

bool safe_relative_path(const std::string& path) {
    if (path.empty()) {
        return false;
    }
    const std::filesystem::path relative(path);
    if (relative.is_absolute()) {
        return false;
    }
    for (const auto& part : relative) {
        if (part == "..") {
            return false;
        }
    }
    return true;
}

void set_error(std::string* error, const std::string& text) {
    if (error != nullptr) {
        *error = text;
    }
}

} // namespace

const Image* HdPack::find(HdTileKind kind, unsigned page, unsigned tile,
                          unsigned palette) const {
    const auto it = tiles.find(HdTileKey{kind, page & 0x7Fu, tile & 0x3Fu, palette & 0x03u});
    return it == tiles.end() ? nullptr : &it->second;
}

bool load_hd_pack(const std::string& directory, HdPack& pack, std::string* error) {
    HdPack loaded;
    loaded.directory = directory;
    const std::filesystem::path root(directory);
    const std::filesystem::path manifest_path = root / "hires.txt";
    std::ifstream manifest(manifest_path);
    if (!manifest) {
        set_error(error, "cannot open " + manifest_path.string());
        return false;
    }
    int expected_size = 0;
    unsigned line_number = 0;
    std::string line;
    while (std::getline(manifest, line)) {
        ++line_number;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const std::size_t first = line.find_first_not_of(" \t");
        if (first == std::string::npos || line[first] == '#') {
            continue;
        }
        const std::size_t equals = line.find('=', first);
        if (equals == std::string::npos) {
            set_error(error, manifest_path.string() + ":" + std::to_string(line_number)
                           + ": expected <key>=<png>");
            return false;
        }
        const std::string key = line.substr(first, equals - first);
        const std::size_t path_start = line.find_first_not_of(" \t", equals + 1u);
        if (path_start == std::string::npos) {
            set_error(error, manifest_path.string() + ":" + std::to_string(line_number)
                           + ": missing image path");
            return false;
        }
        std::string relative = line.substr(path_start);
        while (!relative.empty() && (relative.back() == ' ' || relative.back() == '\t')) {
            relative.pop_back();
        }
        const std::size_t colon1 = key.find(':');
        const std::size_t colon2 = colon1 == std::string::npos ? std::string::npos
            : key.find(':', colon1 + 1u);
        const std::size_t colon3 = colon2 == std::string::npos ? std::string::npos
            : key.find(':', colon2 + 1u);
        if (colon1 == std::string::npos || colon2 == std::string::npos
            || colon3 == std::string::npos || key.find(':', colon3 + 1u) != std::string::npos) {
            set_error(error, manifest_path.string() + ":" + std::to_string(line_number)
                           + ": bad tile key");
            return false;
        }
        HdTileKey tile_key;
        const std::string kind = key.substr(0, colon1);
        if (kind == "bg") {
            tile_key.kind = HdTileKind::kBackground;
        } else if (kind == "spr") {
            tile_key.kind = HdTileKind::kSprite;
        } else {
            set_error(error, manifest_path.string() + ":" + std::to_string(line_number)
                           + ": kind must be bg or spr");
            return false;
        }
        if (!parse_hex(key.substr(colon1 + 1u, colon2 - colon1 - 1u), 127u, tile_key.page)
            || !parse_hex(key.substr(colon2 + 1u, colon3 - colon2 - 1u), 63u, tile_key.tile)
            || !parse_hex(key.substr(colon3 + 1u), 3u, tile_key.palette)) {
            set_error(error, manifest_path.string() + ":" + std::to_string(line_number)
                           + ": tile key value is out of range");
            return false;
        }
        if (!safe_relative_path(relative)) {
            set_error(error, manifest_path.string() + ":" + std::to_string(line_number)
                           + ": image path must be relative and inside the pack");
            return false;
        }
        if (loaded.tiles.find(tile_key) != loaded.tiles.end()) {
            set_error(error, manifest_path.string() + ":" + std::to_string(line_number)
                           + ": duplicate tile key");
            return false;
        }
        Image image;
        std::string image_error;
        const std::filesystem::path image_path = root / relative;
        if (!load_png(image_path.string(), image, &image_error)) {
            set_error(error, manifest_path.string() + ":" + std::to_string(line_number)
                           + ": " + image_error);
            return false;
        }
        if (image.width % 8 != 0 || image.height % 8 != 0
            || image.width / 8 != image.height / 8) {
            set_error(error, manifest_path.string() + ":" + std::to_string(line_number)
                           + ": replacement image must be a square multiple of 8 pixels");
            return false;
        }
        const int scale = image.width / 8;
        if (scale < 1 || scale > 16) {
            set_error(error, manifest_path.string() + ":" + std::to_string(line_number)
                           + ": replacement image scale is out of range");
            return false;
        }
        if (expected_size == 0) {
            expected_size = image.width;
            loaded.scale = scale;
        } else if (image.width != expected_size) {
            set_error(error, manifest_path.string() + ":" + std::to_string(line_number)
                           + ": replacement images must all use the same size");
            return false;
        }
        loaded.tiles.emplace(tile_key, std::move(image));
    }
    if (loaded.tiles.empty()) {
        set_error(error, manifest_path.string() + ": pack has no tile replacements");
        return false;
    }
    pack = std::move(loaded);
    return true;
}

} // namespace recca
