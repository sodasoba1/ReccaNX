#include "platform/records.hpp"

#include "platform/random_game.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace recca::platform {
namespace {

std::string rush_key(const BootOptions& options) {
    return std::to_string(options.weapon) + "."
        + std::to_string(options.weapon == 0 ? 0 : options.weapon_level) + "."
        + std::to_string(options.option);
}

} // namespace

void Records::read(const std::string& text) {
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        std::istringstream words(line);
        std::string kind;
        std::string key;
        std::uint32_t value = 0;
        std::uint32_t code = 0;
        if (!(words >> kind >> key >> value) || value == 0u) {
            continue;
        }
        if (kind == "rush") {
            times_[key] = value;
        } else if (kind == "random" && read_random_code(key, code)) {
            scores_[code] = {value, next_age_++};
        }
    }
}

std::string Records::text() const {
    std::string result;
    for (const auto& [key, frames] : times_) {
        result += "rush " + key + " " + std::to_string(frames) + "\n";
    }
    std::vector<std::pair<std::uint32_t, std::uint32_t>> by_age; // age, code
    for (const auto& [code, score] : scores_) {
        by_age.emplace_back(score.age, code);
    }
    std::sort(by_age.begin(), by_age.end());
    for (const auto& [age, code] : by_age) {
        result += "random " + random_code_text(code) + " " + std::to_string(scores_.at(code).score) + "\n";
    }
    return result;
}

std::uint32_t Records::rush_time(const BootOptions& options) const {
    const auto found = times_.find(rush_key(options));
    return found == times_.end() ? 0u : found->second;
}

bool Records::add_rush_time(const BootOptions& options, std::uint32_t frames) {
    std::uint32_t& best = times_[rush_key(options)];
    if (best != 0u && best <= frames) {
        return false;
    }
    best = frames;
    return true;
}

std::uint32_t Records::random_score(std::uint32_t code) const {
    const auto found = scores_.find(code);
    return found == scores_.end() ? 0u : found->second.score;
}

bool Records::add_random_score(std::uint32_t code, std::uint32_t score) {
    if (score <= random_score(code)) {
        return false;
    }
    scores_[code] = {score, next_age_++};
    if (scores_.size() > kMost) {
        scores_.erase(std::min_element(scores_.begin(), scores_.end(), [](const auto& one, const auto& two) {
            return one.second.age < two.second.age;
        }));
    }
    return true;
}

std::uint32_t current_score(const Machine& machine) {
    constexpr std::size_t kScore = 0x0078u; // seven digits as tiles, the lowest first
    constexpr int kDigits = 7;
    std::uint32_t score = 0;
    for (int digit = kDigits - 1; digit >= 0; --digit) {
        score = score * 10u + (machine.ram[kScore + static_cast<std::size_t>(digit)] & 0x0Fu) % 10u;
    }
    return score;
}

bool read_text_file(const std::string& path, std::string& text) {
    std::FILE* const file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return false;
    }
    text.clear();
    std::array<char, 1024> block{};
    std::size_t count = 0;
    while ((count = std::fread(block.data(), 1, block.size(), file)) > 0u) {
        text.append(block.data(), count);
    }
    std::fclose(file);
    return true;
}

bool write_text_file(const std::string& path, const std::string& text) {
    std::FILE* const file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) {
        return false;
    }
    const bool written = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    return std::fclose(file) == 0 && written;
}

} // namespace recca::platform
