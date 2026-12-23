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
#include <set>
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

// What plays in place of a game track: a file in the music folder, or one of many.
struct MusicChoice {
    // Empty = the original.  With / at the end any file in that folder and the folders
    // inside it; / alone is the whole music folder.  kFavoritesChoice = any favorite.
    std::string file;
    int song = 1;     // for files with more than one; 0 = the file's first song

    bool is_folder() const { return !file.empty() && file.back() == '/'; }
    bool is_favorites() const { return file == "*"; }
    bool is_one_file() const { return !file.empty() && !is_folder() && !is_favorites(); }

    bool operator==(const MusicChoice& other) const {
        return file == other.file && song == other.song;
    }
};

constexpr char kFavoritesChoice[] = "*";
constexpr char kWholeFolder[] = "/";
// For the menu.
std::string choice_title(const MusicChoice& choice);

// What plays when a track without a choice of its own starts.
enum class RandomMusic { kOff, kFiles, kGameTracks, kBoth, kFavorites, kFolder, kCount };

// How music takes the place of the game's.
struct MusicRules {
    RandomMusic random = RandomMusic::kOff; // for the tracks without a choice
    std::string folder = kWholeFolder;      // for RandomMusic::kFolder
    bool another = false; // when a tune ends: another one, otherwise the same again

    bool operator==(const MusicRules& other) const {
        return random == other.random && folder == other.folder && another == other.another;
    }
};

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
    void set_favorites(const std::set<std::string>& favorites);
    // The game's own tracks need the ROM.  Call before follow() may want one.
    void prepare_game_tracks(const PrgRom& prg, const ChrImage& chr);
    void forget_game_tracks();

    // Follow the game.  A different starts count starts the track again.  Returns true
    // if something else plays, or a file is still being opened, and false for the original
    // (or silence, track -1).  Music that ends during a track goes on as rules say.
    bool follow(int track, std::uint32_t starts, const MusicChoice& choice,
                const MusicRules& rules);
    // Another tune until the game starts its next track, or the one before (-1).  A file
    // with more songs goes through them first.  False if there is nothing to play.
    bool skip(int direction);
    // The game's state was replaced, but this track goes on.
    void keep_playing(std::uint32_t starts) { starts_ = starts; }
    // Play one track of the game.  Its own tracks must be prepared.
    void play_game_track(int track);
    void stop();

    // Play a file once.
    void play(const MusicChoice& choice);
    void set_channel_options(const ChannelOptions& options) { channel_options_ = options; }

    // Wait until the file is open.
    void finish_opening();

    // The next frames, stereo.  Silent while a file is being opened.  Returns false once
    // the music is over, which does not happen after follow().
    bool render(std::vector<float>& samples, std::size_t frames);

    // The name of what plays, empty for silence.
    const std::string& name() const { return name_; }
    // The song in the file that plays, once it is open.
    const SongNumber& song() const { return song_; }
    // The last file that could not be played, empty if there was none.
    const std::string& broken() const { return broken_; }

private:
    struct File {
        SongNumber number;
        std::unique_ptr<recca::MusicStream> stream; // nullptr if it cannot be played
        std::atomic<bool> opened{false};
    };
    // One thing that can play: a file, a track of the game, or neither for the original.
    struct Tune {
        MusicChoice file{};
        int game_track = -1;
    };
    // What there is to choose from: a kind, and a folder for kFolder.
    struct List {
        RandomMusic kind = RandomMusic::kOff;
        std::string folder{};

        bool operator==(const List& other) const {
            return kind == other.kind && folder == other.folder;
        }
    };

    std::string broken_;
    MusicFiles files_;
    std::vector<std::string> favorites_;
    SongNumber song_;
    std::unique_ptr<GameTrackPlayer> game_tracks_;
    std::shared_ptr<File> file_;           // also used by the loader until it is open
    recca::MusicStream* stream_ = nullptr; // one of the two, or nullptr for the original
    const recca::MusicStream* rendered_ = nullptr; // what the last samples are from
    bool opening_ = false;
    int failures_ = 0;                     // tunes in a row that made no sound
    std::string name_;
    int track_ = -1;
    std::uint32_t starts_ = 0;
    MusicChoice choice_;
    MusicRules rules_;
    Tune playing_;
    std::vector<Tune> history_;            // since the game started its track
    bool wanted_ = false;                  // nothing to choose from yet
    float seconds_ = 0.0f;                 // of the tune
    float silence_ = 0.0f;
    bool sounded_ = false;
    std::array<float, 2> last_{};          // the last sample
    std::array<float, 2> tail_{};          // fades out, so that a change makes no click
    ChannelOptions channel_options_;
    std::minstd_rand generator_;
    // Files by number, then the game's own tracks; with favorites, numbers in that list
    List list_;
    std::vector<std::uint32_t> pool_;
    bool pool_known_ = false;
    std::uint32_t last_pick_ = static_cast<std::uint32_t>(-1);

    void start(const Tune& tune);
    void play_file(const MusicChoice& choice, bool loop);
    void close_file();
    void check_opening();
    List list_for_track() const;
    List list_for_skip() const;
    void fill_pool(const List& list);
    bool start_random(const List& list);
    Tune neighbor(const std::string& file, int direction) const;
    void go_on();
    bool may_end() const;
    void smooth_change(std::vector<float>& samples);

    BackgroundWriter loader_; // last, so that it finishes before the rest goes
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_MUSIC_HPP
