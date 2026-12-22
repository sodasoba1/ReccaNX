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
}

void MusicPlayer::prepare_game_tracks(const PrgRom& prg, const ChrImage& chr) {
    if (game_tracks_ == nullptr) {
        game_tracks_ = std::make_unique<GameTrackPlayer>(prg, chr);
    }
}

void MusicPlayer::forget_game_tracks() {
    stop();
    game_tracks_.reset();
}

void MusicPlayer::stop() {
    track_ = -1;
    stream_ = nullptr;
    close_file();
    name_.clear();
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
        if (song_.songs > 1) {
            name_ += " #" + std::to_string(song_.song);
        }
        return;
    }
    broken_ = playing_.file;
    close_file();
    name_ = track_ >= 0 ? game_track(track_).name : "";
    constexpr int kMostTries = 4;
    if (track_ >= 0 && choice_.file.empty() && tries_ < kMostTries) {
        play_random(track_);
    }
}

void MusicPlayer::finish_opening() {
    while (opening_) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        check_opening();
    }
}

void MusicPlayer::play_file(const MusicChoice& choice, bool loop) {
    playing_ = choice;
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

// Every file and every looping track of the game has the same chance; in a file with
// more songs, every song has.  The same file or track does not come twice in a row.
void MusicPlayer::play_random(int track) {
    const auto random_below = [this](std::size_t count) {
        return std::uniform_int_distribution<std::size_t>(0u, count - 1u)(generator_);
    };
    std::vector<int> tracks;
    if (random_ != RandomMusic::kFiles && game_tracks_ != nullptr) {
        for (int index = 0; index < kTrackCount; ++index) {
            if (game_track(index).loops) {
                tracks.push_back(index);
            }
        }
    }
    const std::size_t files = random_ == RandomMusic::kGameTracks || files_ == nullptr ? 0u : files_->files.size();
    const std::size_t count = files + tracks.size();
    if (count == 0u) {
        return;
    }
    std::size_t pick = random_below(count);
    if (pick == last_pick_) {
        pick = (pick + 1u) % count;
    }
    last_pick_ = pick;
    if (pick >= files) {
        if (tracks[pick - files] != track) {
            play_game_track(tracks[pick - files]);
        }
        return;
    }
    ++tries_; // check_opening() tries again if the file turns out to be broken
    constexpr std::size_t kSongs = 5040u; // the most an NSF file has is 255
    play_file(MusicChoice{files_->files[pick], -1 - static_cast<int>(random_below(kSongs))},
              true);
}

bool MusicPlayer::follow(int track, std::uint32_t starts, const MusicChoice& choice,
                         RandomMusic random) {
    if (track == track_ && starts == starts_ && choice == choice_ && random == random_) {
        check_opening();
        return opening_ || stream_ != nullptr;
    }
    stop();
    tries_ = 0;
    track_ = track;
    starts_ = starts;
    choice_ = choice;
    random_ = random;
    if (track >= 0) {
        name_ = game_track(track).name;
        if (!choice.file.empty()) {
            play_file(choice, game_track(track).loops);
        } else if (random != RandomMusic::kOff && game_track(track).loops) {
            play_random(track);
        }
    }
    return opening_ || stream_ != nullptr;
}

void MusicPlayer::play(const MusicChoice& choice) {
    stop();
    play_file(choice, false);
}

bool MusicPlayer::render(std::vector<float>& samples, std::size_t frames) {
    samples.assign(frames * 2u, 0.0f);
    check_opening();
    if (opening_) {
        return true;
    }
    if (stream_ == nullptr) {
        return false;
    }
    stream_->set_channel_options(channel_options_);
    return stream_->render(samples.data(), frames);
}

} // namespace recca::platform
