#ifndef RECCA_PLATFORM_CONTROLS_HPP
#define RECCA_PLATFORM_CONTROLS_HPP

#include "platform/input.hpp"
#include "platform/logger.hpp"
#include "platform/options.hpp"

#include <SDL.h>

#include <vector>

namespace recca::platform {

// Frontend meaning of a key or button press.
enum class UiKey {
    kNone, kUp, kDown, kLeft, kRight, kAccept, kBack, kStart, kMenu, kEscape, kQuit,
    kSmaller, kLarger, kJoin, // on the page that moves the overlay
    kPageUp, kPageDown,       // in long lists
    kPreviousMusic, kNextMusic, // in the game
};

// Keyboard and controllers.  handle_event() keeps the held state for the game
// and returns what a new press means to the menu and the ROM picker.
class Controls {
public:
    Controls() = default;
    ~Controls();
    Controls(const Controls&) = delete;
    Controls& operator=(const Controls&) = delete;

    UiKey handle_event(const SDL_Event& event, Logger& log);

    // For a controller that is held on its side together with the screen.
    void set_turn(Turn turn) { turn_ = turn; }

    void set_map(const PadMap& map) { map_ = map; }
    void set_swapped_names(bool swapped) { swapped_names_ = swapped; }
    // While it is open, A, B and + keep their meaning whatever they are set to.
    void set_menu_open(bool open) { menu_open_ = open; }

    // Repeats a held direction for menus, faster after a while, and pages.  Call once per
    // frame.
    UiKey repeat(Uint32 now_ms);

    // The directions held now, each -1..1: less than that only for the stick.
    void direction(float& x, float& y) const;

    // Held NES buttons, without those that ignore_held() blocked.
    u8 game_buttons(const Settings& settings);

    // Ignore every button held now until it is released, so that leaving the
    // menu with a button does not also press it in the game.
    void ignore_held();

    // Shake all controllers until the next call: the heavy and the light motor, 0..1.
    void rumble(float heavy, float light);

private:
    std::vector<SDL_GameController*> pads_;
    InputState keys_;
    PadMap map_ = kDefaultPadMap;
    bool swapped_names_ = false;
    bool menu_open_ = false;
    Uint32 pad_buttons_ = 0; // one bit per PadButton
    InputState directions_;  // of the controller's cross
    InputState stick_;
    Turn turn_ = Turn::kOff;
    int stick_x_ = 0;
    int stick_y_ = 0;
    u8 blocked_ = 0;
    u8 repeat_direction_ = 0;
    UiKey repeat_page_ = UiKey::kNone;
    int repeats_ = 0;
    Uint32 repeat_at_ = 0;

    u8 held(bool with_stick) const;
    UiKey held_page() const;
    void add_controller(int index, Logger& log);
    void remove_controller(SDL_JoystickID id, Logger& log);
    UiKey key_event(const SDL_KeyboardEvent& event);
    UiKey pad_event(const SDL_ControllerButtonEvent& event);
    UiKey button_event(PadButton button, bool down);
    UiKey axis_event(const SDL_ControllerAxisEvent& event);
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_CONTROLS_HPP
