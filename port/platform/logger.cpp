#if defined(__SWITCH__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE // newlib hides fileno() and fsync() under -std=c++17
#endif

#include "platform/logger.hpp"

#include "platform/background_writer.hpp"

#include <cstdarg>
#include <utility>

#ifdef __SWITCH__
#include <unistd.h>
#endif

namespace recca::platform {
namespace {

std::string format_line(const char* format, va_list args) {
    va_list again;
    va_copy(again, args);
    const int size = std::vsnprintf(nullptr, 0, format, args);
    std::string text(size > 0 ? static_cast<std::size_t>(size) : 0u, '\0');
    std::vsnprintf(text.data(), text.size() + 1u, format, again);
    va_end(again);
    return "recca: " + text + "\n";
}

} // namespace

Logger::Logger(const std::string& path) {
    if (path.empty()) {
        return;
    }
    file_ = std::fopen(path.c_str(), "w");
    if (file_ == nullptr) {
        std::fprintf(stderr, "recca: cannot open log file %s\n", path.c_str());
        return;
    }
    info("log file %s", path.c_str());
}

Logger::~Logger() {
    if (file_ != nullptr) {
        std::fclose(file_);
    }
}

void Logger::write_line(const std::string& line) {
    std::fwrite(line.data(), 1, line.size(), file_);
    std::fflush(file_);
#ifdef __SWITCH__
    fsync(fileno(file_));
#endif
}

void Logger::add_line(std::string line) {
    if (file_ == nullptr) {
        return;
    }
    if (writer_ == nullptr) {
        write_line(line);
        return;
    }
    writer_->post([this, line = std::move(line)] { write_line(line); });
}

void Logger::info(const char* format, ...) {
    if (!enabled()) {
        return;
    }
    va_list args;
    va_start(args, format);
    std::string line = format_line(format, args);
    va_end(args);
    add_line(std::move(line));
}

void Logger::error(const char* format, ...) {
    va_list args;
    va_start(args, format);
    std::string line = format_line(format, args);
    va_end(args);
    std::fputs(line.c_str(), stderr);
    std::fflush(stderr);
    add_line(std::move(line));
}

} // namespace recca::platform
