#include "platform/jukebox.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string_view>
#include <utility>

namespace recca::platform {
namespace {

constexpr float kChipTuneSeconds = 150.0f;
constexpr float kFadeSeconds = 5.0f;
constexpr float kSilenceSeconds = 3.0f;   // this much means that a song is over
constexpr float kRestartSeconds = 3.0f;   // after this, back starts the same track again
constexpr std::size_t kHistory = 100u;
constexpr std::size_t kMostFailures = 20u;
constexpr std::size_t kLongList = 200u; // more tracks than this are grouped by letter
constexpr std::string_view kLetters = "#ABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr std::size_t kLongestJump = 25u; // in the list of one letter
constexpr char kGameFolder[] = "RECCA'S OWN MUSIC";

template <typename Value>
Value step(Value value, int direction) {
    const int count = static_cast<int>(Value::kCount);
    return static_cast<Value>((static_cast<int>(value) + direction + count) % count);
}

bool starts_with(const std::string& text, const std::string& start) {
    return text.compare(0, start.size(), start) == 0;
}

} // namespace

std::minstd_rand::result_type Jukebox::seed() {
    return static_cast<std::minstd_rand::result_type>(
        std::chrono::system_clock::now().time_since_epoch().count());
}

// --- The list ----------------------------------------------------------------

void Jukebox::set_files(MusicFiles files) {
    stop();
    files_ = std::move(files);
    folder_.clear();
    letter_ = 0;
    game_folder_ = false;
    list({});
}

void Jukebox::open(const JukeboxOptions& options) {
    focus_ = Focus::kTracks;
    button_ = kPlayButton;
    const std::size_t cursor = cursor_;
    list(options); // where it was the last time
    cursor_ = std::min(cursor, rows_.empty() ? 0u : rows_.size() - 1u);
}

Jukebox::Kind Jukebox::kind(std::uint32_t id) const {
    return id >= file_count() ? Kind::kGame : is_mp3(files_->files[id]) ? Kind::kMp3
                                                                     : Kind::kChipTune;
}

bool Jukebox::shown(std::uint32_t id, JukeboxShow show) const {
    switch (show) {
    case JukeboxShow::kChipTunes: return kind(id) == Kind::kChipTune;
    case JukeboxShow::kMp3: return kind(id) == Kind::kMp3;
    case JukeboxShow::kGame: return kind(id) == Kind::kGame;
    case JukeboxShow::kFavorites:
        return id < file_count() && favorites_.count(files_->files[id]) != 0u;
    default: return true;
    }
}

bool Jukebox::by_folder(const JukeboxOptions& options) const {
    return options.view == JukeboxView::kFolders && text_.empty()
        && options.show != JukeboxShow::kGame && options.show != JukeboxShow::kFavorites
        && file_count() > 0u;
}

void Jukebox::add_game_tracks(std::vector<Row>& tracks) const {
    for (std::size_t track = 0; track < kTrackCount; ++track) {
        if (contains_text(game_track(static_cast<int>(track)).name, text_)) {
            tracks.push_back({Row::Type::kTrack, static_cast<std::uint32_t>(file_count() + track)});
        }
    }
}

// The tracks of the list, before letters divide them.  folders gets the folders beside
// them, unless it is nullptr.
std::vector<Jukebox::Row> Jukebox::find_tracks(const JukeboxOptions& options,
                                               std::vector<Row>* folders) const {
    std::vector<Row> tracks;
    const bool game = picking_ == Picking::kNo
        && (options.show == JukeboxShow::kAll || options.show == JukeboxShow::kGame);
    if (!by_folder(options)) {
        for (std::size_t place = 0; place < file_count(); ++place) {
            const std::uint32_t id = files_->by_title[place];
            if (shown(id, options.show)
                && (text_.empty() || contains_text(files_->files[id], text_))) {
                tracks.push_back({Row::Type::kTrack, id});
            }
        }
        if (game) {
            add_game_tracks(tracks);
        }
        return tracks;
    }
    if (game_folder_) {
        add_game_tracks(tracks);
        return tracks;
    }
    if (folders != nullptr && game && folder_.empty()) {
        folders->push_back({Row::Type::kGameFolder, static_cast<std::uint32_t>(file_count()),
                            kTrackCount});
    }
    // All that is in a folder stands together.
    const std::vector<std::string>& files = files_->files;
    const auto inside = [&](std::size_t index, const std::string& folder) {
        return index < files.size() && starts_with(files[index], folder);
    };
    std::size_t index = 0;
    while (index < files.size() && !inside(index, folder_)) {
        ++index;
    }
    while (inside(index, folder_)) {
        const std::size_t slash = files[index].find('/', folder_.size());
        if (slash == std::string::npos) {
            if (const auto id = static_cast<std::uint32_t>(index); shown(id, options.show)) {
                tracks.push_back({Row::Type::kTrack, id});
            }
            ++index;
            continue;
        }
        const std::string folder = files[index].substr(0, slash + 1u);
        Row row{Row::Type::kFolder, static_cast<std::uint32_t>(index)};
        for (; inside(index, folder); ++index) {
            row.count += shown(static_cast<std::uint32_t>(index), options.show) ? 1u : 0u;
        }
        if (folders != nullptr && row.count > 0u) {
            folders->push_back(row);
        }
    }
    return tracks;
}

void Jukebox::list(const JukeboxOptions& options) {
    std::vector<Row> folders;
    const std::vector<Row> tracks = find_tracks(options, &folders);
    const bool letters = text_.empty() && tracks.size() > kLongList;
    if (!letters) {
        letter_ = 0;
    }
    rows_.clear();
    if (letter_ != 0 || (by_folder(options) && (game_folder_ || !folder_.empty()))) {
        rows_.push_back({Row::Type::kUp, 0u});
    }
    add_choices();
    if (letter_ == 0) {
        rows_.insert(rows_.end(), folders.begin(), folders.end());
    }
    if (letters && letter_ == 0) {
        std::uint32_t counts[kLetters.size()] = {};
        for (const Row& track : tracks) {
            ++counts[kLetters.find(initial(track))];
        }
        for (std::size_t letter = 0; letter < kLetters.size(); ++letter) {
            if (counts[letter] > 0u) {
                rows_.push_back({Row::Type::kLetter, static_cast<unsigned char>(kLetters[letter]),
                                 counts[letter]});
            }
        }
    } else {
        for (const Row& track : tracks) {
            if (letter_ == 0 || initial(track) == letter_) {
                rows_.push_back(track);
            }
        }
    }
    track_count_ = 0;
    for (const Row& row : rows_) {
        track_count_ += row.type == Row::Type::kTrack ? 1u
            : row.type == Row::Type::kAnyFile ? 0u : row.count;
    }
    const auto first = std::find_if(rows_.begin(), rows_.end(), [](const Row& row) {
        return row.type == Row::Type::kFolder || row.type == Row::Type::kLetter
            || row.type == Row::Type::kTrack || row.type == Row::Type::kGameFolder;
    });
    cursor_ = first == rows_.end() ? 0u : static_cast<std::size_t>(first - rows_.begin());
    show_current();
}

// Rows for more than one file, before the folders.
void Jukebox::add_choices() {
    if (picking_ == Picking::kNo || letter_ != 0 || !text_.empty()) {
        return;
    }
    if (picking_ == Picking::kMusic && folder_.empty()) {
        rows_.push_back({Row::Type::kOriginal, 0u});
        rows_.push_back({Row::Type::kAnyFavorite, 0u});
    }
    std::uint32_t first = 0;
    std::uint32_t count = 0;
    for (std::size_t index = 0; index < file_count(); ++index) {
        if (starts_with(files_->files[index], folder_)) {
            first = count++ == 0u ? static_cast<std::uint32_t>(index) : first;
        }
    }
    if (count > 0u) {
        rows_.push_back({Row::Type::kAnyFile, first, count});
    }
}

bool Jukebox::pick(MusicChoice& choice) const {
    if (picking_ == Picking::kNo || focus_ != Focus::kTracks || cursor_ >= rows_.size()) {
        return false;
    }
    const Row& row = rows_[cursor_];
    const std::string folder = folder_.empty() ? std::string(kWholeFolder) : folder_;
    switch (row.type) {
    case Row::Type::kOriginal: choice = {}; return true;
    case Row::Type::kAnyFavorite: choice = {kFavoritesChoice, 0}; return true;
    case Row::Type::kAnyFile: choice = {folder, 0}; return true;
    case Row::Type::kTrack: {
        const std::string& file = files_->files[row.id];
        if (picking_ == Picking::kFolder) {
            const std::size_t name = file.rfind('/') + 1u;
            choice = {name == 0u ? std::string(kWholeFolder) : file.substr(0, name), 0};
        } else {
            // With the song that was found by listening
            choice = {file, is_current(row) ? current_.number.song : 0};
        }
        return true;
    }
    default: return false;
    }
}

// Put the cursor on the track that plays, if the list has it.
void Jukebox::show_current() {
    const auto found = std::find_if(rows_.begin(), rows_.end(),
                                    [this](const Row& row) { return is_current(row); });
    if (found != rows_.end()) {
        cursor_ = static_cast<std::size_t>(found - rows_.begin());
    }
}

std::string Jukebox::row_name(const Row& row) const {
    switch (row.type) {
    case Row::Type::kUp:
        return letter_ != 0 ? folder_ + letter_
            : game_folder_ ? std::string(kGameFolder) : folder_.substr(0, folder_.size() - 1u);
    case Row::Type::kLetter: return std::string(1u, static_cast<char>(row.id));
    case Row::Type::kGameFolder: return kGameFolder;
    case Row::Type::kFolder: {
        const std::string& file = files_->files[row.id];
        return file.substr(folder_.size(), file.find('/', folder_.size()) - folder_.size());
    }
    case Row::Type::kOriginal: return "THE GAME'S OWN MUSIC";
    case Row::Type::kAnyFavorite: return "ANY FAVORITE";
    case Row::Type::kAnyFile:
        return folder_.empty() ? "ANY FILE OF THE MUSIC FOLDER" : "ANY FILE IN THIS FOLDER";
    case Row::Type::kTrack: break;
    }
    return row.id < file_count() ? music_title(files_->files[row.id])
                                 : game_track(static_cast<int>(row.id - file_count())).name;
}

char Jukebox::initial(const Row& row) const {
    const std::string name = row_name(row);
    const char first = name.empty() ? ' ' : name.front();
    const char big = static_cast<char>(first >= 'a' && first <= 'z' ? first - 'a' + 'A' : first);
    return big >= 'A' && big <= 'Z' ? big : '#';
}

void Jukebox::jump(int direction) {
    if (rows_.empty()) {
        return;
    }
    focus_ = Focus::kTracks;
    // Folders and tracks have an alphabet each.
    const auto same = [this](std::size_t one, std::size_t other) {
        if (rows_[one].type != rows_[other].type) {
            return false;
        }
        return letter_ == 0 ? initial(rows_[one]) == initial(rows_[other])
            : compare_text(row_name(rows_[one]).substr(0, 2), row_name(rows_[other]).substr(0, 2))
                == 0;
    };
    const std::size_t reach = letter_ == 0 ? rows_.size() : kLongestJump;
    const std::size_t last = std::min(rows_.size() - 1u, cursor_ + reach);
    const std::size_t first = cursor_ > reach ? cursor_ - reach : 0u;
    if (direction > 0) {
        std::size_t row = cursor_;
        while (row < last && same(row, cursor_)) {
            ++row;
        }
        cursor_ = row;
        return;
    }
    // To the start of this letter, or from there to the start of the one before.
    if (cursor_ > 0u && !same(cursor_ - 1u, cursor_)) {
        --cursor_;
    }
    while (cursor_ > first && same(cursor_ - 1u, cursor_)) {
        --cursor_;
    }
}

void Jukebox::jump_page(int direction) {
    if (rows_.empty()) {
        return;
    }
    focus_ = Focus::kTracks;
    cursor_ = direction > 0 ? std::min(cursor_ + kJukeboxRows, rows_.size() - 1u)
                            : cursor_ - std::min(cursor_, kJukeboxRows);
}

void Jukebox::enter(const JukeboxOptions& options, std::size_t row) {
    const Row entered = rows_[row];
    if (entered.type == Row::Type::kLetter) {
        letter_ = static_cast<char>(entered.id);
        list(options);
        return;
    }
    if (entered.type == Row::Type::kUp) {
        (void)leave_folder(options);
        return;
    }
    game_folder_ = entered.type == Row::Type::kGameFolder;
    if (!game_folder_) {
        folder_ += row_name(entered) + "/";
    }
    list(options);
}

bool Jukebox::leave_folder(const JukeboxOptions& options) {
    if (rows_.empty() || rows_.front().type != Row::Type::kUp) {
        return false; // this is the top
    }
    if (const char letter = std::exchange(letter_, char{}); letter != 0) {
        list(options);
        const auto group = std::find_if(rows_.begin(), rows_.end(), [letter](const Row& row) {
            return row.type == Row::Type::kLetter && row.id == static_cast<unsigned char>(letter);
        });
        cursor_ = static_cast<std::size_t>(group - rows_.begin());
        focus_ = Focus::kTracks;
        return true;
    }
    const std::string left = folder_;
    const bool game = std::exchange(game_folder_, false);
    if (!game) {
        const std::size_t slash = folder_.rfind('/', folder_.size() - 2u);
        folder_.erase(slash == std::string::npos ? 0u : slash + 1u);
    }
    list(options);
    const auto found = std::find_if(rows_.begin(), rows_.end(), [&](const Row& row) {
        return game ? row.type == Row::Type::kGameFolder
                    : row.type == Row::Type::kFolder && starts_with(files_->files[row.id], left);
    });
    cursor_ = found == rows_.end() ? 0u : static_cast<std::size_t>(found - rows_.begin());
    focus_ = Focus::kTracks;
    return true;
}

void Jukebox::find(const JukeboxOptions& options, const std::string& text) {
    text_ = text;
    letter_ = 0;
    list(options);
    if (!text_.empty() && !rows_.empty()) {
        focus_ = Focus::kTracks;
    }
}

// --- Keys --------------------------------------------------------------------

void Jukebox::move(int direction) {
    if (focus_ == Focus::kTracks) {
        if (direction < 0 && cursor_ == 0u) {
            focus_ = can_find_ ? Focus::kFind : Focus::kOrder;
        } else if (direction < 0) {
            --cursor_;
        } else if (cursor_ + 1u < rows_.size()) {
            ++cursor_;
        }
        return;
    }
    focus_ = static_cast<Focus>(std::max(static_cast<int>(focus_) + direction, 0));
    if (focus_ == Focus::kFind && !can_find_) {
        focus_ = direction > 0 ? Focus::kTracks : Focus::kOrder;
    }
}

void Jukebox::adjust(JukeboxOptions& options, int direction) {
    switch (focus_) {
    case Focus::kButtons:
        button_ = std::clamp(button_ + direction, 0, kButtonCount - 1);
        break;
    case Focus::kShow:
    case Focus::kView:
        if (focus_ == Focus::kShow) {
            options.show = step(options.show, direction);
        } else {
            options.view = step(options.view, direction);
            letter_ = 0;
        }
        list(options);
        if (playing_ >= 0) {
            queue_list();
        }
        break;
    case Focus::kOrder:
        options.order = step(options.order, direction);
        break;
    case Focus::kFind:
        find(options, "");
        break;
    case Focus::kTracks:
        if (direction > 0 && cursor_ < rows_.size()
            && (rows_[cursor_].count > 0u || picking_ != Picking::kNo)) {
            play(options, cursor_);
        } else if (picking_ != Picking::kNo) {
            stop();
        } else {
            skip(options, direction);
        }
        break;
    }
}

void Jukebox::activate(const JukeboxOptions& options) {
    if (focus_ == Focus::kButtons) {
        if (button_ == kPlayButton) {
            toggle(options);
        } else {
            skip(options, button_ == kBackButton ? -1 : 1);
        }
    } else if (focus_ == Focus::kTracks && cursor_ < rows_.size()) {
        if (rows_[cursor_].type != Row::Type::kTrack) {
            enter(options, cursor_);
        } else if (is_current(rows_[cursor_])) {
            toggle(options);
        } else {
            play(options, cursor_);
        }
    }
}

bool Jukebox::is_favorite(const Row& row) const {
    return row.type == Row::Type::kTrack && row.id < file_count()
        && favorites_.count(files_->files[row.id]) != 0u;
}

bool Jukebox::toggle_favorite(const JukeboxOptions& options) {
    const bool on_file = focus_ == Focus::kTracks && cursor_ < rows_.size()
        && rows_[cursor_].type == Row::Type::kTrack && rows_[cursor_].id < file_count();
    const std::string file = on_file ? files_->files[rows_[cursor_].id]
        : playing_ >= 0 && focus_ != Focus::kTracks ? current_.choice.file : std::string();
    if (file.empty()) {
        return false;
    }
    if (favorites_.erase(file) == 0u) {
        favorites_.insert(file);
    }
    if (options.show == JukeboxShow::kFavorites) {
        const std::size_t cursor = cursor_;
        list(options);
        cursor_ = std::min(cursor, rows_.empty() ? 0u : rows_.size() - 1u);
    }
    return true;
}

// --- Playing -----------------------------------------------------------------

// song as in MusicChoice, or below 0 for any.
void Jukebox::start(std::uint32_t id, int song) {
    playing_ = static_cast<int>(id);
    current_ = {};
    current_.kind = kind(id);
    if (current_.kind == Kind::kGame) {
        current_.game_track = static_cast<int>(id - file_count());
        current_.name = game_track(current_.game_track).name;
    } else {
        current_.choice = {files_->files[id], song};
        current_.name = music_title(current_.choice.file);
    }
    paused_ = false;
    seconds_ = silence_ = 0.0f;
    ++starts_;
}

void Jukebox::remember() {
    if (playing_ < 0) {
        return;
    }
    history_.push_back({static_cast<std::uint32_t>(playing_), current_.number.song});
    if (history_.size() > kHistory) {
        history_.erase(history_.begin());
    }
}

// What the list shows is what plays from now on.
void Jukebox::queue_list() {
    queue_.clear();
    for (const Row& row : rows_) {
        if (row.type == Row::Type::kTrack) {
            queue_.push_back(row.id);
        }
    }
}

// On a folder: everything in it, also in the folders inside.
void Jukebox::play(const JukeboxOptions& options, std::size_t row) {
    if (row >= rows_.size()) {
        return;
    }
    const Row chosen = rows_[row];
    if (chosen.type == Row::Type::kTrack) {
        queue_list();
    } else if (chosen.type == Row::Type::kUp || chosen.type == Row::Type::kOriginal
               || chosen.type == Row::Type::kAnyFavorite) {
        return;
    } else if (chosen.type == Row::Type::kLetter) {
        queue_.clear();
        for (const Row& track : find_tracks(options, nullptr)) {
            if (initial(track) == static_cast<char>(chosen.id)) {
                queue_.push_back(track.id);
            }
        }
    } else {
        queue_.clear();
        const std::string folder = chosen.type == Row::Type::kFolder
            ? folder_ + row_name(chosen) + "/"
            : chosen.type == Row::Type::kAnyFile ? folder_ : std::string();
        const std::size_t end = chosen.type == Row::Type::kGameFolder
            ? file_count() + kTrackCount : file_count();
        for (std::size_t id = chosen.id; id < end; ++id) {
            if (id < file_count() && !starts_with(files_->files[id], folder)) {
                break;
            }
            if (shown(static_cast<std::uint32_t>(id), options.show)) {
                queue_.push_back(static_cast<std::uint32_t>(id));
            }
        }
    }
    if (queue_.empty()) {
        return;
    }
    remember();
    failures_ = 0;
    start(chosen.type == Row::Type::kTrack ? chosen.id : queue_.front(), 0);
}

void Jukebox::toggle(const JukeboxOptions& options) {
    if (playing_ < 0) {
        play(options, cursor_);
    } else {
        paused_ = !paused_;
    }
}

void Jukebox::skip(const JukeboxOptions& options, int direction) {
    if (playing_ < 0 || queue_.empty()) {
        play(options, cursor_);
        return;
    }
    if (direction < 0 && seconds_ > kRestartSeconds) {
        start(static_cast<std::uint32_t>(playing_), current_.number.song);
        return;
    }
    if (options.order == JukeboxOrder::kShuffle) {
        if (direction < 0) {
            if (!history_.empty()) {
                const Played last = history_.back();
                history_.pop_back();
                start(last.id, last.song);
            }
        } else {
            const auto size = queue_.size();
            std::uint32_t id = 0;
            do {
                id = queue_[std::uniform_int_distribution<std::size_t>(0u, size - 1u)(generator_)];
            } while (size > 1u && playing_ == static_cast<int>(id));
            remember();
            start(id, -1 - static_cast<int>(generator_() % 5040u));
        }
        show_current();
        return;
    }
    // The songs of a file come one after the other, then the next file.
    const int song = current_.number.song + direction;
    if (song >= 1 && song <= current_.number.songs) {
        start(static_cast<std::uint32_t>(playing_), song);
        return;
    }
    const auto found = std::find(queue_.begin(), queue_.end(), static_cast<std::uint32_t>(playing_));
    const std::size_t count = queue_.size();
    const std::size_t place = static_cast<std::size_t>(found - queue_.begin());
    // A track that is not in the list any more goes on with the list's first one.
    start(queue_[found == queue_.end() ? 0u : (place + (direction > 0 ? 1u : count - 1u)) % count],
          direction > 0 ? 1 : 0);
    show_current();
}

void Jukebox::stop() {
    playing_ = -1;
    paused_ = false;
    seconds_ = 0.0f;
    history_.clear();
}

void Jukebox::advance(const JukeboxOptions& options, float seconds, bool silent, bool over) {
    if (playing_ < 0 || paused_) {
        return;
    }
    const bool repeat = options.order == JukeboxOrder::kRepeatOne;
    const bool chip = current_.kind != Kind::kMp3;
    seconds_ += seconds;
    silence_ = silent ? silence_ + seconds : 0.0f;
    if (over && seconds_ <= seconds) { // it did not even start
        if (++failures_ >= static_cast<int>(std::min(queue_.size(), kMostFailures)) || repeat) {
            stop();
            return;
        }
    } else if (!silent) {
        failures_ = 0;
    }
    const bool ended = over || (chip && silence_ >= kSilenceSeconds)
        || (chip && !repeat && seconds_ >= kChipTuneSeconds + kFadeSeconds);
    if (!ended) {
        return;
    }
    if (repeat) {
        start(static_cast<std::uint32_t>(playing_), current_.number.song);
    } else {
        skip(options, 1);
    }
}

float Jukebox::gain(const JukeboxOptions& options) const {
    if (playing_ < 0 || options.order == JukeboxOrder::kRepeatOne || current_.kind == Kind::kMp3) {
        return 1.0f;
    }
    return std::clamp((kChipTuneSeconds + kFadeSeconds - seconds_) / kFadeSeconds, 0.0f, 1.0f);
}

const char* jukebox_show_name(JukeboxShow show) {
    switch (show) {
    case JukeboxShow::kAll: return "EVERYTHING";
    case JukeboxShow::kChipTunes: return "CHIP TUNES";
    case JukeboxShow::kMp3: return "MP3";
    case JukeboxShow::kGame: return "RECCA";
    case JukeboxShow::kFavorites: return "FAVORITES";
    case JukeboxShow::kCount: break;
    }
    return "?";
}

const char* jukebox_order_name(JukeboxOrder order) {
    switch (order) {
    case JukeboxOrder::kList: return "AS LISTED";
    case JukeboxOrder::kShuffle: return "SHUFFLE";
    case JukeboxOrder::kRepeatOne: return "REPEAT ONE";
    case JukeboxOrder::kCount: break;
    }
    return "?";
}

const char* jukebox_view_name(JukeboxView view) {
    return view == JukeboxView::kFolders ? "FOLDERS" : "A TO Z";
}

std::set<std::string> load_favorites(const std::string& path) {
    std::set<std::string> result;
    std::FILE* const file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return result;
    }
    std::string line;
    for (int c = std::fgetc(file); ; c = std::fgetc(file)) {
        if (c != EOF && c != '\n' && c != '\r') {
            line += static_cast<char>(c);
            continue;
        }
        if (!line.empty()) {
            result.insert(std::exchange(line, {}));
        }
        if (c == EOF) {
            break;
        }
    }
    std::fclose(file);
    return result;
}

bool save_favorites(const std::string& path, const std::set<std::string>& favorites) {
    std::FILE* const file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) {
        return false;
    }
    bool good = true;
    for (const std::string& name : favorites) {
        good = std::fprintf(file, "%s\n", name.c_str()) > 0 && good;
    }
    return std::fclose(file) == 0 && good;
}

} // namespace recca::platform
