#ifndef RECCA_PLATFORM_JUKEBOX_PLAYER_HPP
#define RECCA_PLATFORM_JUKEBOX_PLAYER_HPP

#include "audio/change_fade.hpp"
#include "audio/music_stream.hpp"
#include "platform/background_writer.hpp"
#include "platform/jukebox.hpp"
#include "platform/sound_wave.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace recca::platform {

// The sound of the jukebox: opens what its list plays and makes the samples.  Nothing in
// here or in Jukebox knows the game, so that the jukebox can also be a program of its own.
// One thread calls render(), and the owner calls all the rest while that one rests.
class JukeboxPlayer {
public:
    Jukebox& list() { return list_; }
    const Jukebox& list() const { return list_; }
    void set_files(MusicFiles files);
    // For tracks of a game: starts one and returns what plays it.  See Jukebox::set_game().
    void set_game(std::string name, std::vector<std::string> tracks,
                  std::function<recca::MusicStream*(int track)> start);

    // The next frames, stereo.
    void render(std::vector<float>& samples, std::size_t frames, const JukeboxOptions& options,
                const ChannelOptions& channels);
    // After render(): the time went on.
    void advance(const JukeboxOptions& options, float seconds);
    void stop();

    // The samples from render().
    SoundWave& wave() { return wave_; }
    const SoundWave& wave() const { return wave_; }

private:
    struct File {
        SongNumber number;
        std::unique_ptr<recca::MusicStream> stream; // nullptr if it cannot be played
        std::atomic<bool> opened{false};
    };

    Jukebox list_;
    MusicFiles files_;
    std::function<recca::MusicStream*(int)> start_game_track_;
    std::shared_ptr<File> file_;           // also used by the loader until it is open
    recca::MusicStream* stream_ = nullptr; // what plays, from file_ or the game
    bool opening_ = false;
    std::uint32_t starts_ = 0; // of the list, for the track that plays here
    bool silent_ = false;      // what the last frames were like
    bool over_ = false;
    bool sounded_ = false;
    recca::ChangeFade fade_;
    SoundWave wave_;
    BackgroundWriter loader_; // last, so that it finishes before the rest goes

    void close_file();
    void start(const Jukebox::Track& track);
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_JUKEBOX_PLAYER_HPP
