#include "runtime/route.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <utility>

namespace recca {
namespace {

const char* const kButtons[8] = {
    "A", "B", "SELECT", "START", "UP", "DOWN", "LEFT", "RIGHT"};

std::string trim(const std::string& text) {
    const std::size_t begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        return std::string();
    }
    const std::size_t end = text.find_last_not_of(" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

std::string upper(std::string text) {
    for (char& c : text) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return text;
}

} // namespace

bool load_route(const std::string& path, std::vector<RouteEntry>& ranges,
                std::string& error) {
    ranges.clear();
    std::ifstream input(path);
    if (!input) {
        error = "cannot read route " + path;
        return false;
    }
    std::vector<std::pair<long long, std::uint8_t>> entries;
    std::string line;
    while (std::getline(input, line)) {
        const std::size_t comment = line.find('#');
        if (comment != std::string::npos) {
            line.erase(comment);
        }
        line = trim(line);
        if (line.empty()) {
            continue;
        }
        const std::size_t space = line.find(' ');
        const std::string frame_text = space == std::string::npos
            ? line : line.substr(0, space);
        const std::string buttons = space == std::string::npos
            ? std::string() : trim(line.substr(space + 1));
        const long long frame = std::strtoll(frame_text.c_str(), nullptr, 10);
        std::uint8_t mask = 0;
        std::size_t pos = 0;
        while (pos <= buttons.size()) {
            const std::size_t plus = buttons.find('+', pos);
            const std::string raw = trim(buttons.substr(
                pos, plus == std::string::npos ? std::string::npos : plus - pos));
            const std::string name = upper(raw);
            if (!name.empty() && name != "-") {
                bool found = false;
                for (unsigned bit = 0; bit < 8u; ++bit) {
                    if (name == kButtons[bit]) {
                        mask = static_cast<std::uint8_t>(mask | (1u << bit));
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    error = "unknown button " + name;
                    return false;
                }
            }
            if (plus == std::string::npos) {
                break;
            }
            pos = plus + 1;
        }
        entries.emplace_back(frame, mask);
    }
    std::sort(entries.begin(), entries.end());
    ranges.reserve(entries.size());
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const long long to = i + 1 < entries.size()
            ? entries[i + 1].first - 1 : 1000000000LL;
        ranges.push_back(RouteEntry{entries[i].first, to, entries[i].second});
    }
    return true;
}

RouteInput::RouteInput(std::vector<RouteEntry> entries)
    : entries_(std::move(entries)) {}

std::uint8_t RouteInput::operator()(std::uint32_t frame) const {
    const long long f = static_cast<long long>(frame);
    for (const RouteEntry& entry : entries_) {
        if (entry.from <= f && f <= entry.to) {
            return entry.mask;
        }
    }
    return 0;
}

} // namespace recca
