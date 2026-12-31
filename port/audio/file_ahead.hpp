#ifndef RECCA_AUDIO_FILE_AHEAD_HPP
#define RECCA_AUDIO_FILE_AHEAD_HPP

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>

namespace recca {

// Copies a file into memory on its own thread while it is already being read, because
// one access to an SD card can take longer than a frame of the game.
class FileAhead {
public:
    explicit FileAhead(std::FILE* file) : file_(file) {
        std::fseek(file_, 0, SEEK_END);
        const long size = std::ftell(file_);
        std::fseek(file_, 0, SEEK_SET);
        size_ = size > 0 ? static_cast<std::size_t>(size) : 0u;
        if (size > 0 && size <= kLargest) {
            data_.resize(static_cast<std::size_t>(size));
            thread_ = std::thread([this] { load(); });
        }
    }
    ~FileAhead() {
        quit_ = true;
        if (thread_.joinable()) {
            thread_.join();
        }
        std::fclose(file_);
    }
    FileAhead(const FileAhead&) = delete;
    FileAhead& operator=(const FileAhead&) = delete;

    std::size_t size() const { return size_; }
    std::size_t position() const { return position_; }
    void seek(long position) {
        position_ = static_cast<std::size_t>(position);
        if (data_.empty()) {
            std::fseek(file_, position, SEEK_SET);
        }
    }
    std::size_t read(std::uint8_t* target, std::size_t count) {
        if (data_.empty()) { // too big for the memory
            count = std::fread(target, 1, count, file_);
            position_ += count;
            return count;
        }
        count = std::min(count, data_.size() - std::min(position_, data_.size()));
        while (loaded_ < position_ + count && !done_) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        const std::size_t loaded = loaded_; // less than wanted if the file cannot be read
        count = std::min(count, loaded - std::min(position_, loaded));
        std::copy_n(data_.begin() + static_cast<std::ptrdiff_t>(position_), count, target);
        position_ += count;
        return count;
    }

private:
    static constexpr long kLargest = 48L * 1024L * 1024L;
    static constexpr std::size_t kPiece = 64u * 1024u;

    std::FILE* file_;
    std::size_t size_ = 0;
    std::vector<std::uint8_t> data_;
    std::size_t position_ = 0;
    std::atomic<std::size_t> loaded_{0};
    std::atomic<bool> done_{false};
    std::atomic<bool> quit_{false};
    std::thread thread_;

    void load() {
        std::size_t loaded = 0;
        while (loaded < data_.size() && !quit_) {
            const std::size_t read = std::fread(data_.data() + loaded, 1,
                                                std::min(kPiece, data_.size() - loaded), file_);
            if (read == 0u) {
                break;
            }
            loaded += read;
            loaded_ = loaded;
        }
        done_ = true;
    }
};

} // namespace recca

#endif // RECCA_AUDIO_FILE_AHEAD_HPP
