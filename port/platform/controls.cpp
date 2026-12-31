#include "platform/controls.hpp"

#include <algorithm>

namespace recca::platform {
namespace {

constexpr int kStickDeadzone = 12000;
constexpr int kTriggerPoint = 16000;
constexpr Uint32 kRepeatDelayMs = 350;
constexpr Uint32 kRepeatPeriodMs = 90;
constexpr Uint32 kFastPeriodMs = 30; // after kSlowRepeats
constexpr int kSlowRepeats = 12;
constexpr u8 kDirections = button_bit(Button::kUp) | button_bit(Button::kDown)
    | button_bit(Button::kLeft) | button_bit(Button::kRight);

constexpr Uint32 pad_bit(PadButton button) {
    return 1u << static_cast<unsigned>(button);
}

int button_for_key(SDL_Keycode key) {
    switch (key) {
    case SDLK_z:
    case SDLK_j:
        return static_cast<int>(Button::kA);
    case SDLK_x:
    case SDLK_k:
        return static_cast<int>(Button::kB);
    case SDLK_RSHIFT:
    case SDLK_LSHIFT:
    case SDLK_c:
        return static_cast<int>(Button::kSelect);
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        return static_cast<int>(Button::kStart);
    case SDLK_UP:
    case SDLK_w:
        return static_cast<int>(Button::kUp);
    case SDLK_DOWN:
    case SDLK_s:
        return static_cast<int>(Button::kDown);
    case SDLK_LEFT:
    case SDLK_a:
        return static_cast<int>(Button::kLeft);
    case SDLK_RIGHT:
    case SDLK_d:
        return static_cast<int>(Button::kRight);
    default:
        return -1;
    }
}

struct PadName {
    int sdl;
    PadButton button;
    PadButton swapped; // when SDL's A is the lower button and the controller's is not
};
constexpr PadName kPadNames[] = {
    {SDL_CONTROLLER_BUTTON_A, PadButton::kA, PadButton::kB},
    {SDL_CONTROLLER_BUTTON_B, PadButton::kB, PadButton::kA},
    {SDL_CONTROLLER_BUTTON_X, PadButton::kX, PadButton::kY},
    {SDL_CONTROLLER_BUTTON_Y, PadButton::kY, PadButton::kX},
    {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, PadButton::kL, PadButton::kL},
    {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, PadButton::kR, PadButton::kR},
    {SDL_CONTROLLER_BUTTON_START, PadButton::kPlus, PadButton::kPlus},
    {SDL_CONTROLLER_BUTTON_BACK, PadButton::kMinus, PadButton::kMinus},
    {SDL_CONTROLLER_BUTTON_LEFTSTICK, PadButton::kLeftStick, PadButton::kLeftStick},
    {SDL_CONTROLLER_BUTTON_RIGHTSTICK, PadButton::kRightStick, PadButton::kRightStick},
};

struct PadDirection {
    int sdl;
    Button button;
};
constexpr PadDirection kPadDirections[] = {
    {SDL_CONTROLLER_BUTTON_DPAD_UP, Button::kUp},
    {SDL_CONTROLLER_BUTTON_DPAD_DOWN, Button::kDown},
    {SDL_CONTROLLER_BUTTON_DPAD_LEFT, Button::kLeft},
    {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, Button::kRight},
};

u8 action_buttons(PadAction action) {
    switch (action) {
    case PadAction::kA: return button_bit(Button::kA);
    case PadAction::kB: return button_bit(Button::kB);
    case PadAction::kBoth: return button_bit(Button::kA) | button_bit(Button::kB);
    case PadAction::kSelect: return button_bit(Button::kSelect);
    case PadAction::kStart: return button_bit(Button::kStart);
    default: return 0;
    }
}

UiKey ui_key_for_direction(u8 mask) {
    if ((mask & button_bit(Button::kUp)) != 0u) {
        return UiKey::kUp;
    }
    if ((mask & button_bit(Button::kDown)) != 0u) {
        return UiKey::kDown;
    }
    if ((mask & button_bit(Button::kLeft)) != 0u) {
        return UiKey::kLeft;
    }
    if ((mask & button_bit(Button::kRight)) != 0u) {
        return UiKey::kRight;
    }
    return UiKey::kNone;
}

} // namespace

Controls::~Controls() {
    for (SDL_GameController* pad : pads_) {
        SDL_GameControllerClose(pad);
    }
}

UiKey Controls::handle_event(const SDL_Event& event, Logger& log) {
    switch (event.type) {
    case SDL_CONTROLLERDEVICEADDED:
        add_controller(event.cdevice.which, log);
        return UiKey::kNone;
    case SDL_CONTROLLERDEVICEREMOVED:
        remove_controller(event.cdevice.which, log);
        return UiKey::kNone;
    case SDL_CONTROLLERAXISMOTION:
        return axis_event(event.caxis);
    case SDL_KEYDOWN:
    case SDL_KEYUP:
        return key_event(event.key);
    case SDL_CONTROLLERBUTTONDOWN:
    case SDL_CONTROLLERBUTTONUP:
        return pad_event(event.cbutton);
    default:
        return UiKey::kNone;
    }
}

void Controls::add_controller(int index, Logger& log) {
    const char* name = SDL_GameControllerNameForIndex(index);
    log.info("controller added: index=%d name=%s", index,
             name != nullptr ? name : "unknown");
    const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(index);
    if (id < 0 || SDL_GameControllerFromInstanceID(id) != nullptr) {
        return; // unknown, or already open
    }
    if (SDL_GameController* pad = SDL_GameControllerOpen(index)) {
        pads_.push_back(pad);
    }
}

void Controls::remove_controller(SDL_JoystickID id, Logger& log) {
    log.info("controller removed: id=%d", static_cast<int>(id));
    // Its release events will not arrive.
    pad_buttons_ = 0;
    directions_.clear();
    stick_x_ = 0;
    stick_y_ = 0;
    stick_.clear();
    const auto found = std::find(pads_.begin(), pads_.end(),
                                 SDL_GameControllerFromInstanceID(id));
    if (found != pads_.end()) {
        SDL_GameControllerClose(*found);
        pads_.erase(found);
    }
}

UiKey Controls::key_event(const SDL_KeyboardEvent& event) {
    const bool down = event.type == SDL_KEYDOWN;
    const SDL_Keycode key = event.keysym.sym;
    if (event.repeat != 0) {
        return UiKey::kNone;
    }
    const int button = button_for_key(key);
    if (button >= 0) {
        keys_.set(static_cast<Button>(button), down);
    }
    if (key == SDLK_r) {
        rewind_key_ = down;
    }
    if (!down) {
        return UiKey::kNone;
    }
    switch (key) {
    case SDLK_F1:
    case SDLK_TAB:
        return UiKey::kMenu;
    case SDLK_ESCAPE:
        return UiKey::kEscape;
    case SDLK_BACKSPACE:
    case SDLK_x:
    case SDLK_k:
        return UiKey::kBack;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
    case SDLK_SPACE:
    case SDLK_z:
    case SDLK_j:
        return UiKey::kAccept;
    case SDLK_MINUS:
        return UiKey::kSmaller;
    case SDLK_EQUALS:
    case SDLK_PLUS:
        return UiKey::kLarger;
    case SDLK_c:
        return UiKey::kJoin;
    case SDLK_PAGEUP:
        return menu_open_ ? UiKey::kPageUp : UiKey::kPreviousMusic;
    case SDLK_PAGEDOWN:
        return menu_open_ ? UiKey::kPageDown : UiKey::kNextMusic;
    case SDLK_t:
        return menu_open_ ? UiKey::kNone : UiKey::kRetry;
    case SDLK_q:
        return (event.keysym.mod & KMOD_CTRL) != 0 ? UiKey::kQuit : UiKey::kNone;
    default:
        return button >= 0 ? ui_key_for_direction(button_bit(static_cast<Button>(button)))
                           : UiKey::kNone;
    }
}

UiKey Controls::pad_event(const SDL_ControllerButtonEvent& event) {
    const bool down = event.type == SDL_CONTROLLERBUTTONDOWN;
    for (const PadDirection& direction : kPadDirections) {
        if (direction.sdl == event.button) {
            directions_.set(direction.button, down);
            return down ? ui_key_for_direction(button_bit(turned_direction(direction.button, turn_)))
                        : UiKey::kNone;
        }
    }
    for (const PadName& name : kPadNames) {
        if (name.sdl == event.button) {
            return button_event(swapped_names_ ? name.swapped : name.button, down);
        }
    }
    return UiKey::kNone;
}

UiKey Controls::button_event(PadButton button, bool down) {
    if (!down) {
        pad_buttons_ &= ~pad_bit(button);
        return UiKey::kNone;
    }
    const auto opens_menu = [this](unsigned index) {
        return map_[index] == PadAction::kMenu;
    };
    bool menu_held = false;
    for (unsigned index = 0; index < kPadButtonCount; ++index) {
        menu_held = menu_held
            || (opens_menu(index) && (pad_buttons_ & pad_bit(static_cast<PadButton>(index))) != 0u);
    }
    pad_buttons_ |= pad_bit(button);
    // In the menu these three always do the same.
    if (menu_open_ || !opens_menu(static_cast<unsigned>(button))) {
        switch (button) {
        case PadButton::kA: return UiKey::kAccept;
        case PadButton::kB: return UiKey::kBack;
        case PadButton::kPlus: return UiKey::kStart;
        default: break;
        }
    }
    if (menu_open_ && !opens_menu(static_cast<unsigned>(button))) {
        switch (button) {
        case PadButton::kY: return UiKey::kSmaller;
        case PadButton::kX: return UiKey::kLarger;
        case PadButton::kMinus: return UiKey::kJoin;
        case PadButton::kZL: return UiKey::kPageUp;
        case PadButton::kZR: return UiKey::kPageDown;
        default: break;
        }
    }
    if (!menu_open_ && map_[static_cast<unsigned>(button)] == PadAction::kPreviousMusic) {
        return UiKey::kPreviousMusic;
    }
    if (!menu_open_ && map_[static_cast<unsigned>(button)] == PadAction::kNextMusic) {
        return UiKey::kNextMusic;
    }
    if (!menu_open_ && map_[static_cast<unsigned>(button)] == PadAction::kRetry) {
        return UiKey::kRetry;
    }
    // Two of them together, like L and R, count once.
    return opens_menu(static_cast<unsigned>(button)) && !menu_held ? UiKey::kMenu : UiKey::kNone;
}

UiKey Controls::axis_event(const SDL_ControllerAxisEvent& event) {
    if (event.axis == SDL_CONTROLLER_AXIS_LEFTX) {
        stick_x_ = event.value;
    } else if (event.axis == SDL_CONTROLLER_AXIS_LEFTY) {
        stick_y_ = event.value;
    } else if (event.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT
               || event.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
        const PadButton trigger = event.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT
            ? PadButton::kZL : PadButton::kZR;
        const bool down = event.value >= kTriggerPoint;
        const bool was_down = (pad_buttons_ & pad_bit(trigger)) != 0u;
        return down == was_down ? UiKey::kNone : button_event(trigger, down);
    } else {
        return UiKey::kNone;
    }
    const u8 before = stick_.mask();
    stick_.set(turned_direction(Button::kLeft, turn_), stick_x_ <= -kStickDeadzone);
    stick_.set(turned_direction(Button::kRight, turn_), stick_x_ >= kStickDeadzone);
    stick_.set(turned_direction(Button::kUp, turn_), stick_y_ <= -kStickDeadzone);
    stick_.set(turned_direction(Button::kDown, turn_), stick_y_ >= kStickDeadzone);
    return ui_key_for_direction(static_cast<u8>(stick_.mask() & ~before));
}

u8 Controls::held(bool with_stick) const {
    unsigned mask = keys_.mask();
    for (unsigned index = 0; index < kPadButtonCount; ++index) {
        if ((pad_buttons_ & pad_bit(static_cast<PadButton>(index))) != 0u) {
            mask |= action_buttons(map_[index]);
        }
    }
    for (const PadDirection& direction : kPadDirections) {
        if (directions_.pressed(direction.button)) {
            mask |= button_bit(turned_direction(direction.button, turn_));
        }
    }
    if (with_stick) {
        mask |= stick_.mask();
    }
    return static_cast<u8>(mask);
}

u8 Controls::game_buttons(const Settings& settings) {
    const u8 mask = held(settings.stick);
    blocked_ = static_cast<u8>(blocked_ & mask);
    return static_cast<u8>(mask & ~blocked_);
}

bool Controls::rewinding() const {
    bool held = rewind_key_;
    for (unsigned index = 0; index < kPadButtonCount; ++index) {
        held = held || (map_[index] == PadAction::kRewind
                        && (pad_buttons_ & pad_bit(static_cast<PadButton>(index))) != 0u);
    }
    return held;
}

void Controls::ignore_held() {
    blocked_ = 0xFFu; // game_buttons() narrows this to what is still held
}

// ZL or ZR, unless they open the menu.
UiKey Controls::held_page() const {
    for (const PadButton button : {PadButton::kZL, PadButton::kZR}) {
        if ((pad_buttons_ & pad_bit(button)) != 0u
            && map_[static_cast<unsigned>(button)] != PadAction::kMenu) {
            return button == PadButton::kZL ? UiKey::kPageUp : UiKey::kPageDown;
        }
    }
    return UiKey::kNone;
}

UiKey Controls::repeat(Uint32 now_ms) {
    const u8 direction = static_cast<u8>(held(true) & kDirections);
    const UiKey page = menu_open_ ? held_page() : UiKey::kNone;
    if (direction != repeat_direction_ || page != repeat_page_) {
        repeat_direction_ = direction;
        repeat_page_ = page;
        repeats_ = 0;
        repeat_at_ = now_ms + kRepeatDelayMs;
        return UiKey::kNone;
    }
    if ((direction == 0u && page == UiKey::kNone) || static_cast<Sint32>(now_ms - repeat_at_) < 0) {
        return UiKey::kNone;
    }
    ++repeats_;
    repeat_at_ = now_ms + (repeats_ > kSlowRepeats && page == UiKey::kNone ? kFastPeriodMs
                                                                       : kRepeatPeriodMs);
    return direction != 0u ? ui_key_for_direction(direction) : page;
}

void Controls::direction(float& x, float& y) const {
    const unsigned mask = held(true);
    const auto axis = [mask](Button less, Button more) {
        return static_cast<float>((mask & button_bit(more)) != 0u)
            - static_cast<float>((mask & button_bit(less)) != 0u);
    };
    x = axis(Button::kLeft, Button::kRight);
    y = axis(Button::kUp, Button::kDown);
    if ((held(false) & kDirections) == 0u) {
        constexpr float kFull = 32767.0f;
        const float far = std::hypot(static_cast<float>(stick_x_), static_cast<float>(stick_y_));
        const float strength = std::min(far / kFull, 1.0f);
        x *= strength;
        y *= strength;
    }
}

bool Controls::stick(float& x, float& y) const {
    constexpr float kFull = 32767.0f;
    constexpr float kRests = 0.18f;
    x = static_cast<float>(stick_x_) / kFull;
    y = static_cast<float>(stick_y_) / kFull;
    const float far = std::hypot(x, y);
    if (turn_ != Turn::kOff || far < kRests || (held(false) & kDirections) != 0u) {
        x = y = 0.0f;
        return false;
    }
    const float strength = std::min((far - kRests) / (1.0f - kRests), 1.0f);
    x *= strength / far;
    y *= strength / far;
    return true;
}

void Controls::rumble(float heavy, float light) {
    constexpr float kFull = 65535.0f;
    constexpr Uint32 kLongest = 2000u; // in case the call that ends it never comes
    for (SDL_GameController* pad : pads_) {
        (void)SDL_GameControllerRumble(pad, static_cast<Uint16>(heavy * kFull),
                                       static_cast<Uint16>(light * kFull), kLongest);
    }
}

} // namespace recca::platform
