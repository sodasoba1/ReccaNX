#ifndef RECCA_PLATFORM_MUSIC_HPP
#define RECCA_PLATFORM_MUSIC_HPP

#include "audio/music_stream.hpp"
#include "platform/background_writer.hpp"
#include "platform/boot.hpp"
#include "platform/music_library.hpp"
#include "runtime/machine.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace recca::platform {

// A piece of music in the game, by the number that starts it in the sound driver.
struct GameTrack {
    std::uint8_t id;
    bool loops;        // false for the short ones that play once
    const char* name;
    const char* place; // where it plays
};

constexpr int kTrackCount = 22;
const GameTrack& game_track(int index); // 0..kTrackCount - 1
int track_index(std::uint8_t id);       // -1 when id is not in the list (0 = silence)

// What plays in place of a game track: a file in the music folder.
struct MusicChoice {
    std::string file; // empty = the original
    int song = 1;     // for files with more than one; 0 = the file's first song

    bool operator==(const MusicChoice& other) const {
        return file == other.file && song == other.song;
    }
};

// What plays when a track without a choice of its own starts.
enum class RandomMusic { kOff, kFiles, kGameTracks, kBoth, kCount };

// Which song of a file plays.
struct SongNumber {
    int song = 1;
    int songs = 1;
};

// nullptr when the file cannot be played.  song counts from 1, and 0 is the file's first
// song.  Below 0 it picks one: every number below 0 stands for one of them.
std::unique_ptr<recca::MusicStream> open_music(const std::string& path, int song, bool loop,
                                               SongNumber& number);

// Plays the game's own tracks outside a game.
class GameTrackPlayer : public recca::MusicStream {
public:
    // Takes a while: it runs the game up to its sound test.
    GameTrackPlayer(const PrgRom& prg, const ChrImage& chr);

    void start(int track);
    bool render(float* samples, std::size_t frames) override;
    void set_channel_options(const ChannelOptions& options) override;

private:
    std::unique_ptr<Machine> machine_;
    std::vector<float> ready_;
    std::size_t used_ = 0;
};

// Plays something else while the game plays a track: the user's choice for it, or
// something random.  The sound thread owns it while a frame is made.  Files are opened and
// closed on a thread of their own, because an SD card can take longer than a frame.
class MusicPlayer {
public:
    MusicPlayer();

    void set_files(MusicFiles files);
    // The game's own tracks need the ROM.  Call before follow() may want one.
    void prepare_game_tracks(const PrgRom& prg, const ChrImage& chr);
    void forget_game_tracks();

    // Follow the game.  A different starts count starts the track again.  Returns true
    // if something else plays, or a file is still being opened, and false for the original
    // (or silence, track -1).
    bool follow(int track, std::uint32_t starts, const MusicChoice& choice,
                RandomMusic random);
    // Play one track of the game.  Its own tracks must be prepared.
    void play_game_track(int track);
    void stop();

    // Play a file once.
    void play(const MusicChoice& choice);
    void set_channel_options(const ChannelOptions& options) { channel_options_ = options; }

    // Wait until the file is open.
    void finish_opening();

    // The next frames, stereo.  Silent while a file is being opened.  Returns false once
    // the music is over.
    bool render(std::vector<float>& samples, std::size_t frames);

    // The name of what plays, empty for silence.
    const std::string& name() const { return name_; }
    // The song in the file that plays, once it is open.
    const SongNumber& song() const { return song_; }
    // The last file that could not be played, empty if there was none.
    const std::string& broken() const { return broken_; }

private:
    std::string broken_;
    MusicFiles files_;
    SongNumber song_;
    std::unique_ptr<GameTrackPlayer> game_tracks_;
    struct File {
        SongNumber number;
        std::unique_ptr<recca::MusicStream> stream; // nullptr if it cannot be played
        std::atomic<bool> opened{false};
    };
    std::shared_ptr<File> file_;           // also used by the loader until it is open
    recca::MusicStream* stream_ = nullptr; // one of the two, or nullptr for the original
    bool opening_ = false;
    int tries_ = 0;                        // random files that were opened for this start
    std::string name_;
    int track_ = -1;
    std::uint32_t starts_ = 0;
    MusicChoice choice_;
    MusicChoice playing_; // the file, also one picked at random
    ChannelOptions channel_options_;
    RandomMusic random_ = RandomMusic::kOff;
    std::minstd_rand generator_;
    std::size_t last_pick_ = static_cast<std::size_t>(-1);

    void play_file(const MusicChoice& choice, bool loop);
    void play_random(int track);
    void close_file();
    void check_opening();

    BackgroundWriter loader_; // last, so that it finishes before the rest goes
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_MUSIC_HPP
