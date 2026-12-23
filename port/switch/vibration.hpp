#ifndef RECCA_SWITCH_VIBRATION_HPP
#define RECCA_SWITCH_VIBRATION_HPP

#include <string>

namespace recca::switch_port {

// Shake all controllers until the next call, 0..1 for the low and the high band.  SDL can
// do it, too, but it counts in other units on the Switch and reaches one side only.
// Returns a line for the log if the controllers changed since the last call.
std::string vibrate(float heavy, float light);

} // namespace recca::switch_port

#endif // RECCA_SWITCH_VIBRATION_HPP
