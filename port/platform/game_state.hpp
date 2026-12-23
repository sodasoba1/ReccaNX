#ifndef RECCA_PLATFORM_GAME_STATE_HPP
#define RECCA_PLATFORM_GAME_STATE_HPP

#include "runtime/machine.hpp"

#include <cstddef>
#include <cstdint>

namespace recca::platform {

// What goes on in the game, in the words of the disassembly: stage, script, routine and
// enemies.  For the log and the crash report, so it does not allocate.
void describe_game(const Machine& machine, char* text, std::size_t size);

// The machine that a crash report describes, nullptr for none.
void set_reported_machine(const Machine* machine);
const Machine* reported_machine();

// Looks for sound effects that shake the controller.  The game asks for an effect in RAM
// and its sound driver takes it away, so look after each block of code.
class RumbleWatch {
public:
    enum class Hit { kNone, kSmall, kBig, kShipLost };
    void look(const Machine& machine) {
        const std::uint8_t request = machine.ram[kRequest];
        if (request != last_) {
            last_ = request;
            note(request);
        }
    }
    // The strongest since the last call.
    Hit take();

private:
    static constexpr std::size_t kRequest = 1u; // game::kSndRequestSfx
    std::uint8_t last_ = 0xFFu;
    Hit hit_ = Hit::kNone;

    void note(std::uint8_t request);
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_GAME_STATE_HPP
