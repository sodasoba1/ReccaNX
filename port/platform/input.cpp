#include "platform/input.hpp"

namespace recca::platform {

const char* button_name(Button button) {
    switch (button) {
    case Button::kA:
        return "A";
    case Button::kB:
        return "B";
    case Button::kSelect:
        return "SELECT";
    case Button::kStart:
        return "START";
    case Button::kUp:
        return "UP";
    case Button::kDown:
        return "DOWN";
    case Button::kLeft:
        return "LEFT";
    case Button::kRight:
        return "RIGHT";
    case Button::kCount:
        break;
    }
    return "?";
}

const char* pad_button_name(PadButton button) {
    constexpr const char* kNames[] = {"A", "B", "X", "Y", "L", "R", "ZL", "ZR", "+", "-",
                                      "LEFT STICK PRESS", "RIGHT STICK PRESS"};
    static_assert(sizeof(kNames) / sizeof(kNames[0]) == kPadButtonCount, "one for each");
    return button < PadButton::kCount ? kNames[static_cast<unsigned>(button)] : "?";
}

const char* pad_action_name(PadAction action) {
    switch (action) {
    case PadAction::kNone: return "NOTHING";
    case PadAction::kA: return "A";
    case PadAction::kB: return "B";
    case PadAction::kBoth: return "A AND B";
    case PadAction::kSelect: return "SELECT";
    case PadAction::kStart: return "START";
    case PadAction::kMenu: return "MENU";
    case PadAction::kPreviousMusic: return "MUSIC BACK";
    case PadAction::kNextMusic: return "NEXT MUSIC";
    case PadAction::kRewind: return "REWIND";
    case PadAction::kRetry: return "RETRY";
    case PadAction::kCount: break;
    }
    return "?";
}

Button turned_direction(Button button, Turn turn) {
    if (turn == Turn::kOff) {
        return button;
    }
    const bool left = turn == Turn::kLeft;
    switch (button) {
    case Button::kUp: return left ? Button::kRight : Button::kLeft;
    case Button::kDown: return left ? Button::kLeft : Button::kRight;
    case Button::kLeft: return left ? Button::kUp : Button::kDown;
    case Button::kRight: return left ? Button::kDown : Button::kUp;
    default: return button;
    }
}

} // namespace recca::platform
