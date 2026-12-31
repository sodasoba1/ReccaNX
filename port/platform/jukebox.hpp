#ifndef RECCA_PLATFORM_JUKEBOX_HPP
#define RECCA_PLATFORM_JUKEBOX_HPP

#include "platform/music_choice.hpp"
#include "platform/music_library.hpp"
#include "platform/ui_key.hpp"

#include <cstddef>
#include <cstdint>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace recca::platform {

// These are saved by number, so new ones go at the end.
enum class JukeboxShow { kAll, kChipTunes, kRecordings, kGame, kFavorites, kModules, kCount };
enum class JukeboxOrder { kList, kShuffle, kRepeatOne, kCount };
enum class JukeboxView { kFolders, kTitles, kCount };

constexpr std::size_t kJukeboxRows = 8; // of the list in the menu

struct JukeboxOptions {
    JukeboxShow show = JukeboxShow::kAll;
    JukeboxOrder order = JukeboxOrder::kList;
    JukeboxView view = JukeboxView::kFolders;
};

// Finds and plays the files of a music library and the game's own tracks.  This is only
// the model: the frontend makes the sound and calls advance().  A row of the list is
// small, and its text is made when it is drawn, so tens of thousands of files are fine.
class Jukebox {
public:
    enum class Kind { kChipTune, kRecording, kModule, kGame };
    static bool has_no_end(Kind kind) { return kind == Kind::kChipTune || kind == Kind::kGame; }
    struct Track {
        std::string name;
        Kind kind = Kind::kChipTune;
        MusicChoice choice;  // for files
        int game_track = -1; // for the game's own music
        SongNumber number;   // in the file, once it is open
    };
    struct Row {
        enum class Type : std::uint8_t {
            kUp, kFolder, kLetter, kGameFolder, kTrack,
            kOriginal, kAnyFavorite, kAnyFile, // only while picking
        };
        Type type;
        std::uint32_t id;        // of the track, the first file in the folder, or the letter
        std::uint32_t count = 0; // files in there that SHOW lets through
    };
    // What the cursor is on, from top to bottom.
    enum class Focus { kButtons, kShow, kView, kOrder, kFind, kTracks };
    enum Button { kBackButton, kPlayButton, kForwardButton, kViewButton, kButtonCount };

    void set_files(MusicFiles files); // nullptr while they are not known
    // Music that a game brings along, as one more folder.  Without this there are only files.
    void set_game(std::string name, std::vector<std::string> tracks);
    std::string show_name(JukeboxShow show) const; // for the menu
    bool ready() const { return files_ != nullptr; }
    void set_can_find(bool can) { can_find_ = can; } // there is a way to type
    bool can_find() const { return can_find_; }
    void open(const JukeboxOptions& options); // the page appears
    // The page is for choosing music and not for listening: files, folders, all favorites
    // or the original.  With kFolder a file stands
    // for its folder.
    enum class Picking { kNo, kMusic, kFolder };
    void set_picking(Picking picking) { picking_ = picking; }
    Picking picking() const { return picking_; }
    // What A chooses there, or false: then it does the same as always.
    bool pick(MusicChoice& choice) const;

    void move(int direction); // up and down
    // Left and right.  On a folder, right plays all that is in it.
    void adjust(JukeboxOptions& options, int direction);
    void activate(const JukeboxOptions& options);        // A, but not on FIND
    // To the first row with the next letter, or the one before.  In a letter's own list the
    // second letter counts, and no jump is very long.
    void jump(int direction);
    void jump_page(int direction); // as many rows as the page shows
    void set_page_rows(std::size_t rows) { page_rows_ = rows; }
    // B: to the folder around this one.  False if there is none.
    bool leave_folder(const JukeboxOptions& options);
    bool in_folder() const { return !folder_.empty() || game_folder_ || letter_ != 0; }
    // Lists only the names with this text in them, from all folders; empty ends that.
    void find(const JukeboxOptions& options, const std::string& text);
    const std::string& found_text() const { return text_; }

    void toggle(const JukeboxOptions& options); // play or pause
    void skip(const JukeboxOptions& options, int direction);
    void stop();
    // Tell how long the track went on.  over: it ended or cannot be played.
    void advance(const JukeboxOptions& options, float seconds, bool silent, bool over);
    // Tell which song of its file plays.
    void set_number(const SongNumber& number) { current_.number = number; }

    // Mark the file under the cursor, or the one that plays, or take the mark away.
    // False if there is none.
    bool toggle_favorite(const JukeboxOptions& options);
    const std::set<std::string>& favorites() const { return favorites_; }
    void set_favorites(std::set<std::string> favorites) { favorites_ = std::move(favorites); }

    const std::vector<Row>& rows() const { return rows_; }
    std::string row_name(const Row& row) const;
    // What a track is, such as "NSF" or "XM".
    std::string row_format(const Row& row) const;
    bool is_favorite(const Row& row) const;
    bool is_current(const Row& row) const {
        return row.type == Row::Type::kTrack && playing_ == static_cast<int>(row.id);
    }
    // How many tracks the list has with everything in its folders.
    std::size_t track_count() const { return track_count_; }
    Focus focus() const { return focus_; }
    std::size_t cursor() const { return cursor_; }
    int button() const { return button_; }
    // The track that plays or pauses, nullptr for none.
    const Track* current() const { return playing_ < 0 ? nullptr : &current_; }
    std::string format() const {
        return playing_ < 0 ? "" : row_format({Row::Type::kTrack, static_cast<std::uint32_t>(playing_)});
    } // of that track, such as "NSF"
    bool playing_file() const { return playing_ >= 0 && current_.game_track < 0; }
    bool paused() const { return paused_; }
    float seconds() const { return seconds_; }
    // Goes up each time that a track has to start from the beginning.
    std::uint32_t starts() const { return starts_; }
    // Chip tunes never end by themselves, so they fade out.
    float gain(const JukeboxOptions& options) const;

private:
    struct Played {
        std::uint32_t id;
        int song;
    };

    // Tracks have numbers: first the files, then the game's own.
    MusicFiles files_;
    std::string game_name_;
    std::vector<std::string> game_tracks_;
    std::string folder_; // with / at its end; empty = the music folder
    bool game_folder_ = false;
    char letter_ = 0; // the open group of a long list, 0 = none
    std::string text_;
    bool can_find_ = false;
    Picking picking_ = Picking::kNo;
    std::set<std::string> favorites_;
    std::vector<Row> rows_;
    std::size_t track_count_ = 0;
    std::vector<std::uint32_t> queue_; // the list that plays, also when another is shown
    std::vector<Played> history_; // for back while shuffling
    Focus focus_ = Focus::kTracks;
    std::size_t cursor_ = 0;
    std::size_t page_rows_ = kJukeboxRows;
    int button_ = kPlayButton;
    int playing_ = -1;
    Track current_;
    bool paused_ = false;
    float seconds_ = 0.0f;
    float silence_ = 0.0f;
    int failures_ = 0; // in a row, so that a list of broken files comes to an end
    std::uint32_t starts_ = 0;
    std::minstd_rand generator_{seed()};

    static std::minstd_rand::result_type seed();
    std::size_t file_count() const { return files_ == nullptr ? 0u : files_->files.size(); }
    Kind kind(std::uint32_t id) const;
    bool shown(std::uint32_t id, JukeboxShow show) const;
    bool by_folder(const JukeboxOptions& options) const;
    void add_game_tracks(std::vector<Row>& tracks) const;
    std::vector<Row> find_tracks(const JukeboxOptions& options, std::vector<Row>* folders) const;
    void list(const JukeboxOptions& options);
    void queue_list();
    void enter(const JukeboxOptions& options, std::size_t row);
    void start(std::uint32_t id, int song);
    void play(const JukeboxOptions& options, std::size_t row);
    void remember();
    void show_current();
    void add_choices();
    char initial(const Row& row) const; // A to Z, or # for all others
};

// What the controls do on the page, except for A on FIND or while picking, and the button
// for a favorite.  False if the key means nothing there.
bool jukebox_key(Jukebox& jukebox, JukeboxOptions& options, UiKey key);

const char* jukebox_order_name(JukeboxOrder order);
const char* jukebox_view_name(JukeboxView view);

// One file name in each line.
std::set<std::string> load_favorites(const std::string& path);
bool save_favorites(const std::string& path, const std::set<std::string>& favorites);

} // namespace recca::platform

#endif // RECCA_PLATFORM_JUKEBOX_HPP
