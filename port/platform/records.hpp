#ifndef RECCA_PLATFORM_RECORDS_HPP
#define RECCA_PLATFORM_RECORDS_HPP

#include "platform/boot.hpp"
#include "runtime/machine.hpp"

#include <cstdint>
#include <map>
#include <string>

namespace recca::platform {

// The best results of what the original does not have: times of the boss rush for each choice
// of weapons, and scores of random games.
class Records {
public:
    void read(const std::string& text);
    std::string text() const;

    // 0 for none.  A better one returns true and is kept.
    std::uint32_t rush_time(const BootOptions& options) const; // frames
    bool add_rush_time(const BootOptions& options, std::uint32_t frames);
    std::uint32_t random_score(std::uint32_t code) const;
    bool add_random_score(std::uint32_t code, std::uint32_t score);

private:
    static constexpr std::size_t kMost = 200u; // random games
    std::map<std::string, std::uint32_t> times_;
    struct Score {
        std::uint32_t score = 0;
        std::uint32_t age = 0; // larger = newer
    };
    std::map<std::uint32_t, Score> scores_;
    std::uint32_t next_age_ = 1;
};

std::uint32_t current_score(const Machine& machine);

bool read_text_file(const std::string& path, std::string& text);
bool write_text_file(const std::string& path, const std::string& text);

} // namespace recca::platform

#endif // RECCA_PLATFORM_RECORDS_HPP
