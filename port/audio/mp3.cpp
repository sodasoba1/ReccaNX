#include "audio/mp3.hpp"

#include "audio/file_ahead.hpp"
#include "audio/resampled_stream.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wold-style-cast"
#pragma GCC diagnostic ignored "-Wuseless-cast"
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wextra"
#endif
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_FLOAT_OUTPUT
#define MINIMP3_NO_STDIO
#include "third_party/minimp3/minimp3.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace recca {
namespace {

constexpr std::size_t kInputSize = 16u * 1024u;
constexpr std::int64_t kDecoderDelay = 529;

class Mp3Player : public ResampledStream {
public:
    Mp3Player(std::FILE* file, bool loop) : file_(file), loop_(loop) {}

    // Skip the tags and decode the first frame.
    bool open();

private:
    FileAhead file_;
    bool loop_;
    long audio_start_ = 0;
    mp3dec_t decoder_{};
    std::array<std::uint8_t, kInputSize> input_{};
    std::size_t input_size_ = 0;
    std::array<float, MINIMP3_MAX_SAMPLES_PER_FRAME> pcm_{};
    std::size_t pcm_frames_ = 0;
    std::size_t pcm_used_ = 0;
    int channels_ = 2;
    // In samples of the file: what to leave out at the start, and what to play then
    // (-1 = all of it).
    std::int64_t delay_ = 0;
    std::int64_t length_ = -1;
    std::int64_t to_skip_ = 0;
    std::int64_t remaining_ = -1;

    void rewind();
    bool decode_frame();
    bool read_info_frame();
    bool next_sample(StereoSample& sample) override;
};

void Mp3Player::rewind() {
    file_.seek(audio_start_);
    mp3dec_init(&decoder_);
    input_size_ = 0;
    pcm_frames_ = 0;
    pcm_used_ = 0;
    to_skip_ = delay_;
    remaining_ = length_;
}

bool Mp3Player::open() {
    std::array<std::uint8_t, 10> tag{};
    if (file_.read(tag.data(), tag.size()) == tag.size()
        && std::memcmp(tag.data(), "ID3", 3) == 0) {
        audio_start_ = 10 + ((tag[6] & 0x7F) << 21) + ((tag[7] & 0x7F) << 14)
            + ((tag[8] & 0x7F) << 7) + (tag[9] & 0x7F);
    }
    rewind();
    if (read_info_frame()) {
        rewind();
    }
    return decode_frame();
}

// The first frame can hold data about the file instead of music.  LAME writes the
// length of the silence at both ends there.
bool Mp3Player::read_info_frame() {
    input_size_ = file_.read(input_.data(), input_.size());
    mp3dec_frame_info_t info{};
    const int samples = mp3dec_decode_frame(&decoder_, input_.data(),
                                            static_cast<int>(input_size_), nullptr, &info);
    const std::size_t start = static_cast<std::size_t>(std::max(info.frame_offset, 0));
    const std::size_t end =
        std::min(input_size_, static_cast<std::size_t>(std::max(info.frame_bytes, 0)));
    rewind();
    if (samples <= 0 || end < start + 192u) {
        return false;
    }
    const auto last = input_.begin() + static_cast<std::ptrdiff_t>(start + 64u);
    const auto find = [&](const char* name) {
        return std::search(input_.begin() + static_cast<std::ptrdiff_t>(start), last, name,
                           name + 4);
    };
    auto tag = find("Xing");
    if (tag == last) {
        tag = find("Info");
    }
    if (tag == last) {
        return false;
    }
    const std::uint8_t* const data = &*tag;
    const auto number = [](const std::uint8_t* bytes) {
        return (static_cast<std::int64_t>(bytes[0]) << 24) | (bytes[1] << 16)
            | (bytes[2] << 8) | bytes[3];
    };
    audio_start_ += static_cast<long>(end);
    // Flags say which fields follow: frame count, size, 100 seek points, quality.
    const std::uint8_t flags = data[7];
    const std::uint8_t* lame = data + 8 + ((flags & 1u) != 0u ? 4 : 0)
        + ((flags & 2u) != 0u ? 4 : 0) + ((flags & 4u) != 0u ? 100 : 0)
        + ((flags & 8u) != 0u ? 4 : 0);
    if ((flags & 1u) == 0u || lame + 24 > input_.data() + end || lame[0] == 0u) {
        return true;
    }
    const std::int64_t padding_start = (lame[21] << 4) | (lame[22] >> 4);
    const std::int64_t padding_end = ((lame[22] & 0x0F) << 8) | lame[23];
    const std::int64_t length = number(data + 8) * samples - padding_start - padding_end;
    if (length > 0) {
        delay_ = padding_start + kDecoderDelay;
        length_ = length;
    }
    return true;
}

bool Mp3Player::decode_frame() {
    for (;;) {
        if (input_size_ < input_.size()) {
            input_size_ += file_.read(input_.data() + input_size_,
                                      input_.size() - input_size_);
        }
        mp3dec_frame_info_t info{};
        const int samples =
            mp3dec_decode_frame(&decoder_, input_.data(), static_cast<int>(input_size_),
                                pcm_.data(), &info);
        const std::size_t used = static_cast<std::size_t>(std::max(info.frame_bytes, 0));
        if (used == 0u) {
            return false; // end of the file
        }
        std::copy(input_.begin() + static_cast<std::ptrdiff_t>(used),
                  input_.begin() + static_cast<std::ptrdiff_t>(input_size_), input_.begin());
        input_size_ -= used;
        if (samples > 0) {
            pcm_frames_ = static_cast<std::size_t>(samples);
            pcm_used_ = 0;
            channels_ = info.channels;
            rate_ = static_cast<double>(info.hz);
            return true;
        }
    }
}

bool Mp3Player::next_sample(StereoSample& sample) {
    bool rewound = false;
    for (;;) {
        if (remaining_ == 0 || (pcm_used_ == pcm_frames_ && !decode_frame())) {
            if (!loop_ || rewound) {
                return false;
            }
            rewind();
            rewound = true;
            continue;
        }
        const std::size_t index = pcm_used_++ * static_cast<std::size_t>(channels_);
        if (to_skip_ > 0) {
            --to_skip_;
            continue;
        }
        if (remaining_ > 0) {
            --remaining_;
        }
        sample.left = pcm_[index];
        sample.right = channels_ == 2 ? pcm_[index + 1u] : sample.left;
        return true;
    }
}

} // namespace

std::unique_ptr<MusicStream> open_mp3(const std::string& path, bool loop) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return nullptr;
    }
    auto player = std::make_unique<Mp3Player>(file, loop);
    if (!player->open()) {
        return nullptr;
    }
    return player;
}

} // namespace recca
