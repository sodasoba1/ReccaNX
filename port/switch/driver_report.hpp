#ifndef RECCA_SWITCH_DRIVER_REPORT_HPP
#define RECCA_SWITCH_DRIVER_REPORT_HPP

#include <string>

namespace recca::switch_port {

// Call on the main thread before a picture is drawn.  Lets the graphics driver finish
// the last picture and give back its memory now, a little every time, and starts a new
// report.
void finish_last_picture();

// Where the driver has spent time since then, for the log.
std::string driver_report();

} // namespace recca::switch_port

#endif // RECCA_SWITCH_DRIVER_REPORT_HPP
