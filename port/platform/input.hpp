#ifndef RECCA_PLATFORM_INPUT_HPP
#define RECCA_PLATFORM_INPUT_HPP

#include <array>
#include <cstdint>

namespace recca::platform {

using u8 = std::uint8_t;

// NES controller shift order: bit 0 is read first.  This matches the button
// order used by routes/*.txt and Machine::controller_state.
enum class Button : unsigned {
    kA = 0,
    kB = 1,
    kSelect = 2,
    kStart = 3,
    kUp = 4,
    kDown = 5,
    kLeft = 6,
    kRight = 7,
    kCount = 8,
};

constexpr unsigned kButtonCount = static_cast<unsigned>(Button::kCount);

constexpr u8 button_bit(Button button) {
    return static_cast<u8>(1u << static_cast<unsigned>(button));
}

class InputState {
public:
    void set(Button button, bool pressed) {
        if (pressed) {
            mask_ = static_cast<u8>(mask_ | button_bit(button));
        } else {
            mask_ = static_cast<u8>(mask_ & static_cast<u8>(~button_bit(button)));
        }
    }

    bool pressed(Button button) const {
        return (mask_ & button_bit(button)) != 0u;
    }

    void merge(const InputState& other) {
        mask_ = static_cast<u8>(mask_ | other.mask_);
    }

    void clear() {
        mask_ = 0;
    }

    u8 mask() const {
        return mask_;
    }

private:
    u8 mask_ = 0;
};

const char* button_name(Button button);

// The buttons of a controller that can be set, by the names on a Switch controller.
enum class PadButton : unsigned {
    kA, kB, kX, kY, kL, kR, kZL, kZR, kPlus, kMinus, kLeftStick, kRightStick, kCount
};
constexpr unsigned kPadButtonCount = static_cast<unsigned>(PadButton::kCount);
const char* pad_button_name(PadButton button);

enum class PadAction {
    kNone, kA, kB, kBoth, kSelect, kStart, kMenu,
    // Saved by number, so new ones go at the end.
    kPreviousMusic, kNextMusic, kRewind, kRetry, kCount
};
const char* pad_action_name(PadAction action);

using PadMap = std::array<PadAction, kPadButtonCount>;
// Like an NES controller with its B left and below, and A right and above.
constexpr PadMap kDefaultPadMap{
    PadAction::kA, PadAction::kB, PadAction::kA, PadAction::kB, PadAction::kMenu,
    PadAction::kMenu, PadAction::kPreviousMusic, PadAction::kNextMusic, PadAction::kStart,
    PadAction::kSelect, PadAction::kNone, PadAction::kRewind,
};

// Which way the picture is turned for a screen on its side: its top points there.
enum class Turn { kOff, kLeft, kRight, kCount };

// The direction in a turned picture for one on a controller that is on its side
// together with the screen.  Other buttons stay the same.
Button turned_direction(Button button, Turn turn);

} // namespace recca::platform

#endif // RECCA_PLATFORM_INPUT_HPP
