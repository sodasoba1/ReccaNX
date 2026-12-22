#ifndef RECCA_RUNTIME_ROUTE_HPP
#define RECCA_RUNTIME_ROUTE_HPP

#include <cstdint>
#include <string>
#include <vector>

namespace recca {

// One controller-input interval from a routes/*.txt file.  Button bits use the
// NES shift order (A=0x01, B=0x02, SELECT=0x04, START=0x08, UP=0x10, DOWN=0x20,
// LEFT=0x40, RIGHT=0x80).
struct RouteEntry {
    long long from = 0;
    long long to = 0;
    std::uint8_t mask = 0;
};

// Parse a routes/*.txt file (`<frame> <BUTTON[+BUTTON]>` lines).  Returns false
// and fills error on I/O or syntax errors.
bool load_route(const std::string& path, std::vector<RouteEntry>& ranges,
                std::string& error);

// Replay controller state for a frame number.  Frames outside every interval
// read as 0 (no buttons).
class RouteInput {
public:
    explicit RouteInput(std::vector<RouteEntry> entries);
    std::uint8_t operator()(std::uint32_t frame) const;

private:
    std::vector<RouteEntry> entries_;
};

} // namespace recca

#endif // RECCA_RUNTIME_ROUTE_HPP
