#ifndef RECCA_PLATFORM_UI_KEY_HPP
#define RECCA_PLATFORM_UI_KEY_HPP

namespace recca::platform {

// Frontend meaning of a key or button press.
enum class UiKey {
    kNone, kUp, kDown, kLeft, kRight, kAccept, kBack, kStart, kMenu, kEscape, kQuit,
    kSmaller, kLarger, kJoin, // on the page that moves the overlay
    kPageUp, kPageDown,       // in long lists
    kPreviousMusic, kNextMusic, kRetry, // in the game
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_UI_KEY_HPP
