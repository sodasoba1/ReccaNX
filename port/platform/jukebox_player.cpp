#include "platform/jukebox_player.hpp"

#include "platform/paths.hpp"

#include <algorithm>
#include <utility>

namespace recca::platform {

void JukeboxPlayer::set_files(MusicFiles files) {
    files_ = files;
    list_.set_files(std::move(files));
}

void JukeboxPlayer::set_game(std::string name, std::vector<std::string> tracks,
                             std::function<recca::MusicStream*(int track)> start) {
    list_.set_game(std::move(name), std::move(tracks));
    start_game_track_ = std::move(start);
}

void JukeboxPlayer::stop() {
    list_.stop();
    stream_ = nullptr;
    close_file();
}

// A card can take longer than a frame to open or close a file, so the loader does it.
void JukeboxPlayer::close_file() {
    opening_ = false;
    if (file_ != nullptr) {
        loader_.post([file = std::move(file_)]() mutable { file.reset(); });
        file_ = nullptr;
    }
}

void JukeboxPlayer::start(const Jukebox::Track& track) {
    stream_ = nullptr;
    close_file();
    fade_.begin();
    if (track.game_track >= 0) {
        stream_ = start_game_track_ ? start_game_track_(track.game_track) : nullptr;
        return;
    }
    opening_ = true;
    file_ = std::make_shared<File>();
    const std::string path =
        join_path(files_ == nullptr ? std::string() : files_->directory, track.choice.file);
    loader_.post([file = file_, path, song = track.choice.song] {
        file->stream = open_music(path, song, false, file->number);
        file->opened = true;
    });
}

void JukeboxPlayer::render(std::vector<float>& samples, std::size_t frames,
                           const JukeboxOptions& options, const ChannelOptions& channels) {
    samples.assign(frames * 2u, 0.0f);
    silent_ = over_ = false;
    const Jukebox::Track* const track = list_.current();
    const bool sounds = track != nullptr && !list_.paused();
    if (sounds != sounded_) { // a pause, or the end of one
        sounded_ = sounds;
        fade_.begin();
    }
    if (sounds) {
        if (starts_ != list_.starts()) {
            starts_ = list_.starts();
            start(*track);
        }
        if (opening_ && file_->opened) {
            opening_ = false;
            stream_ = file_->stream.get();
        }
        if (stream_ != nullptr) {
            stream_->set_channel_options(channels);
            over_ = !stream_->render(samples.data(), frames);
        } else {
            over_ = !opening_; // it cannot be played
        }
        if (!samples.empty()) {
            const auto range = std::minmax_element(samples.begin(), samples.end());
            silent_ = !opening_ && *range.second - *range.first < 0.002f;
        }
        const float gain = list_.gain(options);
        for (float& sample : samples) {
            sample *= gain;
        }
    }
    fade_.apply(samples);
    wave_.add(samples);
}

void JukeboxPlayer::advance(const JukeboxOptions& options, float seconds) {
    if (!opening_) {
        if (file_ != nullptr && list_.playing_file()) {
            list_.set_number(file_->number);
        }
        list_.advance(options, seconds, silent_, over_);
    }
}

} // namespace recca::platform
