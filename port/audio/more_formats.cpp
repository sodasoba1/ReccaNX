#include "audio/more_formats.hpp"

#ifdef RECCA_MORE_FORMATS

#include "audio/file_ahead.hpp"
#include "audio/resampled_stream.hpp"

#include <FLAC/stream_decoder.h>
#include <libmodplug/modplug.h>
#define OV_EXCLUDE_STATIC_CALLBACKS
#include <vorbis/vorbisfile.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <vector>

namespace recca {
namespace {

constexpr int kFlacBits = 32;

std::FILE* open_file(const std::string& path) {
    return std::fopen(path.c_str(), "rb");
}

// --- Ogg Vorbis ----------------------------------------------------------------

class VorbisPlayer final : public ResampledStream {
public:
    VorbisPlayer(std::FILE* file, bool loop) : file_(file), loop_(loop) {}
    ~VorbisPlayer() override {
        if (open_) {
            ov_clear(&decoder_);
        }
    }

    bool open() {
        ov_callbacks calls{};
        calls.read_func = [](void* target, std::size_t size, std::size_t count, void* self) {
            return size == 0u ? 0u
                : of(self).read(static_cast<std::uint8_t*>(target), size * count) / size;
        };
        calls.seek_func = [](void* self, ogg_int64_t offset, int from) {
            FileAhead& file = of(self);
            const auto base = static_cast<ogg_int64_t>(
                from == SEEK_SET ? 0u : from == SEEK_CUR ? file.position() : file.size());
            file.seek(static_cast<long>(base + offset));
            return 0;
        };
        calls.tell_func = [](void* self) { return static_cast<long>(of(self).position()); };
        open_ = ov_open_callbacks(&file_, &decoder_, nullptr, 0, calls) == 0;
        return open_ && decode();
    }

private:
    FileAhead file_;
    bool loop_;
    bool open_ = false;
    OggVorbis_File decoder_{};
    float** pcm_ = nullptr;
    long frames_ = 0;
    long used_ = 0;
    int channels_ = 2;

    static FileAhead& of(void* self) { return *static_cast<FileAhead*>(self); }

    bool decode() {
        constexpr int kMostHoles = 50; // in a damaged file
        for (int hole = 0; hole < kMostHoles; ++hole) {
            int section = 0;
            frames_ = ov_read_float(&decoder_, &pcm_, 1024, &section);
            used_ = 0;
            if (frames_ == 0) {
                return false;
            }
            const vorbis_info* const info = ov_info(&decoder_, -1);
            if (frames_ > 0 && info != nullptr) {
                rate_ = static_cast<double>(info->rate);
                channels_ = info->channels;
                return true;
            }
        }
        frames_ = 0;
        return false;
    }

    bool next_sample(StereoSample& sample) override {
        if (used_ >= frames_ && !decode()
            && (!loop_ || ov_pcm_seek(&decoder_, 0) != 0 || !decode())) {
            return false;
        }
        sample.left = pcm_[0][used_];
        sample.right = pcm_[channels_ > 1 ? 1 : 0][used_];
        ++used_;
        return true;
    }
};

// --- FLAC ----------------------------------------------------------------------

class FlacPlayer final : public ResampledStream {
public:
    FlacPlayer(std::FILE* file, bool loop) : file_(file), loop_(loop) {}
    ~FlacPlayer() override {
        if (decoder_ != nullptr) {
            FLAC__stream_decoder_delete(decoder_);
        }
    }

    bool open() {
        decoder_ = FLAC__stream_decoder_new();
        return decoder_ != nullptr
            && FLAC__stream_decoder_init_stream(decoder_, read, seek, tell, length, at_end, write,
                                                nullptr, error, this)
                == FLAC__STREAM_DECODER_INIT_STATUS_OK
            && decode();
    }

private:
    FileAhead file_;
    bool loop_;
    FLAC__StreamDecoder* decoder_ = nullptr;
    std::vector<StereoSample> pcm_;
    std::size_t used_ = 0;

    static FlacPlayer& of(void* self) { return *static_cast<FlacPlayer*>(self); }

    bool decode() {
        pcm_.clear();
        used_ = 0;
        while (pcm_.empty()) {
            if (FLAC__stream_decoder_get_state(decoder_) == FLAC__STREAM_DECODER_END_OF_STREAM
                || !FLAC__stream_decoder_process_single(decoder_)) {
                return false;
            }
        }
        return true;
    }

    bool next_sample(StereoSample& sample) override {
        if (used_ == pcm_.size() && !decode()
            && (!loop_ || !FLAC__stream_decoder_reset(decoder_) || !decode())) {
            return false;
        }
        sample = pcm_[used_++];
        return true;
    }

    static FLAC__StreamDecoderReadStatus read(const FLAC__StreamDecoder*, FLAC__byte* target,
                                              std::size_t* size, void* self) {
        *size = of(self).file_.read(target, *size);
        return *size > 0u ? FLAC__STREAM_DECODER_READ_STATUS_CONTINUE
                          : FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM;
    }
    static FLAC__StreamDecoderSeekStatus seek(const FLAC__StreamDecoder*, FLAC__uint64 offset,
                                              void* self) {
        of(self).file_.seek(static_cast<long>(offset));
        return FLAC__STREAM_DECODER_SEEK_STATUS_OK;
    }
    static FLAC__StreamDecoderTellStatus tell(const FLAC__StreamDecoder*, FLAC__uint64* offset,
                                              void* self) {
        *offset = of(self).file_.position();
        return FLAC__STREAM_DECODER_TELL_STATUS_OK;
    }
    static FLAC__StreamDecoderLengthStatus length(const FLAC__StreamDecoder*, FLAC__uint64* size,
                                                  void* self) {
        *size = of(self).file_.size();
        return FLAC__STREAM_DECODER_LENGTH_STATUS_OK;
    }
    static FLAC__bool at_end(const FLAC__StreamDecoder*, void* self) {
        return of(self).file_.position() >= of(self).file_.size();
    }
    static FLAC__StreamDecoderWriteStatus write(const FLAC__StreamDecoder*, const FLAC__Frame* frame,
                                                const FLAC__int32* const pcm[], void* self) {
        FlacPlayer& player = of(self);
        const unsigned bits = std::clamp(frame->header.bits_per_sample, 1u, unsigned{kFlacBits});
        const float scale = 1.0f / static_cast<float>(1ull << (bits - 1u));
        const unsigned right = frame->header.channels > 1u ? 1u : 0u;
        player.rate_ = static_cast<double>(std::max(frame->header.sample_rate, 1u));
        for (unsigned i = 0; i < frame->header.blocksize; ++i) {
            player.pcm_.push_back({static_cast<float>(pcm[0][i]) * scale,
                                   static_cast<float>(pcm[right][i]) * scale});
        }
        return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
    }
    static void error(const FLAC__StreamDecoder*, FLAC__StreamDecoderErrorStatus, void*) {}
};

// --- Tracker music ---------------------------------------------------------------

class ModulePlayer final : public MusicStream {
public:
    ModulePlayer(ModPlugFile* module, bool loop) : module_(module), loop_(loop) {}
    ~ModulePlayer() override { ModPlug_Unload(module_); }

    bool render(float* samples, std::size_t frames) override {
        constexpr float kLevel = 0.6f / 32768.0f;
        bool more = true;
        bool restarted = false;
        std::size_t done = 0;
        while (done < frames * 2u && more) {
            const std::size_t wanted = std::min(frames * 2u - done, buffer_.size());
            const int bytes = ModPlug_Read(module_, buffer_.data(),
                                           static_cast<int>(wanted * sizeof(std::int16_t)));
            const std::size_t got =
                bytes > 0 ? static_cast<std::size_t>(bytes) / sizeof(std::int16_t) : 0u;
            for (std::size_t i = 0; i < got; ++i) {
                samples[done + i] = kLevel * static_cast<float>(buffer_[i]);
            }
            done += got;
            more = got == wanted;
            if (!more && loop_ && (got > 0u || !restarted)) { // not every module says where to go on
                ModPlug_Seek(module_, 0);
                more = restarted = true;
            }
        }
        std::fill(samples + done, samples + frames * 2u, 0.0f);
        return more;
    }

private:
    ModPlugFile* module_;
    bool loop_;
    std::array<std::int16_t, 2048> buffer_{};
};

template <class Player>
std::unique_ptr<MusicStream> open_with(const std::string& path, bool loop) {
    std::FILE* const file = open_file(path);
    if (file == nullptr) {
        return nullptr;
    }
    auto player = std::make_unique<Player>(file, loop);
    return player->open() ? std::move(player) : nullptr;
}

} // namespace

std::unique_ptr<MusicStream> open_vorbis(const std::string& path, bool loop) {
    return open_with<VorbisPlayer>(path, loop);
}

std::unique_ptr<MusicStream> open_flac(const std::string& path, bool loop) {
    return open_with<FlacPlayer>(path, loop);
}

std::unique_ptr<MusicStream> open_module(const std::string& path, bool loop) {
    constexpr std::size_t kLargest = 64u * 1024u * 1024u;
    std::FILE* const file = open_file(path);
    if (file == nullptr) {
        return nullptr;
    }
    std::vector<std::uint8_t> data;
    std::array<std::uint8_t, 16384> piece{};
    std::size_t size = 0;
    while (data.size() < kLargest && (size = std::fread(piece.data(), 1, piece.size(), file)) > 0u) {
        data.insert(data.end(), piece.begin(), piece.begin() + static_cast<std::ptrdiff_t>(size));
    }
    std::fclose(file);
    if (data.empty()) {
        return nullptr;
    }
    // The library has its settings only once, and two threads can load at the same time.
    static std::mutex loading;
    const std::lock_guard<std::mutex> lock(loading);
    ModPlug_Settings settings{};
    ModPlug_GetSettings(&settings);
    settings.mFlags = MODPLUG_ENABLE_OVERSAMPLING;
    settings.mChannels = 2;
    settings.mBits = 16;
    settings.mFrequency = 48000;
    settings.mResamplingMode = MODPLUG_RESAMPLE_SPLINE;
    settings.mLoopCount = loop ? -1 : 0;
    ModPlug_SetSettings(&settings);
    ModPlugFile* const module = ModPlug_Load(data.data(), static_cast<int>(data.size()));
    if (module == nullptr) {
        return nullptr;
    }
    if (ModPlug_NumPatterns(module) == 0u) { // it takes any text for a tune in one old format
        ModPlug_Unload(module);
        return nullptr;
    }
    return std::make_unique<ModulePlayer>(module, loop);
}

} // namespace recca

#else

namespace recca {

std::unique_ptr<MusicStream> open_vorbis(const std::string&, bool) { return nullptr; }
std::unique_ptr<MusicStream> open_flac(const std::string&, bool) { return nullptr; }
std::unique_ptr<MusicStream> open_module(const std::string&, bool) { return nullptr; }

} // namespace recca

#endif // RECCA_MORE_FORMATS
