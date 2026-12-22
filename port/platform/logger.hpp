#ifndef RECCA_PLATFORM_LOGGER_HPP
#define RECCA_PLATFORM_LOGGER_HPP

#include <cstdio>
#include <string>

namespace recca::platform {

class BackgroundWriter;

// Optional log file.  Errors also go to stderr.  Every line reaches storage
// before the call returns, so the last one survives a crash, until write_with().
class Logger {
public:
    explicit Logger(const std::string& path);
    ~Logger();
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    // From now on another thread writes the lines, right after each call.  Storage can
    // be slower than a frame.  nullptr goes back to writing at once.
    void write_with(BackgroundWriter* writer) { writer_ = writer; }

    // Off, only errors are written.
    void set_enabled(bool enabled) { enabled_ = enabled; }
    bool enabled() const { return enabled_ && file_ != nullptr; }

    void info(const char* format, ...);
    void error(const char* format, ...);

private:
    std::FILE* file_ = nullptr;
    bool enabled_ = true;
    BackgroundWriter* writer_ = nullptr;

    void add_line(std::string line);
    void write_line(const std::string& line);
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_LOGGER_HPP
