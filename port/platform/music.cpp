#include "platform/music.hpp"

#include "audio/mp3.hpp"
#include "audio/nsf.hpp"
#include "platform/rom_data.hpp"
#include "runtime/dispatch.hpp"

#include <algorithm>
#include <chrono>
#include <thread>
#include <cstdio>
#include <iterator>
#include <utility>

namespace recca::platform {
namespace {

constexpr GameTrack kTracks[] = {
    {1, true, "AD 2302", "UNUSED: MADE FOR THE OPENING"},
    {2, true, "RECCA", "TITLE SCREEN, AREA 7"},
    {3, true, "JETTER", "STAGE 1, AREA 5"},
    {4, true, "M.O.M.", "STAGE 1 SECOND HALF, AREA 3"},
    {5, true, "HYDE", "STAGE 2, AREA 6"},
    {6, true, "HEINER", "SCORE ATTACK, TIME ATTACK"},
    {7, true, "ELM-39", "STAGES 3 AND 4"},
    {8, true, "GELGOOG", "SCORE ATTACK SECOND HALF"},
    {9, true, "TERA", "AREA 2"},
    {10, true, "DEEPSPACE", "AREA 4"},
    {11, true, "CRISIS", "BOSSES"},
    {12, true, "BOTSUNE", "FINAL BOSS"},
    {13, true, "DEATH-TROY", "ENDING"},
    {14, false, "OVER", "GAME OVER"},
    {15, true, "D.A.D.", "AREA 1"},
    {16, true, "LOVIN' YOU", "SOUND TEST"},
    {17, true, "DREAMIN' YOU", "SOUND TEST"},
    {40, true, "THROBBIN' YOU", "SOUND TEST"},
    {18, false, "STAGE CLEAR", "AFTER A STAGE"},
    {20, false, "GAME START", "START OF A GAME"},
    {36, false, "TIME UP", "WHEN THE TIME RUNS OUT"},
    {38, false, "LOGO SCREEN", "UNUSED LOGO SCREEN"},
};
static_assert(std::size(kTracks) == kTrackCount);

constexpr std::uint32_t kSettleFrames = 200u; // until the sound test waits for input

std::vector<std::uint8_t> read_file(const std::string& path) {
    std::vector<std::uint8_t> data;
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return data;
    }
    std::uint8_t buffer[4096];
    std::size_t size = 0;
    while ((size = std::fread(buffer, 1, sizeof(buffer), file)) > 0u) {
        data.insert(data.end(), buffer, buffer + size);
    }
    std::fclose(file);
    return data;
}

} // namespace

const GameTrack& game_track(int index) {
    return kTracks[std::clamp(index, 0, kTrackCount - 1)];
}

int track_index(std::uint8_t id) {
    const auto found = std::find_if(std::begin(kTracks), std::end(kTracks),
                                    [id](const GameTrack& track) { return track.id == id; });
    return found == std::end(kTracks) ? -1 : static_cast<int>(found - std::begin(kTracks));
}

std::string choice_title(const MusicChoice& choice) {
    return choice.file.empty() ? "ORIGINAL"
        : choice.is_favorites() ? "ANY FAVORITE"
        : choice.file == kWholeFolder ? "ANY FILE"
        : choice.is_folder() ? "FOLDER " + choice.file.substr(0, choice.file.size() - 1u)
        : music_title(choice.file);
}

std::unique_ptr<recca::MusicStream> open_music(const std::string& path, int song, bool loop,
                                               SongNumber& number) {
    number = {};
    if (is_mp3(path)) {
        return recca::open_mp3(path, loop);
    }
    const std::vector<std::uint8_t> file = read_file(path);
    recca::NsfHeader header;
    if (!recca::NsfHeader::parse(file.data(), file.size(), header)) {
        return nullptr;
    }
    number.songs = header.songs;
    number.song = song == 0 ? header.first_song
        : song < 0 ? 1 + -(song + 1) % header.songs : std::min(song, header.songs);
    return recca::NsfPlayer::create(file, number.song);
}

GameTrackPlayer::GameTrackPlayer(const PrgRom& prg, const ChrImage& chr)
    : machine_(std::make_unique<Machine>()) {
    machine_->prg = prg;
    machine_->chr = chr;
    BootOptions options;
    options.mode = StartMode::kSoundTest;
    boot_game(*machine_, options, nullptr);
    const std::uint32_t ready = machine_->frame + kSettleFrames;
    while (machine_->frame < ready) {
        run_block(*machine_);
    }
    machine_->audio_enabled = true;
}

void GameTrackPlayer::start(int track) {
    machine_->ram[0] = game_track(track).id; // the sound driver's request
    ready_.clear();
    used_ = 0;
}

bool GameTrackPlayer::render(float* samples, std::size_t frames) {
    for (std::size_t frame = 0; frame < frames; ++frame) {
        while (used_ == ready_.size()) {
            const std::uint32_t before = machine_->frame;
            while (machine_->frame == before) {
                run_block(*machine_);
            }
            ready_ = machine_->apu.take_stereo();
            used_ = 0;
        }
        samples[2u * frame] = ready_[used_++];
        samples[2u * frame + 1u] = ready_[used_++];
    }
    return true;
}

void GameTrackPlayer::set_channel_options(const ChannelOptions& options) {
    machine_->apu.set_channel_options(options);
}

MusicPlayer::MusicPlayer()
    : generator_(static_cast<std::minstd_rand::result_type>(
          std::chrono::system_clock::now().time_since_epoch().count())) {}

void MusicPlayer::set_files(MusicFiles files) {
    files_ = std::move(files);
    pool_known_ = false;
}

void MusicPlayer::set_favorites(const std::set<std::string>& favorites) {
    favorites_.assign(favorites.begin(), favorites.end());
    pool_known_ = false;
}

void MusicPlayer::prepare_game_tracks(const PrgRom& prg, const ChrImage& chr) {
    if (game_tracks_ == nullptr) {
        game_tracks_ = std::make_unique<GameTrackPlayer>(prg, chr);
        pool_known_ = false;
    }
}

void MusicPlayer::forget_game_tracks() {
    stop();
    game_tracks_.reset();
    pool_known_ = false;
}

void MusicPlayer::stop() {
    track_ = -1;
    stream_ = nullptr;
    close_file();
    name_.clear();
    history_.clear();
    wanted_ = false;
}

void MusicPlayer::close_file() {
    opening_ = false;
    if (file_ != nullptr) {
        loader_.post([file = std::move(file_)]() mutable { file.reset(); });
    }
}

void MusicPlayer::check_opening() {
    if (!opening_ || !file_->opened) {
        return;
    }
    opening_ = false;
    stream_ = file_->stream.get();
    if (stream_ != nullptr) {
        song_ = file_->number;
        playing_.file.song = song_.song; // was "any" for a random one
        if (song_.songs > 1) {
            name_ += " #" + std::to_string(song_.song);
        }
        return;
    }
    broken_ = playing_.file.file;
    if (track_ >= 0) {
        go_on();
        return;
    }
    close_file();
    name_.clear();
}

void MusicPlayer::finish_opening() {
    while (opening_) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        check_opening();
    }
}

void MusicPlayer::play_file(const MusicChoice& choice, bool loop) {
    close_file();
    stream_ = nullptr;
    opening_ = true;
    file_ = std::make_shared<File>();
    song_ = {};
    const std::string path =
        join_path(files_ == nullptr ? std::string() : files_->directory, choice.file);
    loader_.post([file = file_, path, song = choice.song, loop] {
        file->stream = open_music(path, song, loop, file->number);
        file->opened = true;
    });
    name_ = music_title(choice.file);
}

void MusicPlayer::play_game_track(int track) {
    name_ = game_track(track).name;
    if (game_tracks_ != nullptr) {
        game_tracks_->start(track);
        stream_ = game_tracks_.get();
    }
}

// While the game plays a track.
void MusicPlayer::start(const Tune& tune) {
    playing_ = tune;
    seconds_ = silence_ = 0.0f;
    sounded_ = false;
    if (!tune.file.file.empty()) {
        play_file(tune.file, game_track(track_).loops && !rules_.another);
        return;
    }
    close_file();
    stream_ = nullptr;
    song_ = {};
    name_ = game_track(track_).name;
    if (tune.game_track >= 0 && tune.game_track != track_) {
        play_game_track(tune.game_track);
    }
}

MusicPlayer::List MusicPlayer::list_for_track() const {
    return choice_.is_folder() ? List{RandomMusic::kFolder, choice_.file}
        : choice_.is_favorites() ? List{RandomMusic::kFavorites}
        : choice_.is_one_file() || !game_track(track_).loops ? List{}
        : List{rules_.random, rules_.random == RandomMusic::kFolder ? rules_.folder : ""};
}

// Where another tune comes from when the track has only one, or only the original.
MusicPlayer::List MusicPlayer::list_for_skip() const {
    const List list = list_for_track();
    return list.kind != RandomMusic::kOff ? list
        : List{favorites_.empty() ? RandomMusic::kFiles : RandomMusic::kFavorites};
}

void MusicPlayer::fill_pool(const List& list) {
    if (pool_known_ && list == list_) {
        return;
    }
    list_ = list;
    pool_known_ = true;
    pool_.clear();
    last_pick_ = static_cast<std::uint32_t>(-1);
    const std::size_t files = files_ == nullptr ? 0u : files_->files.size();
    if (list.kind == RandomMusic::kFavorites) {
        for (std::size_t i = 0; i < favorites_.size(); ++i) {
            pool_.push_back(static_cast<std::uint32_t>(i));
        }
        return;
    }
    const std::string folder = list.folder == kWholeFolder ? std::string() : list.folder;
    for (std::size_t i = 0; list.kind != RandomMusic::kGameTracks && i < files; ++i) {
        if (files_->files[i].compare(0, folder.size(), folder) == 0) {
            pool_.push_back(static_cast<std::uint32_t>(i));
        }
    }
    const bool game = list.kind == RandomMusic::kGameTracks || list.kind == RandomMusic::kBoth;
    for (int index = 0; game && game_tracks_ != nullptr && index < kTrackCount; ++index) {
        if (game_track(index).loops) {
            pool_.push_back(static_cast<std::uint32_t>(files) + static_cast<std::uint32_t>(index));
        }
    }
}

// Everything in the list has the same chance; in a file with more songs, every song has.
// The same one does not come twice in a row.  False if the list is empty.
bool MusicPlayer::start_random(const List& list) {
    fill_pool(list);
    wanted_ = pool_.empty();
    if (wanted_) {
        return false;
    }
    std::size_t pick =
        std::uniform_int_distribution<std::size_t>(0u, pool_.size() - 1u)(generator_);
    if (pool_[pick] == last_pick_) {
        pick = (pick + 1u) % pool_.size();
    }
    const std::uint32_t id = last_pick_ = pool_[pick];
    const std::size_t files = files_ == nullptr ? 0u : files_->files.size();
    constexpr int kSongs = 5040; // the most an NSF file has is 255
    const int song = -1 - std::uniform_int_distribution<int>(0, kSongs - 1)(generator_);
    if (list.kind == RandomMusic::kFavorites) {
        start({{favorites_[id], song}, -1});
    } else if (id < files) {
        start({{files_->files[id], song}, -1});
    } else {
        start({{}, static_cast<int>(id - files)});
    }
    return true;
}

// The file after this one (or before it, -1) in its folder, around the ends.
MusicPlayer::Tune MusicPlayer::neighbor(const std::string& file, int direction) const {
    const std::size_t name = file.rfind('/') + 1u; // 0 without a folder
    const auto same_folder = [&](const std::string& other) {
        return other.compare(0, name, file, 0, name) == 0 && other.find('/', name) == std::string::npos;
    };
    const int count = files_ == nullptr ? 0 : static_cast<int>(files_->files.size());
    const int at = count == 0 ? -1 : files_->find(file);
    for (const bool anywhere : {false, true}) { // alone in its folder: on to the next one
        for (int step = 1; at >= 0 && step < count; ++step) {
            const int next = (at + direction * step % count + count) % count;
            const std::string& other = files_->files[static_cast<std::size_t>(next)];
            if (anywhere || same_folder(other)) {
                return {{other, 0}, -1};
            }
        }
    }
    return {{file, 0}, -1};
}

bool MusicPlayer::skip(int direction) {
    if (track_ < 0) {
        return false;
    }
    constexpr float kRestartSeconds = 3.0f; // after this, back starts the same one again
    const Tune left = playing_;
    failures_ = 0;
    if (direction < 0) {
        if (seconds_ > kRestartSeconds || history_.empty()) {
            start(left);
            return true;
        }
        const Tune last = history_.back();
        history_.pop_back();
        start(last);
        return true;
    }
    if (!opening_ && !left.file.file.empty() && song_.song < song_.songs) {
        start({{left.file.file, song_.song + 1}, -1});
    } else if (choice_.is_one_file() && !left.file.file.empty()) {
        start(neighbor(left.file.file, 1));
    } else if (!start_random(list_for_skip())) {
        return false;
    }
    constexpr std::size_t kLongest = 100u;
    if (history_.size() == kLongest) {
        history_.erase(history_.begin());
    }
    history_.push_back(left);
    return true;
}

// The tune is over, or could not be played: what the rules say, and the original after
// too many without a sound.
void MusicPlayer::go_on() {
    constexpr int kMostFailures = 4;
    failures_ = sounded_ ? 0 : failures_ + 1;
    const List list = list_for_track();
    if (failures_ >= kMostFailures || (!sounded_ && list.kind == RandomMusic::kOff)) {
        start({});
        return;
    }
    if (sounded_ && !rules_.another) {
        start(playing_);
        return;
    }
    const int failures = failures_;
    if (list.kind != RandomMusic::kOff) {
        if (!start_random(list)) {
            start({});
        }
    } else {
        (void)skip(1);
    }
    failures_ = failures;
}

bool MusicPlayer::follow(int track, std::uint32_t starts, const MusicChoice& choice,
                         const MusicRules& rules) {
    if (track == track_ && starts == starts_ && choice == choice_ && rules == rules_) {
        check_opening();
        if (wanted_ && !pool_known_) { // the files are known now
            (void)start_random(list_for_track());
        }
        return opening_ || stream_ != nullptr;
    }
    stop();
    failures_ = 0;
    track_ = track;
    starts_ = starts;
    choice_ = choice;
    rules_ = rules;
    if (track >= 0) {
        const List list = list_for_track();
        if (choice.is_one_file()) {
            start({choice, -1});
        } else if (list.kind == RandomMusic::kOff || !start_random(list)) {
            start({});
        }
    }
    return opening_ || stream_ != nullptr;
}

void MusicPlayer::play(const MusicChoice& choice) {
    stop();
    playing_ = {choice, -1};
    play_file(choice, false);
}

// Chip tunes have no end, so with another one after them they get a length.
constexpr float kChipTuneSeconds = 150.0f;
constexpr float kFadeSeconds = 5.0f;

bool MusicPlayer::may_end() const {
    return track_ >= 0 && game_track(track_).loops;
}

// The jump from one sound to another becomes a short fade.
void MusicPlayer::smooth_change(std::vector<float>& samples) {
    constexpr float kFall = 0.995f; // for each sample; gone after a hundredth of a second
    for (std::size_t i = 0; i < samples.size(); ++i) {
        samples[i] += tail_[i % 2u];
        tail_[i % 2u] *= kFall;
    }
    if (samples.size() >= 2u) {
        last_ = {samples[samples.size() - 2u], samples[samples.size() - 1u]};
    }
}

bool MusicPlayer::render(std::vector<float>& samples, std::size_t frames) {
    samples.assign(frames * 2u, 0.0f);
    check_opening();
    const recca::MusicStream* const before = rendered_;
    rendered_ = opening_ ? nullptr : stream_;
    if (rendered_ != before) {
        tail_ = last_;
    }
    bool playing = opening_;
    if (rendered_ != nullptr) {
        stream_->set_channel_options(channel_options_);
        playing = stream_->render(samples.data(), frames);
        const float length = static_cast<float>(frames) / static_cast<float>(recca::Apu::kSampleRate);
        const auto range = std::minmax_element(samples.begin(), samples.end());
        const bool silent = samples.empty() || *range.second - *range.first < 0.002f;
        const bool chip = playing_.file.file.empty() || !is_mp3(playing_.file.file);
        seconds_ += length;
        silence_ = silent ? silence_ + length : 0.0f;
        sounded_ = sounded_ || !silent;
        const bool limited = may_end() && rules_.another && chip;
        const float gain = !limited ? 1.0f
            : std::clamp((kChipTuneSeconds + kFadeSeconds - seconds_) / kFadeSeconds, 0.0f, 1.0f);
        for (float& sample : samples) {
            sample *= gain;
        }
        // This much silence means that a chip tune is over; it may start with some, too.
        const float quiet = sounded_ ? 3.0f : 10.0f;
        if (may_end() && (!playing || gain <= 0.0f || (chip && silence_ >= quiet))) {
            go_on();
            playing = true;
        }
    }
    smooth_change(samples);
    return playing;
}

} // namespace recca::platform
