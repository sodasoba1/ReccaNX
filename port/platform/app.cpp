// Shared SDL2 frontend for the desktop and Nintendo Switch builds.
//
// This file owns the frame loop.  Each frame the main thread reads the input
// and runs the game; then one worker thread draws the picture while another
// one synthesizes the sound, and the main thread presents the picture.  It
// never contains ROM data: the user's own Recca.nes is loaded and SHA-256
// checked by platform/rom.cpp.
#include "platform/app.hpp"

#include "platform/audio_output.hpp"
#include "platform/background_writer.hpp"
#include "platform/boot.hpp"
#include "platform/canvas.hpp"
#include "platform/controls.hpp"
#include "platform/game_run.hpp"
#include "platform/random_game.hpp"
#include "platform/records.hpp"
#include "platform/display.hpp"
#include "platform/file_picker.hpp"
#include "platform/game_state.hpp"
#include "platform/hitboxes.hpp"
#include "platform/jukebox_player.hpp"
#include "platform/logger.hpp"
#include "platform/music.hpp"
#include "platform/options.hpp"
#include "platform/overlay.hpp"
#include "platform/preview.hpp"
#include "platform/rom.hpp"
#include "platform/rom_data.hpp"
#include "platform/screens.hpp"
#include "platform/system_fonts.hpp"
#include "platform/viewport.hpp"
#include "platform/worker.hpp"

#include "runtime/dispatch.hpp"
#include "runtime/machine.hpp"
#include "runtime/route.hpp"
#include "runtime/trap.hpp"
#include "video/chr_sheet.hpp"
#include "video/enhanced.hpp"
#include "video/hd_pack.hpp"
#include "video/smoother.hpp"
#include "video/image.hpp"
#include "video/palette.hpp"
#include "video/picture_file.hpp"
#include "video/renderer.hpp"

#include <SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace recca::platform {
namespace {

constexpr int kGameWidth = static_cast<int>(recca::kScreenWidth);
constexpr int kGameHeight = static_cast<int>(recca::kScreenHeight);
constexpr double kTargetFps = 60.0;
constexpr unsigned kSpriteLimit = 8u;
constexpr unsigned kAllSprites = 64u;
constexpr std::uint32_t kLogInterval = 300u;      // frames between state lines
constexpr std::size_t kDemoFlag = 0x7FEu;          // bit 7: the game plays by itself
constexpr int kLateLines = 8;                     // about late frames, between state lines
constexpr std::uint32_t kFpsInterval = 30u;       // frames between FPS updates
constexpr std::uint32_t kScoreSettleFrames = 120u;
constexpr int kMessageFrames = 120;
constexpr int kStartMessageFrames = 240;
constexpr std::size_t kStateText = 600u;          // for describe_game()

bool write_ppm(const std::string& path, const std::uint8_t* rgba, int width, int height) {
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) {
        return false;
    }
    std::vector<std::uint8_t> rgb;
    const std::size_t pixels = static_cast<std::size_t>(width)
        * static_cast<std::size_t>(height);
    rgb.reserve(pixels * 3u);
    for (std::size_t i = 0; i < pixels; ++i) {
        rgb.insert(rgb.end(), rgba + i * 4u, rgba + i * 4u + 3u);
    }
    std::fprintf(file, "P6\n%d %d\n255\n", width, height);
    const bool written = std::fwrite(rgb.data(), 1, rgb.size(), file) == rgb.size();
    return std::fclose(file) == 0 && written;
}

// The runtime traps and SDL report through plain callbacks, so they need a
// global route to the log while run_application() is active.
Logger* active_log = nullptr;

void log_trap(const char* message) {
    if (active_log != nullptr) {
        active_log->error("%s", message);
        if (const Machine* const machine = reported_machine()) {
            char state[kStateText];
            describe_game(*machine, state, sizeof(state));
            active_log->error("game: %s", state);
        }
    }
}

void log_sdl(void*, int, SDL_LogPriority, const char* message) {
    if (active_log != nullptr) {
        active_log->error("SDL: %s", message);
    }
}

struct LogHooks {
    explicit LogHooks(Logger& log) {
        active_log = &log;
        recca::set_trap_handler(log_trap);
        SDL_LogSetOutputFunction(log_sdl, nullptr);
    }
    ~LogHooks() {
        recca::set_trap_handler(nullptr);
        active_log = nullptr;
    }
};

struct SdlSession {
    ~SdlSession() { SDL_Quit(); }
};

// Paces the loop to 60 Hz and measures it.  Time spent in menus is not counted.
class FrameClock {
public:
    explicit FrameClock(bool limit) : limit_(limit), period_(frequency_ / kTargetFps) {
        resume();
    }

    double ms_since(Uint64 start) const {
        return static_cast<double>(SDL_GetPerformanceCounter() - start) * 1000.0
            / frequency_;
    }

    // Start of play, or back from a menu.
    void resume() {
        last_ = SDL_GetPerformanceCounter();
        deadline_ = static_cast<double>(last_) + period_;
    }

    // Wait for the next frame.  for_screen is best, because then the display's queue
    // never fills up and present() never waits.  Without it present() already waited
    // when vsync_paced.
    void wait(bool vsync_paced, const std::function<bool()>& for_screen) {
        if (!limit_) {
            return;
        }
        constexpr int kMaxMisses = 3;
        if (for_screen && screen_misses_ < kMaxMisses) {
            if (for_screen()) {
                screen_misses_ = 0;
                deadline_ = static_cast<double>(SDL_GetPerformanceCounter()) + period_;
                return;
            }
            ++screen_misses_;
        }
        const double now = static_cast<double>(SDL_GetPerformanceCounter());
        const double remaining_ms = (deadline_ - now) * 1000.0 / frequency_;
        if (vsync_paced) {
            // The display waits by itself, except for a few frames after a late one,
            // which fill its queue again.  Waiting here too would leave that queue
            // short, and the next small delay would be seen.
            const bool fast = remaining_ms > 1000.0 / kTargetFps / 2.0;
            fast_frames_ = fast ? fast_frames_ + 1 : 0;
            if (fast_frames_ < kFastFrames) {
                deadline_ = now + period_;
                return;
            }
        }
        if (remaining_ms >= 1.0) {
            SDL_Delay(static_cast<Uint32>(remaining_ms));
        }
        deadline_ += period_;
    }

    // Count one game frame: work_ms until its picture and sound were ready, and
    // draw_ms to show it, which includes waiting for the display.  Returns the time
    // since the frame before if this one is late, otherwise 0.
    double count_frame(double work_ms, double draw_ms) {
        const Uint64 now = SDL_GetPerformanceCounter();
        const double seconds = static_cast<double>(now - last_) / frequency_;
        last_ = now;
        ++frames_;
        elapsed_ += seconds;
        const bool late = limit_ && seconds * kTargetFps > 1.5;
        if (late) {
            ++late_;
            deadline_ = std::max(deadline_, static_cast<double>(now) + period_);
        }
        for (Meter* meter : {&display, &log}) {
            ++meter->frames;
            meter->seconds += seconds;
            meter->worst_work_ms = std::max(meter->worst_work_ms, work_ms);
            meter->worst_draw_ms = std::max(meter->worst_draw_ms, draw_ms);
            meter->worst_frame_ms = std::max(meter->worst_frame_ms, seconds * 1000.0);
        }
        return late ? seconds * 1000.0 : 0.0;
    }

    // Totals since the owner last reset them to Meter{}.
    struct Meter {
        std::uint32_t frames = 0;
        double seconds = 0.0;
        double worst_work_ms = 0.0;
        double worst_draw_ms = 0.0;
        double worst_frame_ms = 0.0;

        double fps() const { return seconds > 0.0 ? frames / seconds : 0.0; }
    };
    Meter display; // for the on-screen counter
    Meter log;     // for the log file

    std::uint64_t frames() const { return frames_; }
    std::uint64_t late() const { return late_; }
    double elapsed() const { return elapsed_; }
    double fps() const {
        return elapsed_ > 0.0 ? static_cast<double>(frames_) / elapsed_ : 0.0;
    }

private:
    double frequency_ = static_cast<double>(SDL_GetPerformanceFrequency());
    bool limit_;
    double period_;
    double deadline_ = 0.0;
    Uint64 last_ = 0;
    std::uint64_t frames_ = 0;
    std::uint64_t late_ = 0;
    static constexpr int kFastFrames = 20; // then the display does not wait at all
    int fast_frames_ = 0;
    int screen_misses_ = 0;
    double elapsed_ = 0.0;
};

// Everything about one run.  Lives on the heap: the Switch homebrew loader
// gives the main thread a fixed 1 MiB stack.
class Frontend {
public:
    Frontend(const AppOptions& options, Logger& log, BackgroundWriter& files)
        : options_(options), log_(log), files_(files),
          browser_(options.browser_directory.empty() ? std::string(".")
                                                     : options.browser_directory),
          clock_(options.pace) {}

    int run();

private:
    enum class Mode { kPicker, kGame, kQuit };

    // Setup
    bool load_assets();
    void load_palettes();
    void load_music();
    void check_music_scan();
    void load_backgrounds();
    void open_audio();
    void log_startup();
    bool start_first_rom();

    // ROM and game start
    bool start_rom(const std::string& path);
    bool start_extracted();
    void load_extracted_sheet(const RomImage& image);
    void start_image(const RomImage& image, const std::string& source);
    BootOptions launch_options() const;
    void boot(const BootOptions& boot_options);
    void apply_chr();
    void apply_palette();
    void apply_background();
    void prepare_music();

    // One pass of the loop
    void handle_events();
    void picker_key(UiKey key);
    void menu_key(UiKey key);
    void run_menu_action(MenuAction action);
    void open_menu();
    void leave_menu();
    void step_game();
    void enter_game();
    bool watch_last_screen(std::uint8_t buttons);
    // Saved states, replays, rewinding and the extra modes
    void begin_recording();
    void use_scores(bool assisted);
    bool resume(const SavedGame& saved);
    void save_slot();
    void load_slot();
    void retry();
    void save_replay();
    void watch_replay();
    void end_replay();
    void find_saved_games();
    void type_random_code();
    void rewind();
    std::uint8_t run_flags() const;
    std::uint8_t player_buttons();
    void watch_records();
    bool random_run() const { return run_.rules().boot.mode == StartMode::kRandom; }
    void start_random(bool same_code);
    void end_random();
    bool watch_game_over();
    void save_settings_text();
    void save_records();
    void show_frame(Uint64 start, bool sound);
    Pill run_pill() const;
    recca::ColorSwap picture_swap() const;
    std::string save_path(const std::string& name) const { return options_.saves_directory + "/" + name; }
    void go_on_to_second_quest();
    void log_frame(double late_ms);
    void update_scores();
    void show_message(const std::string& text, int frames);
    void present_game();
    void start_part(const BootOptions& boot_options);
    void skip_music(int direction);
    void shake();
    struct Shake {
        float heavy = 0.0f; // 0..1
        float light = 0.0f;
        double milliseconds = 0.0;
    };
    void start_shaking(const Shake& shake);
    void end_shaking();
    void send_vibration(float heavy, float light);
    Area game_area() const;
    void draw_grid(const Theme& theme);
    void watch_status_line();
    Display::Lines shown_lines() const;
    std::vector<Pill> overlay_pills(bool samples) const;
    void draw_overlay(const Theme& theme, float elapsed, const Area* status_line);
    void draw_arranging(const Theme& theme);
    Canvas& new_canvas();
    Viewport game_view() const;
    bool covered_line(Area& area) const;
    void choose_smooth_scale();
    Theme theme() const { return Theme(settings_.main_color, settings_.second_color); }
    const Display::Inset* menu_inset();
    void update_listening();
    void log_menu(const char* action);

    std::function<void()> thread_start(HelperThread thread);

    // Worker jobs
    void render_job();
    void audio_job();
    void listen_job();
    void push_listened();
    bool jukebox_key(UiKey key);
    bool manual_key(UiKey key);
    void find_music();
    bool arrange_key(UiKey key);
    bool arranging() const { return menu_.is_open() && menu_.page() == MenuPage::kArrange; }
    bool status_shown() const;
    const PlacedBox* marked_box() const;
    void choose_box(int x, int y);
    void keep_boxes();
    void carry(float x, float y, bool to_line);
    void carry_held(Uint32 now_ms);
    void start_join();
    bool join_key(UiKey key);
    void join_box(std::size_t number);
    void take_out();
    void hold_still();
    void before_detaching(int direction);
    std::vector<float> magnets(const Area& area, bool across) const;
    OverlayPart part_of(const PlacedBox& box) const;
    void draw_small_screen(const Theme& theme, float elapsed, const Area* status_line);
    Toast demo_toast(float elapsed);
    void step_message(float elapsed);

    int finish();

    const AppOptions& options_;
    Logger& log_;
    BackgroundWriter& files_;
    std::string broken_music_; // already in the log

    // Assets and settings
    recca::RouteInput route_{{}};
    bool use_route_ = false;
    recca::HdPack hd_pack_;
    PrgRom base_prg_{};
    recca::ChrRom base_chr_{};
    recca::ChrRom custom_chr_{};
    std::vector<recca::NamedPalette> palettes_ = recca::built_in_palettes();
    recca::Palette palette_ = recca::default_nes_palette();
    Settings settings_;
    std::string saved_settings_;
    // Best scores of the game as it is, of games with assists, and of those that the original
    // does not have.
    enum ScoreTable : std::size_t { kOriginal, kAssisted, kExtra, kScoreTables };
    struct Scores {
        HighScores best{};
        bool known = false;
        std::string path;
    };
    std::array<Scores, kScoreTables> score_tables_;
    ScoreTable score_table_ = kOriginal;
    Scores& scores() { return score_tables_[score_table_]; }
    HighScores seen_scores_{};
    bool restore_scores_ = false;
    std::uint32_t score_changed_at_ = 0;

    // Devices
    SdlSession sdl_;
    Display display_;
    AudioOutput audio_;
    Controls controls_;

    // State
    Mode mode_ = Mode::kPicker;
    bool started_ = false;
    std::string status_;
    RomBrowser browser_;
    OptionsMenu menu_;
    Canvas canvas_;
    MenuView menu_view_;
    OverlayView overlay_view_;
    // The box that is being moved, before it snaps to the grid
    bool carried_ = false;
    Area carried_area_;
    float carried_x_ = 0.0f; // before it snaps to something
    float carried_y_ = 0.0f;
    Uint32 held_since_ = 0; // a direction, 0 for none
    Uint32 held_at_ = 0;    // the last step
    Uint64 presented_at_ = 0;
    std::string shown_background_;    // the file that display_ has
    std::string message_;
    float message_left_ = 0.0f; // seconds at rest
    Toast toast_{0.0f};
    MenuItem demo_item_ = MenuItem::kBack;
    float demo_time_ = 0.0f;
    // Where the boxes were before one of them is joined, that one first
    std::vector<std::pair<OverlayPart, Area>> join_boxes_;
    PlacedBox join_box_;      // that first one
    bool peeking_ = false;    // the overlay without the menu
    std::size_t join_at_ = 0; // the one that it is joined with
    bool has_status_ = false; // the game shows its status line
    int status_frames_ = 0;   // for how long that has been different
    std::string fps_text_;
    std::string work_text_;
    // How the time of the last frame was used, for the log
    struct FrameParts {
        double game = 0.0;
        double picture = 0.0;    // waiting for its worker
        double drawing = 0.0;
        double hand_over = 0.0;  // of the drawing: waiting for the screen to take it
        double sound = 0.0;      // waiting for its worker
        double pause = 0.0;      // until the screen's next picture
    };
    FrameParts parts_;
    int late_lines_ = 0;
    double worst_picture_ms_ = 0.0;
    double worst_sound_ms_ = 0.0;
    std::uint64_t last_late_ = 0;   // frame number
    std::uint32_t logged_slow_ = 0; // machine_.slow_frames at the last state line
    Machine machine_;
    GameRun run_{machine_};
    Recording recording_;               // of what the player does
    std::unique_ptr<Recording> replay_; // being watched
    std::unique_ptr<ReplayReader> replay_reader_;
    std::vector<std::string> replay_paths_;
    RewindBuffer rewind_buffer_;
    bool rewinding_ = false;
    GameRun::Snapshot retry_;           // where RETRY goes
    bool retry_assisted_ = false;
    bool assisted_ = false;             // an assist or rewinding was used
    bool uncounted_ = false;            // the same, or infinite lives: no record
    bool rush_over_ = false;
    std::string rush_result_;
    RunOver over_;                      // of a random game
    int over_frames_ = 0;               // since then, 0 = not over
    std::uint8_t over_held_ = 0xFFu;    // the buttons, to notice new ones
    Records records_;
    bool records_changed_ = false;
    // The last part that was started, just after it began, for the next try
    struct PartStart {
        std::unique_ptr<Machine> machine;
        int stage = 0;
        int part = 0;
        bool enemy_00 = false;
        bool enemy_3e = false;
    };
    PartStart part_start_;
    BossHealth boss_;
    std::vector<HitBox> hitboxes_; // of the picture
    RumbleWatch rumble_;
    Shake shake_;
    Uint64 shake_start_ = 0;
    bool shaking_ = false;
    FrameClock clock_;

    // Shared with the workers between Worker::start() and wait()
    recca::VideoFrame frame_;
    recca::Framebuffer framebuffer_{};
    recca::FrameLayers layers_;
    recca::Smoother smoother_;
    int smooth_scale_ = recca::kSmoothMin; // for the size of the screen
    recca::Image picture_{kGameWidth, kGameHeight};
    std::array<std::atomic<int>, static_cast<std::size_t>(HelperThread::kCount)> cores_{
        -1, -1, -1, -1};
    double picture_ms_ = 0.0;
    double sound_ms_ = 0.0;
    MusicPlayer music_;
    std::string music_name_; // of what it played last, while the sound worker rests
    std::vector<float> music_samples_;
    // The MUSIC page plays the choice without touching the paused game.
    bool listening_ = false;
    MusicPlayer listen_music_;
    int listen_track_ = -1; // the original that listen_music_ plays
    JukeboxPlayer player_;
    Jukebox& jukebox_ = player_.list();
    std::unique_ptr<MusicScanner> music_scanner_; // until it is done
    Uint64 music_scan_start_ = 0;
    recca::SoundStage stage_;
    std::vector<float> stereo_;

    // The picture in the menu
    std::unique_ptr<PreviewMaker> previews_;
    recca::Framebuffer inset_framebuffer_{};
    recca::Framebuffer inset_whole_{}; // before it was enlarged
    recca::Image inset_picture_{kGameWidth, kGameHeight};
    Display::Inset inset_{};

    // Last members: the threads stop before anything they use goes away.
    std::unique_ptr<Worker> renderer_;
    std::unique_ptr<Worker> synthesizer_;
};

bool Frontend::load_assets() {
    std::string error;
    if (!options_.route_path.empty()) {
        std::vector<recca::RouteEntry> entries;
        if (!recca::load_route(options_.route_path, entries, error)) {
            log_.error("%s", error.c_str());
            return false;
        }
        log_.info("route loaded: %s entries=%zu", options_.route_path.c_str(),
                  entries.size());
        route_ = recca::RouteInput(std::move(entries));
        use_route_ = true;
    }
    if (!options_.settings_path.empty()) {
        log_.info("settings %s: %s", options_.settings_path.c_str(),
                  load_settings(options_.settings_path, settings_) ? "loaded" : "defaults");
    }
    log_.set_enabled(settings_.logging);
    saved_settings_ = settings_to_text(settings_);
    load_palettes();
    load_music();
    load_backgrounds();
    if (!options_.scores_path.empty()) {
        constexpr std::array<const char*, kScoreTables> kNames{"", "_assisted", "_extra"};
        const std::size_t dot = std::min(options_.scores_path.rfind('.'), options_.scores_path.size());
        for (std::size_t table = 0; table < kScoreTables; ++table) {
            Scores& found = score_tables_[table];
            found.path = std::string(options_.scores_path).insert(dot, kNames[table]);
            found.known = load_high_scores(found.path, found.best);
        }
        log_.info("high scores %s: %s", options_.scores_path.c_str(),
                  score_tables_[kOriginal].known ? "loaded" : "none saved");
        // The table that the game has at power-on
        constexpr HighScores kFirst{0x20, 0x21, 0x23, 0x29, 0x27, 0x20, 0x20, 0x20, 0x21, 0x23,
                                    0x29, 0x27, 0x20, 0x20, 0x20, 0x25, 0x20, 0x20, 0x20, 0x20};
        for (const std::size_t table : {kAssisted, kExtra}) {
            if (!score_tables_[table].known) {
                score_tables_[table].best = kFirst;
                score_tables_[table].known = true;
            }
        }
    }
    find_saved_games();
    if (options_.no_flicker) {
        settings_.no_flicker = true;
    }
    if (!options_.filter.empty()) {
        settings_.filter = options_.filter == "linear" ? Filter::kSmooth : Filter::kNearest;
    }
    if (!options_.hd_pack_directory.empty()) {
        if (!recca::load_hd_pack(options_.hd_pack_directory, hd_pack_, &error)) {
            log_.error("%s", error.c_str());
            return false;
        }
        settings_.has_hd_pack = true;
        log_.info("hd pack loaded: %s", options_.hd_pack_directory.c_str());
    }
    if (!options_.chr_override_path.empty()) {
        if (!recca::import_chr_sheet_file(options_.chr_override_path, custom_chr_, &error)) {
            log_.error("%s", error.c_str());
            return false;
        }
        settings_.has_custom_sprites = true;
        log_.info("chr override loaded: %s", options_.chr_override_path.c_str());
    }
    return true;
}

// Built-in palettes first, then the user's .pal files under their file names.
void Frontend::load_palettes() {
    std::vector<BrowserEntry> files;
    if (!options_.palette_directory.empty()
        && list_directory(options_.palette_directory, ".pal", files)) {
        for (const BrowserEntry& file : files) {
            recca::NamedPalette palette;
            palette.name = file.name.substr(0, file.name.size() - 4u);
            const std::string path = join_path(options_.palette_directory, file.name);
            if (file.directory) {
                continue;
            }
            if (!recca::load_palette_file(path, palette.colors)) {
                log_.error("palette %s ignored: not 192 bytes of RGB", path.c_str());
                continue;
            }
            palettes_.push_back(std::move(palette));
        }
    }
    settings_.palette_names.clear();
    for (const recca::NamedPalette& palette : palettes_) {
        settings_.palette_names.push_back(palette.name);
    }
    apply_palette();
    log_.info("palettes: %zu, using %s", palettes_.size(), settings_.palette.c_str());
}

// The folder is made on the first run, so that the user sees where files go.
void Frontend::load_music() {
    canvas_.set_more_fonts(system_fonts); // file names can have any letter
    if (options_.music_directory.empty()) {
        return;
    }
    std::error_code code;
    std::filesystem::create_directory(options_.music_directory, code);
    // Chosen files can play before all others are found.
    const auto no_files = std::make_shared<const MusicLibrary>(options_.music_directory,
                                                               std::vector<std::string>());
    music_.set_files(no_files);
    listen_music_.set_files(no_files);
    std::vector<std::string> tracks;
    for (int track = 0; track < kTrackCount; ++track) {
        tracks.emplace_back(game_track(track).name);
    }
    player_.set_game("RECCA", std::move(tracks), [this](int track) {
        listen_track_ = -1;
        listen_music_.prepare_game_tracks(base_prg_, base_chr_);
        return listen_music_.game_track_stream(track);
    });
    jukebox_.set_can_find(options_.ask_text != nullptr);
    if (!options_.favorites_path.empty()) {
        jukebox_.set_favorites(load_favorites(options_.favorites_path));
        music_.set_favorites(jukebox_.favorites());
        listen_music_.set_favorites(jukebox_.favorites());
    }
    music_scan_start_ = SDL_GetTicks64();
    music_scanner_ = std::make_unique<MusicScanner>(options_.music_directory,
                                                    thread_start(HelperThread::kPreviews));
}

// Take the list of files over when it is complete.
void Frontend::check_music_scan() {
    const MusicFiles files = music_scanner_ == nullptr ? nullptr : music_scanner_->result();
    if (files == nullptr) {
        return;
    }
    synthesizer_->wait(); // it uses the players
    music_scanner_.reset();
    settings_.music_files = files;
    music_.set_files(files);
    listen_music_.set_files(files);
    player_.set_files(files);
    jukebox_.open(settings_.jukebox);
    log_.info("music: %zu files in %s, found in %llu ms", files->files.size(),
              options_.music_directory.c_str(),
              static_cast<unsigned long long>(SDL_GetTicks64() - music_scan_start_));
}

// The game's own tracks, as random music, come from a second machine.  Starting it
// takes a moment, so do it before play.
void Frontend::prepare_music() {
    music_.set_seed(random_run() ? random_music_seed(run_.rules().boot.random) : 0u);
    if (audio_.is_open() && !use_route_
        && (settings_.music_rules.random == RandomMusic::kGameTracks
            || settings_.music_rules.random == RandomMusic::kBoth)) {
        music_.prepare_game_tracks(base_prg_, base_chr_);
    }
}

void Frontend::load_backgrounds() {
    if (options_.background_directory.empty()) {
        return;
    }
    std::error_code code;
    std::filesystem::create_directory(options_.background_directory, code);
    for (const char* const suffix : {".png", ".jpg", ".jpeg"}) {
        std::vector<BrowserEntry> files;
        if (!list_directory(options_.background_directory, suffix, files)) {
            continue;
        }
        for (const BrowserEntry& file : files) {
            if (!file.directory) {
                settings_.background_files.push_back(file.name);
            }
        }
    }
    std::sort(settings_.background_files.begin(), settings_.background_files.end());
    log_.info("backgrounds: %zu files in %s", settings_.background_files.size(),
              options_.background_directory.c_str());
}

void Frontend::apply_background() {
    if (settings_.background == shown_background_) {
        return;
    }
    shown_background_ = settings_.background;
    recca::Image image;
    std::string error;
    const std::string path = join_path(options_.background_directory, shown_background_);
    if (!shown_background_.empty() && !options_.background_directory.empty()
        && !recca::load_picture(path, image, &error)) {
        log_.error("background %s ignored: %s", path.c_str(), error.c_str());
    }
    display_.set_background(image);
}

void Frontend::open_audio() {
    if (!options_.audio) {
        return;
    }
    log_.info("startup: audio");
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        log_.error("SDL audio init failed: %s", SDL_GetError());
    } else if (audio_.open(log_, thread_start(HelperThread::kOutput))) {
        return;
    }
    log_.error("continuing without audio");
}

void Frontend::log_startup() {
    SDL_version version{};
    SDL_GetVersion(&version);
    const char* const video = SDL_GetCurrentVideoDriver();
    const char* const audio = audio_.is_open() ? SDL_GetCurrentAudioDriver() : nullptr;
    log_.info("start: SDL=%u.%u.%u video=%s audio=%s cpus=%d threads=%d",
              version.major, version.minor, version.patch,
              video != nullptr ? video : "unknown", audio != nullptr ? audio : "off",
              SDL_GetCPUCount(),
              1 + (renderer_->threaded() ? 1 : 0) + (synthesizer_->threaded() ? 1 : 0));
}

// --- ROM and game start ----------------------------------------------------

// Use the extracted sprite sheet once the user has edited it.
void Frontend::load_extracted_sheet(const RomImage& image) {
    if (options_.data_directory.empty() || !options_.chr_override_path.empty()) {
        return;
    }
    settings_.has_custom_sprites = false;
    const std::string sheet = chr_sheet_path(options_.data_directory);
    if (!file_exists(sheet)) {
        return;
    }
    std::string error;
    if (!recca::import_chr_sheet_file(sheet, custom_chr_, &error)) {
        log_.error("%s ignored: %s", sheet.c_str(), error.c_str());
        return;
    }
    settings_.has_custom_sprites = custom_chr_ != image.chr;
    log_.info("sprite sheet %s: %s", sheet.c_str(),
              settings_.has_custom_sprites ? "edited, using it" : "unedited");
}

void Frontend::apply_chr() {
    machine_.chr = settings_.has_custom_sprites && settings_.custom_sprites
        ? custom_chr_ : base_chr_;
}

void Frontend::apply_palette() {
    const auto found = std::find_if(palettes_.begin(), palettes_.end(),
        [this](const recca::NamedPalette& palette) {
            return palette.name == settings_.palette;
        });
    palette_ = (found == palettes_.end() ? palettes_.front() : *found).colors;
}

void Frontend::start_image(const RomImage& image, const std::string& source) {
    load_extracted_sheet(image);
    base_prg_ = image.prg;
    machine_.prg = image.prg;
    base_chr_ = image.chr;
    previews_->set_rom(image.prg, image.chr);
    music_.forget_game_tracks();
    player_.stop(); // it may use them
    listen_music_.forget_game_tracks();
    machine_.audio_enabled = audio_.is_open();
    machine_.defer_audio = true;
    machine_.record_video = true;
    machine_.frame_limit = options_.max_frames > 0u ? options_.max_frames : 0xFFFFFFFFu;
    machine_.on_video_frame = [this](Machine&, const recca::VideoFrame& frame) {
        frame_ = frame;
    };
    if (use_route_) {
        machine_.input_for_frame = [this](std::uint32_t frame) { return route_(frame); };
    }
    part_start_ = {};
    settings_.can_shuffle = recca::original_game();
    menu_.close();
    status_.clear();
    started_ = true;
    log_.info("rom loaded: %s prg=%zu chr=%zu frame_limit=%u", source.c_str(),
              image.prg.size(), image.chr.size(), machine_.frame_limit);

    boot(launch_options());
    if (!options_.start_message.empty()) {
        std::string buttons; // that open the menu on a controller
        for (unsigned button = 0; button < kPadButtonCount; ++button) {
            if (settings_.pad_map[button] == PadAction::kMenu) {
                buttons += (buttons.empty() ? "" : " OR ")
                    + std::string(pad_button_name(static_cast<PadButton>(button)));
            }
        }
        std::string message = options_.start_message;
        const std::size_t place = message.find("%BUTTONS%");
        if (place != std::string::npos) {
            message.replace(place, 9u, buttons);
        }
        show_message(message, kStartMessageFrames);
    }
}

BootOptions Frontend::launch_options() const {
    BootOptions result = settings_.boot;
    if (use_route_ || (settings_.show_intro && !settings_.open_last_mode)) {
        result.mode = StartMode::kIntro;
    } else if (!settings_.open_last_mode) {
        result.mode = settings_.show_logo ? StartMode::kLogoScreen : StartMode::kTitle;
    }
    return result;
}

// The way to a part takes a moment, so the start of the last one is kept.
void Frontend::start_part(const BootOptions& boot_options) {
    const auto same = [&] {
        return part_start_.machine != nullptr && part_start_.stage == boot_options.stage
            && part_start_.part == boot_options.part && part_start_.enemy_00 == settings_.enemy_00
            && part_start_.enemy_3e == settings_.enemy_3e;
    };
    if (same()) {
        const std::uint32_t starts = machine_.music_starts;
        machine_ = *part_start_.machine;
        machine_.music_starts = starts + 1u; // the music starts again, too
        apply_chr();
        take_loadout(machine_, boot_options);
        return;
    }
    const Uint64 start = SDL_GetPerformanceCounter();
    Uint64 shown = 0;
    const std::string text = std::string("ON THE WAY TO ") + stage_name(boot_options.stage)
        + ", PART " + std::to_string(boot_options.part);
    boot_game(machine_, boot_options, scores().known ? &scores().best : nullptr, [&] {
        constexpr double kPictureMs = 100.0;
        if (shown == 0 || clock_.ms_since(shown) >= kPictureMs) {
            shown = SDL_GetPerformanceCounter();
            const std::string dots(static_cast<std::size_t>(clock_.ms_since(start) / 400.0) % 4u, '.');
            draw_message(new_canvas(), theme(), text + dots);
            display_.present(nullptr, 0, 0, {}, settings_, &canvas_);
        }
        return true;
    });
    log_.info("part reached: game_frame=%u after %.0f ms", machine_.frame, clock_.ms_since(start));
    part_start_ = {std::make_unique<Machine>(machine_), boot_options.stage, boot_options.part,
                   settings_.enemy_00, settings_.enemy_3e};
}

void Frontend::boot(const BootOptions& wanted) {
    BootOptions boot_options = wanted;
    if ((boot_options.mode == StartMode::kRandom || boot_options.mode == StartMode::kBossRush)
        && !settings_.can_shuffle) {
        boot_options.mode = StartMode::kNormal;
    }
    log_.info("boot: mode=%s stage=%d part=%d boss=%d (%s) weapon=%d.%d option=%d random=%s",
              start_mode_name(boot_options.mode), boot_options.stage, boot_options.part,
              boot_options.boss, boss_name(boot_options.boss), boot_options.weapon,
              boot_options.weapon_level, boot_options.option,
              random_code_text(boot_options.random).c_str());
    save_records();
    apply_chr();
    RunRules rules;
    rules.boot = boot_options;
    if (boot_options.mode == StartMode::kRandom) {
        rules.boot.weapon = rules.boot.option = 0;
    }
    rules.enemy_00 = settings_.enemy_00 && !use_route_;
    rules.enemy_3e = settings_.enemy_3e && !use_route_;
    rules.show_logo = settings_.show_logo;
    run_.prepare(base_prg_, rules);
    assisted_ = settings_.autofire || (run_flags() & kRunAssists) != 0u;
    use_scores(assisted_);
    if (stage_part(boot_options) != nullptr) {
        start_part(boot_options);
    } else {
        boot_game(machine_, rules.boot, scores().known ? &scores().best : nullptr);
    }
    if (use_route_) {
        run_.begin_title(); // the route was recorded without anything from outside
    } else {
        run_.begin();
    }
    enter_game();
    if (boot_options.mode == StartMode::kRandom) {
        show_message("RANDOM GAME " + random_code_text(boot_options.random), kStartMessageFrames);
    }
}

// The machine is somewhere else than before.
void Frontend::enter_game() {
    replay_.reset();
    replay_reader_.reset();
    begin_recording();
    retry_ = run_.save();
    retry_assisted_ = assisted_;
    restore_scores_ = scores().known; // for the modes that start before the table exists
    score_changed_at_ = 0;
    machine_.controller_state = use_route_ ? route_(0) : 0;
    music_.stop();
    prepare_music();
    audio_.stop();
    controls_.ignore_held();
    clock_.resume();
    mode_ = Mode::kGame;
}

// --- Saved states, replays, rewinding ----------------------------------------

void Frontend::begin_recording() {
    recording_ = Recording{run_.rules(), run_.save(), {}, 0u};
    rewind_buffer_.clear();
    rewinding_ = false;
    uncounted_ = assisted_ || settings_.infinite_lives;
    rush_over_ = false;
    over_frames_ = 0;
}

// The table for this game.  The game itself has only one, in its memory.
void Frontend::use_scores(bool assisted) {
    const StartMode mode = run_.rules().boot.mode;
    assisted_ = assisted;
    score_table_ = assisted ? kAssisted
        : mode == StartMode::kRandom || mode == StartMode::kBossRush ? kExtra : kOriginal;
    restore_scores_ = scores().known;
}

std::uint8_t Frontend::run_flags() const {
    unsigned flags = 0;
    const auto add = [&flags](bool on, RunFlag flag) { flags |= on ? static_cast<unsigned>(flag) : 0u; };
    add(settings_.no_slowdown, kRunNoSlowdown);
    add(settings_.infinite_lives, kRunInfiniteLives);
    add(settings_.small_ship, kRunSmallShip);
    add(settings_.bullet_speed == 1, kRunBullets75);
    add(settings_.bullet_speed == 2, kRunBullets50);
    return static_cast<std::uint8_t>(flags);
}

// With autofire B works the other way round: the ship fires until it is held, which charges
// the bomb.
std::uint8_t Frontend::player_buttons() {
    std::uint8_t buttons = controls_.game_buttons(settings_);
    const auto& ram = machine_.ram;
    if (settings_.autofire && ram[game::kGameActive] != 0u && ram[game::kPaused] == 0u
        && (ram[kDemoFlag] & 0x80u) == 0u) {
        buttons = static_cast<std::uint8_t>((buttons ^ button_bit(Button::kB)) | button_bit(Button::kA));
    }
    return buttons;
}

// Go on with a game from a file or from memory.
bool Frontend::resume(const SavedGame& saved) {
    const RunRules before = run_.rules();
    const GameRun::Snapshot now = run_.save();
    run_.prepare(base_prg_, saved.recording.rules);
    if (!run_.load(saved.recording.start)) {
        run_.prepare(base_prg_, before);
        (void)run_.load(now);
        return false;
    }
    apply_chr();
    audio_.stop();
    prepare_music();
    use_scores(saved.assisted || settings_.autofire || (run_flags() & kRunAssists) != 0u);
    begin_recording();
    retry_ = recording_.start;
    retry_assisted_ = assisted_;
    replay_.reset();
    replay_reader_.reset();
    return true;
}

// The code stays in the menu, also for another day.
void Frontend::start_random(bool same_code) {
    BootOptions options = run_.rules().boot;
    if (!same_code) {
        options.random = new_random_code(options.random);
    }
    settings_.boot.random = options.random;
    settings_.boot.mode = StartMode::kRandom;
    save_settings_text();
    boot(options);
}

// The title screen of the original game.  Without this, START there would begin the random
// game again, with its colors and music.
void Frontend::end_random() {
    settings_.boot.mode = StartMode::kNormal;
    save_settings_text();
    BootOptions options = settings_.boot;
    options.mode = StartMode::kTitle;
    boot(options);
}

// After the last ship of a random game: the code, the result, and a button for another try.
// The game itself shows its results until START.  Returns true if another game began.
bool Frontend::watch_game_over() {
    constexpr std::uint8_t kNoShips = 0xFFu;
    constexpr int kWait = 75; // frames, so that a last press of a button in the fight does nothing
    if (!random_run() || replay_ != nullptr || machine_.ram[game::kGameActive] != 0u
        || machine_.ram[game::kLives] != kNoShips) {
        over_frames_ = 0;
        return false;
    }
    const std::uint32_t code = run_.rules().boot.random;
    if (over_frames_++ == 0) {
        const std::uint32_t score = current_score(machine_);
        const std::uint32_t before = records_.random_score(code);
        const bool best = !uncounted_ && records_.add_random_score(code, score);
        records_changed_ = records_changed_ || best;
        over_.title = "RANDOM GAME  " + random_code_text(code);
        over_.result = "SCORE " + std::to_string(score);
        over_.result += uncounted_ ? "   WITH HELP" : score >= before ? "   YOUR BEST WITH THIS CODE" : "";
        if (score < before) {
            over_.result += "   BEST " + std::to_string(before);
        }
        const auto name = [this](PadAction action) { // of the first button that does this
            const auto found = std::find(settings_.pad_map.begin(), settings_.pad_map.end(), action);
            const std::string text = found == settings_.pad_map.end() ? pad_action_name(action)
                : pad_button_name(static_cast<PadButton>(found - settings_.pad_map.begin()));
            return text == "+" ? std::string("PLUS") : text == "-" ? std::string("MINUS") : text;
        };
        over_.keys = name(PadAction::kA) + ": SAME CODE     " + name(PadAction::kSelect)
            + ": NEW CODE     " + name(PadAction::kStart) + ": TITLE";
        over_held_ = 0xFFu;
        save_records();
        log_.info("random game %s over: score %u", random_code_text(code).c_str(), score);
    }
    const std::uint8_t held = controls_.game_buttons(settings_);
    const auto pressed = static_cast<std::uint8_t>(held & ~over_held_);
    over_held_ = held;
    over_.buttons = over_frames_ > kWait;
    if ((pressed & button_bit(Button::kStart)) != 0u) {
        end_random();
        return true;
    }
    if (!over_.buttons || (pressed & (button_bit(Button::kA) | button_bit(Button::kSelect))) == 0u) {
        return false;
    }
    start_random((pressed & button_bit(Button::kA)) != 0u);
    return true;
}

void Frontend::save_slot() {
    const auto slot = static_cast<std::size_t>(settings_.state_slot);
    SavedGame saved;
    saved.title = describe_run(machine_, run_.rules());
    saved.assisted = assisted_;
    saved.recording = Recording{run_.rules(), run_.save(), {}, 0u};
    const std::string path = save_path("state" + std::to_string(slot + 1u) + ".bin");
    // At once: the player may turn the console off next.
    const bool done = save_game(path, recca::game_info().content_hash, saved);
    log_.info("state %s: %s", path.c_str(), done ? "saved" : "could not be saved");
    if (done) {
        settings_.state_titles[slot] = saved.title;
    }
    show_message(done ? "STATE " + std::to_string(slot + 1u) + " SAVED" : "THE STATE COULD NOT BE SAVED",
                 kMessageFrames);
}

void Frontend::load_slot() {
    const std::string path = save_path("state" + std::to_string(settings_.state_slot + 1) + ".bin");
    SavedGame saved;
    const bool done = load_game(path, recca::game_info().content_hash, saved) && resume(saved);
    log_.info("state %s: %s", path.c_str(), done ? "loaded" : "could not be loaded");
    show_message(done ? "STATE LOADED" : "THE STATE COULD NOT BE LOADED", kMessageFrames);
}

void Frontend::retry() {
    if (use_route_) {
        return;
    }
    if (replay_ != nullptr) { // from its start
        SavedGame again;
        again.recording = *replay_;
        if (resume(again)) {
            replay_ = std::make_unique<Recording>(std::move(again.recording));
            replay_reader_ = std::make_unique<ReplayReader>(*replay_);
        }
        return;
    }
    save_records();
    if (!run_.load(retry_)) {
        return;
    }
    audio_.stop();
    prepare_music();
    use_scores(retry_assisted_ || settings_.autofire || (run_flags() & kRunAssists) != 0u);
    begin_recording();
    controls_.ignore_held();
    show_message("RETRY", kMessageFrames / 2);
}

void Frontend::save_replay() {
    std::time_t now = std::time(nullptr);
    const std::tm* const local = std::localtime(&now);
    char name[40] = "replay";
    char date[24] = "";
    if (local != nullptr) {
        (void)std::strftime(name, sizeof(name), "%Y%m%d-%H%M%S", local);
        (void)std::strftime(date, sizeof(date), "%d.%m. %H:%M  ", local);
    }
    SavedGame saved;
    saved.recording = recording_;
    saved.assisted = assisted_;
    saved.title = date + describe_run(machine_, run_.rules());
    const std::string path = save_path(std::string("replays/") + name + ".rcr");
    const bool done = save_game(path, recca::game_info().content_hash, saved);
    log_.info("replay %s: %s, %u frames", path.c_str(), done ? "saved" : "could not be saved",
              recording_.frames);
    if (done) {
        replay_paths_.insert(replay_paths_.begin(), path);
        settings_.replay_titles.insert(settings_.replay_titles.begin(), saved.title);
        settings_.replay = 0;
    }
    show_message(done ? "REPLAY SAVED" : "THE REPLAY COULD NOT BE SAVED", kMessageFrames);
}

void Frontend::watch_replay() {
    if (replay_paths_.empty()) {
        return;
    }
    const std::string& path = replay_paths_[static_cast<std::size_t>(settings_.replay)];
    SavedGame saved;
    if (!load_game(path, recca::game_info().content_hash, saved) || !resume(saved)) {
        log_.error("replay %s cannot be used", path.c_str());
        show_message("THE REPLAY CANNOT BE USED", kMessageFrames);
        return;
    }
    log_.info("replay %s: %u frames", path.c_str(), saved.recording.frames);
    replay_ = std::make_unique<Recording>(std::move(saved.recording));
    replay_reader_ = std::make_unique<ReplayReader>(*replay_);
    show_message("REPLAY     HOLD A OR B: FASTER", kStartMessageFrames);
}

// The player goes on from here.  The scores so far are not theirs.
void Frontend::end_replay() {
    log_.info("replay over");
    replay_.reset();
    replay_reader_.reset();
    use_scores(true);
    begin_recording();
    retry_ = recording_.start;
    retry_assisted_ = true;
    controls_.ignore_held();
    show_message("THE REPLAY IS OVER.  YOU GO ON!", kStartMessageFrames);
}

void Frontend::find_saved_games() {
    settings_.can_type = options_.ask_text != nullptr;
    settings_.records = &records_;
    if (options_.saves_directory.empty()) {
        return;
    }
    std::error_code code;
    std::filesystem::create_directory(options_.saves_directory, code);
    std::filesystem::create_directory(save_path("replays"), code);
    const std::string& game = recca::game_info().content_hash;
    SavedGame found;
    for (std::size_t slot = 0; slot < settings_.state_titles.size(); ++slot) {
        if (load_game(save_path("state" + std::to_string(slot + 1u) + ".bin"), game, found, true)) {
            settings_.state_titles[slot] = found.title;
        }
    }
    std::filesystem::directory_iterator files(save_path("replays"), code);
    if (!code) {
        for (const std::filesystem::directory_iterator end; files != end; files.increment(code)) {
            if (code) {
                break;
            }
            if (files->path().extension() == ".rcr") {
                replay_paths_.push_back(files->path().string());
            }
        }
    }
    std::sort(replay_paths_.rbegin(), replay_paths_.rend()); // the names are dates
    const auto unusable = [&](const std::string& path) {
        if (!load_game(path, game, found, true)) {
            return true;
        }
        settings_.replay_titles.push_back(found.title);
        return false;
    };
    replay_paths_.erase(std::remove_if(replay_paths_.begin(), replay_paths_.end(), unusable),
                        replay_paths_.end());
    std::string text;
    if (read_text_file(save_path("records.txt"), text)) {
        records_.read(text);
    }
    log_.info("saved games: %zu replays", replay_paths_.size());
}

void Frontend::type_random_code() {
    std::string text = random_code_text(settings_.boot.random);
    std::uint32_t code = 0;
    if (options_.ask_text(text, "Code of a random game, like K7Q-X2M", 40)) {
        if (read_random_code(text, code)) {
            settings_.boot.random = code;
            settings_.random_kind = RandomKind::kCode;
            settings_.typed_wrong = false;
        } else {
            settings_.typed_wrong = true;
            log_.info("not a code: %s", text.c_str());
        }
    }
    clock_.resume();
}

// One step back.  To see it, its next frame is played and taken back again.
void Frontend::rewind() {
    const Uint64 start = SDL_GetPerformanceCounter();
    GameRun::Snapshot moment;
    std::uint32_t recorded = 0;
    if (!rewind_buffer_.back(moment, recorded)) {
        return;
    }
    if (!rewinding_) {
        rewinding_ = true;
        audio_.stop();
        if (!assisted_) {
            use_scores(true);
        }
        uncounted_ = true;
    }
    if (!run_.load(moment)) {
        return;
    }
    recording_.cut(recorded);
    over_frames_ = 0;
    hitboxes_ = find_hitboxes(machine_);
    (void)run_.play(0, run_flags());
    machine_.flush_audio();
    (void)machine_.apu.take_samples();
    boss_.update(machine_);
    show_message("REWIND", 2);
    show_frame(start, false);
    (void)run_.load(moment);
    rush_over_ = false;
}

void Frontend::save_records() {
    if (!records_changed_ || options_.saves_directory.empty()) {
        return;
    }
    records_changed_ = false;
    files_.post([this, path = save_path("records.txt"), text = records_.text()] {
        if (!write_text_file(path, text)) {
            log_.info("records could not be saved");
        }
    });
}

// The end of the boss rush, and the best score of a random game.
void Frontend::watch_records() {
    const StartMode mode = run_.rules().boot.mode;
    uncounted_ = uncounted_ || assisted_ || settings_.infinite_lives;
    if (mode == StartMode::kRandom && replay_ == nullptr && !uncounted_
        && machine_.ram[game::kGameActive] != 0u && (machine_.ram[kDemoFlag] & 0x80u) == 0u) {
        records_changed_ = records_.add_random_score(run_.rules().boot.random, current_score(machine_))
            || records_changed_;
    }
    if (mode != StartMode::kBossRush || !rush_is_over(machine_)) {
        return;
    }
    if (!rush_over_) {
        rush_over_ = true;
        const std::uint32_t frames = run_.rush_frames();
        rush_result_ = "ALL BOSSES BEATEN IN " + time_text(frames);
        if (replay_ == nullptr && uncounted_) {
            rush_result_ += "  (WITH HELP)";
        } else if (replay_ == nullptr && records_.add_rush_time(run_.rules().boot, frames)) {
            rush_result_ += "  NEW RECORD!";
            records_changed_ = true;
            save_records();
        }
        log_.info("%s", rush_result_.c_str());
        rush_result_ += replay_ == nullptr ? "     START: AGAIN" : "";
    }
    show_message(rush_result_, 2);
}

recca::ColorSwap Frontend::picture_swap() const {
    recca::ColorSwap swap = settings_.swap;
    if (run_.rules().boot.mode == StartMode::kRandom) {
        const recca::ColorSwap random = random_colors(run_.rules().boot.random, run_.stage_script());
        swap.background = (swap.background + random.background) % recca::kHueCount;
        swap.sprites = (swap.sprites + random.sprites) % recca::kHueCount;
    }
    return swap;
}

// What the overlay shows for the extra modes.
Pill Frontend::run_pill() const {
    Pill pill;
    pill.place = Place::kTopMiddle;
    if (replay_ != nullptr) {
        pill.label = "REPLAY";
        pill.value = std::to_string(replay_reader_->percent()) + "%";
    } else if (run_.rules().boot.mode == StartMode::kBossRush && !rush_over_
               && machine_.ram[game::kGameActive] != 0u) {
        const int fight = rush_fight(machine_);
        pill.label = fight > 0 ? "BOSS " + std::to_string(fight) + " OF " + std::to_string(kBossCount)
                               : "BOSS RUSH";
        pill.value = time_text(run_.rush_frames());
    }
    return pill;
}

bool Frontend::start_rom(const std::string& path) {
    log_.info("loading rom: %s", path.c_str());
    const auto image = std::make_unique<RomImage>();
    std::string detail;
    const RomLoadError error = load_rom(path, *image, &detail);
    if (error != RomLoadError::kNone) {
        status_ = std::string(rom_error_text(error))
            + (detail.empty() ? std::string() : " (" + detail + ")");
        log_.error("%s: %s", path.c_str(), detail.c_str());
        return false;
    }
    if (!options_.data_directory.empty()) {
        const auto extracted = std::make_unique<RomImage>();
        if (!load_extracted_rom(options_.data_directory, *extracted)) {
            log_.info("first run: extracting ROM data to %s",
                      options_.data_directory.c_str());
            draw_message(new_canvas(), theme(), "FIRST RUN: EXTRACTING ROM DATA...");
            display_.present(nullptr, 0, 0, {}, settings_, &canvas_);
            if (extract_rom_data(options_.data_directory, *image, &detail)) {
                log_.info("first run: extraction done");
            } else {
                // The ROM is already in memory, so the game can still run.
                log_.error("extraction failed: %s", detail.c_str());
            }
        }
    }
    start_image(*image, path);
    return true;
}

bool Frontend::start_extracted() {
    if (options_.data_directory.empty()) {
        return false;
    }
    const auto image = std::make_unique<RomImage>();
    std::string detail;
    if (!load_extracted_rom(options_.data_directory, *image, &detail)) {
        log_.info("no extracted ROM data in %s: %s", options_.data_directory.c_str(),
                  detail.c_str());
        return false;
    }
    start_image(*image, options_.data_directory);
    return true;
}

// Returns false only when an explicitly named ROM cannot be used.
bool Frontend::start_first_rom() {
    if (!options_.rom_path.empty()) {
        return start_rom(options_.rom_path);
    }
    if (start_extracted()) {
        return true;
    }
    const std::string found = find_rom(options_.default_rom_path,
        options_.scan_rom_directory ? options_.browser_directory : std::string());
    if (!found.empty() && start_rom(found)) {
        return true;
    }
    if (!browser_.error().empty()) {
        status_ = browser_.error();
    }
    log_.info("picker: dir=%s entries=%zu default_rom=%s %s", browser_.directory().c_str(),
              browser_.size(), options_.default_rom_path.c_str(), status_.c_str());
    return true;
}

// --- Worker jobs -----------------------------------------------------------

void Frontend::render_job() {
    if (settings_.has_hd_pack && settings_.hd_pack_enabled) {
        recca::EnhanceOptions enhance;
        enhance.no_flicker = settings_.no_flicker;
        enhance.hd_pack = &hd_pack_;
        enhance.palette = palette_;
        enhance.swap = picture_swap();
        recca::render_frame_enhanced(frame_, machine_.chr, enhance, picture_);
        return;
    }
    const unsigned sprite_limit = settings_.no_flicker ? kAllSprites : kSpriteLimit;
    if (settings_.smoothed_tiles) {
        recca::render_frame_layers(frame_, machine_.chr, layers_, sprite_limit, picture_swap());
        smoother_.render(layers_, palette_, smooth_scale_, picture_);
        return;
    }
    if (picture_.width != kGameWidth || picture_.height != kGameHeight) {
        picture_ = recca::Image(kGameWidth, kGameHeight);
    }
    recca::render_frame_with_sprite_limit(frame_, machine_.chr, framebuffer_,
                                          sprite_limit, picture_swap());
    recca::framebuffer_to_rgba(framebuffer_, palette_, picture_.rgba.data());
}

// Close to the loudest sound there is, a file and the effects together would crackle.
float softened(float sample) {
    constexpr float kFree = 0.8f; // below this nothing changes
    const float size = std::fabs(sample);
    return size <= kFree ? sample
        : std::copysign(kFree + (1.0f - kFree) * std::tanh((size - kFree) / (1.0f - kFree)), sample);
}

void Frontend::audio_job() {
    if (listening_) {
        listen_job();
        return;
    }
    // A file takes the place of the music channels; the sound effects stay.
    const int track = use_route_ ? -1 : track_index(machine_.music_track);
    const bool replaced = audio_.is_open()
        && music_.follow(track, machine_.music_starts,
                         track < 0 ? MusicChoice{}
                                   : settings_.music[static_cast<std::size_t>(track)],
                         settings_.music_rules);
    const double music_gain = settings_.music_volume / 10.0;
    machine_.apu.set_gains(replaced ? 0.0 : music_gain, settings_.effects_volume / 10.0);
    machine_.flush_audio();
    if (!audio_.is_open()) {
        return;
    }
    stereo_ = machine_.apu.take_stereo();
    if (replaced) {
        music_.set_channel_options(settings_.channels);
        (void)music_.render(music_samples_, stereo_.size() / 2u);
        for (std::size_t i = 0; i < stereo_.size(); ++i) {
            stereo_[i] = softened(stereo_[i] + music_samples_[i] * static_cast<float>(music_gain));
        }
    }
    stage_.process(stereo_, settings_.stage);
    audio_.push(stereo_, settings_.volume);
    machine_.apu.set_channel_options(settings_.channels);
    machine_.apu.set_rate_scale(audio_.rate_scale());
}

// One frame of the track or file that the MUSIC page shows.
void Frontend::listen_job() {
    const std::size_t frames = static_cast<std::size_t>(
        recca::Apu::kSampleRate / kTargetFps * audio_.rate_scale());
    listen_music_.set_channel_options(settings_.channels);
    if (menu_.page() == MenuPage::kJukebox) {
        player_.render(music_samples_, frames, settings_.jukebox, settings_.channels);
        push_listened();
        return;
    }
    const int track = menu_.track();
    if (menu_.music().file.empty()) {
        if (listen_track_ != track) {
            listen_track_ = track;
            listen_music_.prepare_game_tracks(base_prg_, base_chr_);
            listen_music_.stop();
            listen_music_.play_game_track(track);
        }
    } else {
        listen_track_ = -1;
        (void)listen_music_.follow(track, 0u, menu_.music(),
                                    {RandomMusic::kOff, kWholeFolder, settings_.music_rules.another});
    }
    (void)listen_music_.render(music_samples_, frames);
    push_listened();
}

void Frontend::push_listened() {
    for (float& sample : music_samples_) {
        sample *= static_cast<float>(settings_.music_volume) / 10.0f;
    }
    stage_.process(music_samples_, settings_.stage);
    audio_.push(music_samples_, settings_.volume);
}

// --- Menu ------------------------------------------------------------------

void Frontend::log_menu(const char* action) {
    std::string settings = settings_to_text(settings_);
    std::replace(settings.begin(), settings.end(), '\n', ' ');
    log_.info("menu %s: open=%d item=%s %s", action, menu_.is_open() ? 1 : 0,
              menu_.label(menu_.selected_item(settings_)), settings.c_str());
}

void Frontend::open_menu() {
    save_records();
    menu_.set_random_run(random_run() ? random_code_text(run_.rules().boot.random) : "");
    settings_.can_save_replay = replay_ == nullptr && !use_route_ && !options_.saves_directory.empty()
        && recording_.frames > 0u;
    menu_.open();
    // The MUSIC page starts on the track that is playing.
    menu_.set_track(settings_, std::max(track_index(machine_.music_track), 0));
    audio_.stop();
    log_menu("open");
}

// Start or stop the music of the MUSIC page.
void Frontend::update_listening() {
    const bool jukebox = menu_.is_open() && menu_.page() == MenuPage::kJukebox;
    if (!jukebox && jukebox_.current() != nullptr) {
        player_.stop();
    }
    if (!jukebox) {
        menu_view_.jukebox_page().show_view(false);
    }
    const bool listen = audio_.is_open() && menu_.is_open()
        && (jukebox || (settings_.listen && (menu_.page() == MenuPage::kMusic
                                             || menu_.page() == MenuPage::kExperimental)));
    if (listen == listening_) {
        return;
    }
    listening_ = listen;
    if (!listen) {
        listen_music_.stop();
        listen_track_ = -1;
    }
    audio_.stop();
}

void Frontend::leave_menu() {
    update_listening();
    log_menu("close");
    log_.set_enabled(settings_.logging);
    controls_.ignore_held();
    prepare_music();
    clock_.resume();
    save_settings_text();
}

void Frontend::save_settings_text() {
    const std::string text = settings_to_text(settings_);
    if (options_.settings_path.empty() || text == saved_settings_) {
        return;
    }
    saved_settings_ = text;
    files_.post([this, settings = settings_] {
        if (!save_settings(options_.settings_path, settings)) {
            log_.error("cannot write %s", options_.settings_path.c_str());
        }
    });
}

// Type a name to look for.
void Frontend::find_music() {
    std::string text = jukebox_.found_text();
    audio_.stop();
    if (options_.ask_text(text, "Part of a name", 40)) {
        jukebox_.find(settings_.jukebox, text);
    }
}

// Everything but the menu button belongs to the jukebox on its page, and B while there
// is a folder to leave.
bool Frontend::jukebox_key(UiKey key) {
    JukeboxPage& page = menu_view_.jukebox_page();
    if (MusicChoice choice; key == UiKey::kAccept && !page.shows_view() && jukebox_.pick(choice)) {
        menu_.take_music(settings_, choice);
        return true;
    }
    switch (page.press(player_, settings_.jukebox, key)) {
    case PageAction::kNone: return false;
    case PageAction::kDone: return true;
    case PageAction::kFind: find_music(); return true;
    case PageAction::kFavorite: break;
    }
    if (!jukebox_.toggle_favorite(settings_.jukebox)) {
        return true;
    }
    synthesizer_->wait(); // it uses the players
    music_.set_favorites(jukebox_.favorites());
    listen_music_.set_favorites(jukebox_.favorites());
    if (!options_.favorites_path.empty()) {
        files_.post([path = options_.favorites_path, favorites = jukebox_.favorites(), this] {
            if (!save_favorites(path, favorites)) {
                log_.error("cannot write %s", path.c_str());
            }
        });
    }
    return true;
}

// Join the marked box with another one: at first the nearest, on the side where it is now.
void Frontend::start_join() {
    const PlacedBox* const box = marked_box();
    if (box == nullptr || menu_.part() == OverlayPart::kMessage) {
        return;
    }
    join_box_ = *box;
    join_boxes_.assign(1, {menu_.part(), box->area});
    const auto gap = [&](const Area& other) {
        const Area& from = join_boxes_.front().second;
        const float x = std::max({other.x - from.x - from.width, from.x - other.x - other.width, 0.0f});
        const float y = std::max({other.y - from.y - from.height, from.y - other.y - other.height, 0.0f});
        return x + y;
    };
    std::size_t nearest = 0;
    for (const PlacedBox& other : overlay_view_.boxes()) {
        const OverlayPart part = settings_.overlay.leader(part_of(other));
        const bool known = std::any_of(join_boxes_.begin(), join_boxes_.end(),
                                       [part](const auto& one) { return one.first == part; });
        if (known || part == OverlayPart::kMessage) {
            continue;
        }
        join_boxes_.emplace_back(part, other.area);
        if (nearest == 0 || gap(other.area) < gap(join_boxes_[nearest].second)) {
            nearest = join_boxes_.size() - 1u;
        }
    }
    hold_still();
    menu_.start_join(settings_);
    if (nearest > 0) {
        join_box(nearest);
    }
}

void Frontend::join_box(std::size_t number) {
    using Side = OptionsMenu::Side;
    join_at_ = number;
    const Area& a = join_boxes_.front().second;
    const Area& b = join_boxes_[number].second;
    const float x = a.x + a.width / 2.0f - b.x - b.width / 2.0f;
    const float y = a.y + a.height / 2.0f - b.y - b.height / 2.0f;
    const bool below = std::fabs(y) >= std::min(a.height, b.height) / 2.0f;
    menu_.join_with(settings_, join_boxes_[number].first,
                    below ? (y >= 0.0f ? Side::kBelow : Side::kAbove)
                          : (x >= 0.0f ? Side::kRight : Side::kLeft));
}

// The last part leaves its box at the place where it was, and is carried from there.
void Frontend::take_out() {
    constexpr float kEdge = 5.0f;
    constexpr float kHeight = 22.0f;
    const Area screen{0.0f, 0.0f, canvas_.width(), canvas_.height()};
    const PlacedPill& last = join_box_.pills.back();
    const Area& box = join_box_.area;
    Area from{box.x + last.x - kEdge, box.y + box.height + 4.0f, last.width + 2.0f * kEdge, kHeight};
    if (from.y + from.height > screen.height) {
        from.y = std::max(box.y - from.height - 4.0f, 0.0f);
    }
    menu_.take_out(settings_, from, screen);
    carried_ = false;
}

// While a box is being joined.  A and B are up to the menu.
bool Frontend::join_key(UiKey key) {
    const int x = key == UiKey::kLeft ? -1 : key == UiKey::kRight ? 1 : 0;
    const int y = key == UiKey::kUp ? -1 : key == UiKey::kDown ? 1 : 0;
    if (x != 0 || y != 0) {
        // Any other box, from the one that is chosen now
        std::vector<Area> areas;
        for (std::size_t i = 1; i < join_boxes_.size(); ++i) {
            areas.push_back(join_boxes_[i].second);
        }
        const int next = areas.empty() ? -1 : area_toward(areas, join_at_ - 1u, x, y);
        if (next >= 0) {
            join_box(static_cast<std::size_t>(next) + 1u);
        }
        return true;
    }
    switch (key) {
    case UiKey::kJoin: menu_.turn_join(settings_); return true;
    case UiKey::kLarger: take_out(); return true;
    case UiKey::kSmaller:
    case UiKey::kPageUp:
    case UiKey::kPageDown: return true;
    default: return false;
    }
}

const PlacedBox* Frontend::marked_box() const {
    return overlay_view_.box_of_id(static_cast<int>(menu_.part()));
}

OverlayPart Frontend::part_of(const PlacedBox& box) const {
    return static_cast<OverlayPart>(overlay_view_.id_of(box.leader));
}

void Frontend::choose_box(int x, int y) {
    const PlacedBox* const box = marked_box();
    const int next = box == nullptr ? -1 : overlay_view_.toward(box->leader, x, y);
    if (next < 0) {
        menu_.choose_next(settings_, x + y);
    } else {
        menu_.choose(settings_, static_cast<OverlayPart>(
                                    overlay_view_.id_of(static_cast<std::size_t>(next))));
    }
}

// The user moves one box, so all others stay where they are from now on.  Those in the
// status line belong to its panel.
void Frontend::keep_boxes() {
    const Area screen{0.0f, 0.0f, canvas_.width(), canvas_.height()};
    keep_sizes(settings_.overlay, overlay_view_, settings_.overlay_size); // pins do not shrink
    std::vector<std::pair<OverlayPart, Area>> free;
    for (const PlacedBox& box : overlay_view_.boxes()) {
        const OverlayItem item = settings_.overlay.item(part_of(box));
        const bool first = std::none_of(free.begin(), free.end(), [&](const auto& other) {
            return other.first == item.part;
        });
        if (item.pinned || !first) {
            continue;
        }
        if (item.part != menu_.part() && !in_status_line(box.place)) {
            free.emplace_back(item.part, box.area);
        }
    }
    for (const auto& [part, area] : free) {
        settings_.overlay.pin(part, area, screen);
    }
}

// Before a change to one box: it and all others get a place of their own.
void Frontend::hold_still() {
    const PlacedBox* const box = marked_box();
    if (box == nullptr || menu_.carrying()) {
        return;
    }
    const Area area = box->area;
    const bool stays = in_status_line(box->place) || settings_.overlay.item(menu_.part()).pinned;
    keep_boxes();
    if (!stays) {
        settings_.overlay.pin(menu_.part(), area, {0.0f, 0.0f, canvas_.width(), canvas_.height()});
    }
}

// Where the edge of a box would line up with one near it, or stand right beside it.
std::vector<float> Frontend::magnets(const Area& area, bool across) const {
    constexpr float kNear = 40.0f;
    constexpr float kGap = 3.0f;
    std::vector<float> result;
    const PlacedBox* const own = marked_box();
    for (const PlacedBox& box : overlay_view_.boxes()) {
        const Area& other = box.area;
        const float apart = across
            ? std::max(other.y - area.y - area.height, area.y - other.y - other.height)
            : std::max(other.x - area.x - area.width, area.x - other.x - other.width);
        if (&box == own || apart > kNear) {
            continue;
        }
        const float start = across ? other.x : other.y;
        const float size = across ? other.width : other.height;
        const float mine = across ? area.width : area.height;
        result.insert(result.end(), {start, start + size - mine, start + size + kGap,
                                     start - kGap - mine});
    }
    return result;
}

// Move the box that was picked up: by a step to the next line of the grid, or by a distance.
void Frontend::carry(float x, float y, bool to_line) {
    const PlacedBox* const box = marked_box();
    if (box == nullptr) {
        return;
    }
    const Area screen{0.0f, 0.0f, canvas_.width(), canvas_.height()};
    const Area now = box->area;
    if (!carried_) {
        carried_ = true;
        carried_area_ = now;
        carried_x_ = now.x;
        carried_y_ = now.y;
        keep_boxes();
    }
    // Its place is what was decided last, which may not be on the screen yet.
    carried_area_.width = now.width;
    carried_area_.height = now.height;
    const float grid = static_cast<float>(kGrids[settings_.overlay_grid]);
    const auto place = [&](float& exact, float& at, float step, bool across) {
        if (step == 0.0f) {
            return;
        }
        const float size = across ? now.width : now.height;
        const float whole = across ? screen.width : screen.height;
        const float limit = std::max(whole - size, 0.0f);
        // The edge that points to the side of the screen is on the grid, or the middle.
        const auto part_of_box = [&](float from) {
            const float middle = from + size / 2.0f;
            return across ? (middle < whole / 3.0f ? 0.0f : middle <= whole * 2.0f / 3.0f ? 0.5f : 1.0f)
                          : (middle < whole / 2.0f ? 0.0f : 1.0f);
        };
        const auto line_of = [&](float from) { // in lines from the middle of the screen
            return (from + size * part_of_box(from) - whole / 2.0f) / grid;
        };
        const auto on_line = [&](float from, float line) {
            return whole / 2.0f + line * grid - size * part_of_box(from);
        };
        const std::vector<float> stops = magnets(carried_area_, across);
        if (to_line) {
            constexpr float kMoved = 0.6f; // the numbers are rounded when they are saved
            constexpr float kOnLine = 0.07f;
            const bool forward = step > 0.0f;
            float next = at + step;
            if (grid > 0.0f) {
                const float line = line_of(at);
                next = on_line(at, forward ? std::floor(line + kOnLine) + 1.0f
                                           : std::ceil(line - kOnLine) - 1.0f);
                for (const float stop : stops) {
                    const bool closer = forward ? stop > at + kMoved && stop < next
                                                : stop < at - kMoved && stop > next;
                    next = closer ? stop : next;
                }
            }
            exact = at = std::clamp(next, 0.0f, limit);
            return;
        }
        exact = std::clamp(exact + step, 0.0f, limit);
        at = exact;
        if (grid <= 0.0f || exact <= 0.0f || exact >= limit) {
            return;
        }
        constexpr float kPull = 4.0f;
        float best = kPull;
        for (const float stop : stops) {
            if (std::fabs(stop - exact) < best && stop >= 0.0f && stop <= limit) {
                best = std::fabs(stop - exact);
                at = stop;
            }
        }
        if (best == kPull) {
            at = std::clamp(on_line(exact, std::round(line_of(exact))), 0.0f, limit);
        }
    };
    place(carried_x_, carried_area_.x, x, true);
    place(carried_y_, carried_area_.y, y, false);
    menu_.put(settings_, carried_area_, screen);
}

// The stick moves a box at once and as fast as it is pushed.  The d-pad goes from line to
// line, and faster after a while.
void Frontend::carry_held(Uint32 now_ms) {
    constexpr Uint32 kWaitMs = 180u; // until then it was a press, for one step
    constexpr float kSlow = 70.0f;   // in units per second
    constexpr float kFast = 340.0f;
    constexpr float kFasterMs = 900.0f;
    float x = 0.0f;
    float y = 0.0f;
    const bool stick = controls_.stick(x, y);
    if (!stick) {
        controls_.direction(x, y);
    }
    if (x == 0.0f && y == 0.0f) {
        held_since_ = 0;
        return;
    }
    if (held_since_ == 0) {
        held_since_ = std::max(now_ms, 1u);
        held_at_ = now_ms;
        return;
    }
    const Uint32 held = now_ms - held_since_;
    const float seconds = std::min(static_cast<float>(now_ms - held_at_) / 1000.0f, 0.05f);
    held_at_ = now_ms;
    if (stick) {
        const float step = kFast * std::hypot(x, y) * seconds; // finer when pushed a little
        carry(x * step, y * step, false);
        return;
    }
    if (held < kWaitMs) {
        return;
    }
    const float faster = std::min(static_cast<float>(held - kWaitMs) / kFasterMs, 1.0f);
    const float step = (kSlow + (kFast - kSlow) * faster) * seconds;
    carry(x * step, y * step, false);
}

bool Frontend::arrange_key(UiKey key) {
    if (menu_.joining()) {
        carried_ = false;
        return join_key(key);
    }
    const int x = key == UiKey::kLeft ? -1 : key == UiKey::kRight ? 1 : 0;
    const int y = key == UiKey::kUp ? -1 : key == UiKey::kDown ? 1 : 0;
    if (x != 0 || y != 0) {
        if (menu_.carrying()) {
            float stick_x = 0.0f;
            float stick_y = 0.0f;
            if (!controls_.stick(stick_x, stick_y)) { // it moves the box by itself
                carry(static_cast<float>(x), static_cast<float>(y), true);
            }
        } else {
            choose_box(x, y);
        }
        return true;
    }
    carried_ = false; // its size may change, or another one is next
    switch (key) {
    case UiKey::kPageUp: menu_.step_grid(settings_, -1); return true;
    case UiKey::kPageDown: menu_.step_grid(settings_, 1); return true;
    case UiKey::kSmaller:
    case UiKey::kLarger:
        hold_still();
        menu_.resize(settings_, key == UiKey::kLarger ? 1 : -1);
        return true;
    case UiKey::kJoin: start_join(); return true;
    default: return false;
    }
}

// Everything but B, while the page is not large, and the buttons that close the menu.
bool Frontend::manual_key(UiKey key) {
    Booklet& book = menu_view_.booklet();
    const bool large = book.zoomed();
    switch (key) {
    case UiKey::kLeft: large ? book.move(-1, 0) : book.turn(-1); return true;
    case UiKey::kRight: large ? book.move(1, 0) : book.turn(1); return true;
    case UiKey::kUp:
    case UiKey::kDown:
        if (large) {
            book.move(0, key == UiKey::kUp ? -1 : 1);
        }
        return true;
    case UiKey::kPageUp: book.turn(-1); return true;
    case UiKey::kPageDown: book.turn(1); return true;
    case UiKey::kAccept: book.toggle_zoom(); return true;
    case UiKey::kBack:
        if (large) {
            book.toggle_zoom();
        }
        return large;
    case UiKey::kMenu:
    case UiKey::kStart:
    case UiKey::kEscape:
    case UiKey::kNone: return false;
    default: return true;
    }
}

// A part is about to leave its box.  That can make room, but nothing gets larger from it.
void Frontend::before_detaching(int direction) {
    const MenuItem item = menu_.selected_item(settings_);
    // The list of parts changes their places, too.
    const bool in_list = menu_.page() == MenuPage::kOverlay && overlay_part(item) >= 0;
    const OverlayPart part = in_list ? static_cast<OverlayPart>(overlay_part(item)) : menu_.part();
    const Join joined = settings_.overlay.item(part).joined;
    const bool alone = item == MenuItem::kJoin
        && joined == (direction > 0 ? Join::kBelow : Join::kBeside);
    const bool leaves = in_list
        || (menu_.page() == MenuPage::kOverlayPart && (alone || item == MenuItem::kPlace));
    if (leaves && settings_.overlay.leader(part) != part) {
        keep_sizes(settings_.overlay, overlay_view_, settings_.overlay_size);
    }
}

void Frontend::menu_key(UiKey key) {
    if (menu_.page() == MenuPage::kJukebox && jukebox_key(key)) {
        return;
    }
    if (menu_.page() == MenuPage::kArrange && arrange_key(key)) {
        return;
    }
    if (menu_.page() == MenuPage::kManual && manual_key(key)) {
        return;
    }
    if (key == UiKey::kNone) { // such as the end of a press
        return;
    }
    if (peeking_) {
        peeking_ = false;
        return;
    }
    if (key == UiKey::kSmaller && menu_.picture(settings_).overlay) {
        peeking_ = true;
        return;
    }
    const MenuPage page = menu_.page();
    const Rumble rumble = settings_.rumble;
    MenuAction action = MenuAction::kNone;
    switch (key) {
    case UiKey::kUp:
        menu_.move(settings_, -1);
        break;
    case UiKey::kDown:
        menu_.move(settings_, 1);
        break;
    case UiKey::kLeft:
        before_detaching(-1);
        menu_.adjust(settings_, -1);
        break;
    case UiKey::kRight:
        before_detaching(1);
        menu_.adjust(settings_, 1);
        break;
    case UiKey::kAccept:
        if (menu_.selected_item(settings_) == MenuItem::kTypeCode) {
            type_random_code();
            break;
        }
        if (menu_.page() == MenuPage::kOverlayPart) {
            before_detaching(1);
        }
        action = menu_.activate(settings_);
        break;
    case UiKey::kBack:
    case UiKey::kEscape:
        menu_.back(settings_);
        break;
    case UiKey::kMenu:
    case UiKey::kStart:
        menu_.close();
        break;
    default:
        return;
    }
    if (menu_.page() == MenuPage::kJukebox && page != MenuPage::kJukebox) {
        jukebox_.set_picking(menu_.picking());
        jukebox_.open(settings_.jukebox);
    }
    apply_chr();
    apply_palette();
    apply_background();
    if (settings_.rumble != rumble) {
        start_shaking({0.8f, 0.6f, 300.0}); // to feel the choice
    }
    render_job(); // show changed picture options at once
    if (!menu_.is_open()) {
        leave_menu();
        run_menu_action(action);
    }
}

void Frontend::run_menu_action(MenuAction action) {
    switch (action) {
    case MenuAction::kNone:
        break;
    case MenuAction::kSaveState:
        save_slot();
        break;
    case MenuAction::kLoadState:
        load_slot();
        break;
    case MenuAction::kRetry:
        retry();
        break;
    case MenuAction::kSameCode:
        start_random(true);
        break;
    case MenuAction::kEndRandom:
        end_random();
        break;
    case MenuAction::kNewCode:
        start_random(false);
        break;
    case MenuAction::kSaveReplay:
        save_replay();
        break;
    case MenuAction::kWatchReplay:
        watch_replay();
        break;
    case MenuAction::kReset:
        if (waits_for_reset(machine_)) {
            go_on_to_second_quest();
        } else if (random_run()) {
            end_random();
        } else {
            boot(launch_options());
        }
        break;
    case MenuAction::kStartGame:
        boot(settings_.boot);
        break;
    case MenuAction::kExit:
        log_.info("exit chosen in the menu");
        mode_ = Mode::kQuit;
        break;
    }
}

// --- Loop ------------------------------------------------------------------

void Frontend::picker_key(UiKey key) {
    switch (key) {
    case UiKey::kUp:
        browser_.move(-1);
        break;
    case UiKey::kDown:
        browser_.move(1);
        break;
    case UiKey::kLeft:
    case UiKey::kBack:
    case UiKey::kEscape:
        (void)browser_.parent();
        break;
    case UiKey::kRight:
    case UiKey::kAccept: {
        const BrowserEntry* entry = browser_.selected();
        if (entry == nullptr) {
            break;
        }
        status_.clear();
        const std::string path = browser_.selected_path();
        if (entry->directory) {
            (void)browser_.open(path, &status_);
        } else {
            (void)start_rom(path);
        }
        break;
    }
    case UiKey::kStart:
        mode_ = Mode::kQuit;
        break;
    default:
        break;
    }
}

void Frontend::handle_events() {
    controls_.set_map(settings_.pad_map);
    controls_.set_turn(settings_.turn_controls ? settings_.turn : Turn::kOff);
    const auto dispatch = [this](UiKey key) {
        if (key == UiKey::kQuit) {
            mode_ = Mode::kQuit;
        } else if (mode_ == Mode::kPicker) {
            picker_key(key);
        } else if (mode_ == Mode::kGame && menu_.is_open()) {
            menu_key(key);
        } else if (mode_ == Mode::kGame && key == UiKey::kMenu) {
            open_menu();
        } else if (mode_ == Mode::kGame && key == UiKey::kPreviousMusic) {
            skip_music(-1);
        } else if (mode_ == Mode::kGame && key == UiKey::kNextMusic) {
            skip_music(1);
        } else if (mode_ == Mode::kGame && key == UiKey::kRetry) {
            retry();
        } else if (mode_ == Mode::kGame && key == UiKey::kEscape) {
            mode_ = Mode::kQuit;
        }
    };
    SDL_Event event;
    while (mode_ != Mode::kQuit && SDL_PollEvent(&event) != 0) {
        if (event.type == SDL_QUIT) {
            mode_ = Mode::kQuit;
        } else if (event.type == SDL_DROPFILE) {
            if (event.drop.file != nullptr) {
                (void)start_rom(event.drop.file);
                SDL_free(event.drop.file);
            }
        } else {
            controls_.set_menu_open(mode_ == Mode::kPicker || menu_.is_open());
            dispatch(controls_.handle_event(event, log_));
        }
    }
    const UiKey repeated = controls_.repeat(SDL_GetTicks());
    const bool carrying = mode_ == Mode::kGame && arranging() && menu_.carrying() && !menu_.joining();
    if (carrying) {
        carry_held(SDL_GetTicks());
    } else {
        carried_ = false;
        held_since_ = 0;
    }
    const bool direction = repeated == UiKey::kLeft || repeated == UiKey::kRight
        || repeated == UiKey::kUp || repeated == UiKey::kDown;
    if (repeated != UiKey::kNone && !(carrying && direction)) {
        dispatch(repeated);
    }
}

// Another tune while the game goes on.  The sound worker rests now.
void Frontend::skip_music(int direction) {
    if (!audio_.is_open() || use_route_) {
        return;
    }
    if (music_.skip(direction)) {
        show_message(music_.name(), kMessageFrames);
    } else if (track_index(machine_.music_track) >= 0) {
        show_message(settings_.music_files == nullptr ? "STILL READING THE MUSIC FOLDER"
                                                      : "THERE IS NO MUSIC IN THE FOLDER",
                     kMessageFrames);
    }
}

void Frontend::shake() {
    const RumbleWatch::Hit hit = rumble_.take();
    if (hit == RumbleWatch::Hit::kNone || use_route_
        || (machine_.ram[kDemoFlag] & 0x80u) != 0u) {
        return;
    }
    switch (hit) {
    case RumbleWatch::Hit::kSmall: start_shaking({0.25f, 0.45f, 70.0}); break;
    case RumbleWatch::Hit::kBig: start_shaking({0.65f, 0.55f, 180.0}); break;
    default: start_shaking({1.0f, 0.8f, 450.0}); break;
    }
}

// For the setting OFF nothing starts.  A weaker one does not cut a stronger one short.
void Frontend::start_shaking(const Shake& shake) {
    constexpr float kSoft = 0.55f;
    if (settings_.rumble == Rumble::kOff
        || (shaking_ && clock_.ms_since(shake_start_) < shake_.milliseconds
            && shake.heavy + shake.light < shake_.heavy + shake_.light)) {
        return;
    }
    const float force = settings_.rumble == Rumble::kStrong ? 1.0f : kSoft;
    shake_ = shake;
    shake_start_ = SDL_GetPerformanceCounter();
    shaking_ = true;
    send_vibration(shake.heavy * force, shake.light * force);
}

// Once per pass of the loop, also in the menu.
void Frontend::end_shaking() {
    if (shaking_ && clock_.ms_since(shake_start_) >= shake_.milliseconds) {
        shaking_ = false;
        send_vibration(0.0f, 0.0f);
    }
}

void Frontend::send_vibration(float heavy, float light) {
    if (!options_.vibrate) {
        controls_.rumble(heavy, light);
        return;
    }
    const std::string report = options_.vibrate(heavy, light);
    if (!report.empty()) {
        log_.info("%s", report.c_str());
    }
}

void Frontend::show_message(const std::string& text, int frames) {
    constexpr float kLeast = 0.15f; // some are given again every frame
    const float seconds = std::max(static_cast<float>(frames) / 60.0f, kLeast);
    if (text == message_) {
        toast_.leaving = false;
        message_left_ = std::max(message_left_, seconds);
        return;
    }
    message_ = text;
    message_left_ = seconds;
    toast_ = Toast{0.0f};
}

void Frontend::step_message(float elapsed) {
    if (message_.empty()) {
        return;
    }
    const auto step = [&] {
        toast_.motion = !settings_.motion ? MessageMotion::kNone
            : toast_.leaving ? settings_.message_out : settings_.message_in;
        const float seconds = message_motion_seconds(toast_.motion, message_);
        return seconds > 0.0f ? elapsed / seconds : 1.0f;
    };
    toast_.age += elapsed;
    if (!toast_.leaving) {
        toast_.amount = std::min(toast_.amount + step(), 1.0f);
        message_left_ -= toast_.amount >= 1.0f ? elapsed : 0.0f;
        toast_.leaving = message_left_ <= 0.0f;
        return;
    }
    toast_.amount -= step();
    if (toast_.amount <= 0.0f) {
        message_.clear();
    }
}

// How a message comes and goes, again and again while its settings change.
Toast Frontend::demo_toast(float elapsed) {
    const MenuItem item = menu_.is_open() && menu_.page() == MenuPage::kOverlayPart
        ? menu_.selected_item(settings_) : MenuItem::kBack;
    if (item != MenuItem::kMessageIn && item != MenuItem::kMessageOut) {
        demo_item_ = MenuItem::kBack;
        return {};
    }
    demo_time_ = item == demo_item_ ? demo_time_ + elapsed : 0.0f;
    demo_item_ = item;
    std::vector<Pill> pills = overlay_pills(true);
    std::string text;
    for (const Pill& pill : pills) {
        text = pill.message ? pill.value : text;
    }
    constexpr float kRest = 0.9f;
    constexpr float kPause = 0.5f;
    const MessageMotion in = settings_.motion ? settings_.message_in : MessageMotion::kNone;
    const MessageMotion out = settings_.motion ? settings_.message_out : MessageMotion::kNone;
    const float in_time = message_motion_seconds(in, text);
    const float out_time = message_motion_seconds(out, text);
    const float now = std::fmod(demo_time_, in_time + kRest + out_time + kPause);
    Toast toast{1.0f, false, in, now};
    if (now < in_time) {
        toast.amount = now / in_time;
    } else if (now >= in_time + kRest) {
        toast.leaving = true;
        toast.motion = out;
        toast.amount = out_time > 0.0f ? 1.0f - (now - in_time - kRest) / out_time : 0.0f;
    }
    return toast;
}

// The picture for the current menu page, in the chosen colors.  nullptr when the
// page has none or it is not ready yet.
const Display::Inset* Frontend::menu_inset() {
    const MenuPicture wanted = menu_.picture(settings_);
    if (!wanted.shown || wanted.overlay) {
        return nullptr;
    }
    const recca::VideoFrame* const frame =
        wanted.current_game ? &frame_ : previews_->find(wanted.boot);
    if (frame == nullptr) {
        return nullptr;
    }
    recca::render_frame_with_sprite_limit(*frame, machine_.chr, inset_framebuffer_,
                                          kAllSprites, settings_.swap);
    if (wanted.boot.unused_enemy > 0) {
        // The quarter of the screen with the enemy, twice as large.
        const std::size_t left = wanted.boot.unused_enemy == 1 ? 0u : recca::kScreenWidth / 2u;
        constexpr std::size_t kTop = 20;
        inset_whole_ = inset_framebuffer_;
        for (std::size_t y = 0; y < recca::kScreenHeight; ++y) {
            for (std::size_t x = 0; x < recca::kScreenWidth; ++x) {
                inset_framebuffer_[y * recca::kScreenWidth + x] =
                    inset_whole_[(kTop + y / 2u) * recca::kScreenWidth + left + x / 2u];
            }
        }
    }
    recca::framebuffer_to_rgba(inset_framebuffer_, palette_, inset_picture_.rgba.data());
    inset_ = {inset_picture_.rgba.data(), menu_view_.picture_area(),
              menu_view_.picture_opacity()};
    return &inset_;
}

// During play the game stops drawing its field near line 208 and puts the status line
// below it, or nothing in some boss fights.  No other screen is divided there.
bool divided_for_status(const recca::VideoFrame& frame) {
    constexpr int kFirstLine = 203;
    constexpr int kLastLine = 215;
    constexpr std::uint8_t kDrawing = 0x18u; // background and sprites in PPUMASK
    return std::any_of(frame.events.begin(), frame.events.end(),
                       [](const recca::VideoEvent& event) {
        return event.kind == recca::VideoEvent::kPpuWrite && event.scanline >= kFirstLine
            && event.scanline <= kLastLine
            && (event.addr == 0x2006u
                || (event.addr == 0x2001u && (event.value & kDrawing) == 0u));
    });
}

// Follow what the game shows, but not for a single odd frame between two screens.
void Frontend::watch_status_line() {
    constexpr int kSettleFrames = 4;
    const bool divided = divided_for_status(frame_);
    status_frames_ = divided == has_status_ ? 0 : status_frames_ + 1;
    if (status_frames_ >= kSettleFrames) {
        has_status_ = divided;
        status_frames_ = 0;
    }
}

constexpr int kFieldLines = 208; // above the status line

// While the overlay is changed, the screen is as it will be during play.
bool Frontend::status_shown() const {
    return has_status_ || arranging()
        || (menu_.is_open() && menu_.page() == MenuPage::kOverlayText);
}

Display::Lines Frontend::shown_lines() const {
    constexpr int kCropped = 8;
    const int first = settings_.crop_edges ? kCropped : 0;
    const int last = settings_.status_line == StatusLine::kCutOff && status_shown() ? kFieldLines
                                                         : static_cast<int>(kGameHeight) - first;
    return {first, last - first};
}

Canvas& Frontend::new_canvas() {
    int width = 0;
    int height = 0;
    display_.set_turn(settings_.turn);
    display_.output_size(width, height);
    canvas_.set_overlay_face(settings_.overlay_font);
    canvas_.begin(width, height);
    return canvas_;
}

// Where the game is on the screen, in pixels.
Viewport Frontend::game_view() const {
    int width = 0;
    int height = 0;
    display_.output_size(width, height);
    return compute_viewport(width, height, kGameWidth, shown_lines().count, settings_.scaling,
                            settings_.aspect, settings_.picture_side, settings_.picture_size);
}

// The same on the canvas.
Area Frontend::game_area() const {
    int width = 0;
    int height = 0;
    display_.output_size(width, height);
    const Viewport view = game_view();
    const float unit = canvas_.width() / static_cast<float>(width);
    return {static_cast<float>(view.x) * unit, static_cast<float>(view.y) * unit,
            static_cast<float>(view.width) * unit, static_cast<float>(view.height) * unit};
}

// Just enough detail for the screen; the worker rests while this runs.
void Frontend::choose_smooth_scale() {
    const int lines = shown_lines().count;
    const Viewport view = game_view();
    smooth_scale_ = std::clamp((view.height + lines - 1) / lines, recca::kSmoothMin,
                               recca::kSmoothMax);
}

// The panel over the game's status line on the canvas, or false when there is none.
bool Frontend::covered_line(Area& area) const {
    if (settings_.status_line != StatusLine::kCovered || !status_shown()) {
        return false;
    }
    int width = 0;
    int height = 0;
    display_.output_size(width, height);
    const Viewport view = game_view();
    const Display::Lines lines = shown_lines();
    const float unit = canvas_.width() / static_cast<float>(width);
    const float field = static_cast<float>(view.height) * static_cast<float>(kFieldLines - lines.first)
        / static_cast<float>(lines.count);
    // To the pixel, so that nothing of the line below shines through.
    const float top = std::floor(static_cast<float>(view.y) + field);
    area = {static_cast<float>(view.x) * unit, top * unit, static_cast<float>(view.width) * unit,
            (static_cast<float>(view.y + view.height) - top) * unit};
    return true;
}

// With samples, parts that have nothing to show now get an example.
std::vector<Pill> Frontend::overlay_pills(bool samples) const {
    const std::string score = score_text(machine_);
    const bool started = !score.empty();
    std::vector<Pill> pills;
    for (const OverlayItem& item : settings_.overlay.items()) {
        Pill pill;
        pill.id = static_cast<int>(item.part);
        switch (item.part) {
        case OverlayPart::kFps:
            pill.value = fps_text_;
            pill.detail = work_text_;
            break;
        case OverlayPart::kMusic:
            pill.value = audio_.is_open() ? music_name_ : "";
            pill.note = pill.glows = true;
            pill.scrolls = settings_.motion;
            pill.most = static_cast<float>(kMusicWidths[settings_.music_width]);
            break;
        case OverlayPart::kScore:
            pill.label = "SCORE";
            pill.value = score;
            break;
        case OverlayPart::kHighScore:
            pill.label = "HIGH";
            pill.value = started ? high_score_text(machine_) : "";
            break;
        case OverlayPart::kLives:
            pill.label = "LIVES";
            pill.value = started ? std::to_string(lives(machine_)) : "";
            pill.glows = true;
            break;
        case OverlayPart::kEnergy:
            pill.label = "ENERGY";
            pill.marks = started ? energy(machine_) : -1;
            pill.mark_count = kEnergyMax;
            pill.arrows = true;
            break;
        case OverlayPart::kSpeed:
            pill.label = "SPEED";
            pill.marks = started ? ship_speed(machine_) : -1;
            pill.value = started ? std::to_string(pill.marks) : "";
            pill.glows = true;
            break;
        case OverlayPart::kTime:
            pill.label = "TIME";
            pill.value = started ? time_text(machine_) : "";
            break;
        case OverlayPart::kButtons:
            pill.buttons = machine_.controller_state;
            break;
        case OverlayPart::kBoss:
            if (boss_.fighting()) {
                pill.label = boss_.name();
                pill.level = boss_.level();
                pill.value = boss_.points() > 0 ? std::to_string(boss_.points()) : "";
                pill.glows = true;
            }
            break;
        case OverlayPart::kMessage:
            pill.message = true;
            pill.value = samples ? "" : message_;
            break;
        case OverlayPart::kCount:
            break;
        }
        if (samples && pill.empty()) {
            constexpr const char* kSamples[] = {"60 FPS", "MUSIC NAME", "0012300", "0098700", "3",
                                                "", "2", "01:23:45", "", "40", "A MESSAGE"};
            static_assert(sizeof(kSamples) / sizeof(kSamples[0]) == kOverlayParts);
            pill.value = kSamples[static_cast<std::size_t>(item.part)];
            pill.marks = item.part == OverlayPart::kEnergy ? 5
                : item.part == OverlayPart::kSpeed ? 2 : -1;
            if (item.part == OverlayPart::kBoss) {
                pill.label = "BOSS";
                pill.level = 0.6f;
            }
        }
        pill.place = item.place;
        pill.joined = item.joined;
        pill.pinned = item.pinned;
        pill.x = static_cast<float>(item.x);
        pill.y = static_cast<float>(item.y);
        pill.size = item.size;
        if (!settings_.overlay_labels) {
            pill.label.clear();
        }
        pills.push_back(std::move(pill));
    }
    if (!samples) {
        if (Pill extra = run_pill(); !extra.empty()) {
            pills.push_back(std::move(extra));
        }
    }
    return pills;
}

// The box that the user moves, marked, and the box's place as far as it could go.
void Frontend::draw_arranging(const Theme& theme) {
    const PlacedBox* const box = marked_box();
    if (box == nullptr) {
        return;
    }
    const Area around{box->area.x - 4.0f, box->area.y - 4.0f, box->area.width + 8.0f,
                      box->area.height + 8.0f};
    canvas_.set_layer(0.0f, 0.0f, 1.0f);
    if (menu_.joining()) { // the others that it could be joined with
        for (const PlacedBox& other : overlay_view_.boxes()) {
            if (&other != box && part_of(other) != OverlayPart::kMessage) {
                canvas_.frame({other.area.x - 3.0f, other.area.y - 3.0f, other.area.width + 6.0f,
                               other.area.height + 6.0f}, 5.0f, 0.8f, with_opacity(theme.text, 0.45f));
            }
        }
    }
    const bool strong = menu_.carrying() || menu_.joining();
    canvas_.frame(around, 6.0f, strong ? 2.4f : 1.2f, strong ? theme.second : theme.text);
}

void Frontend::draw_grid(const Theme& theme) {
    const float grid = static_cast<float>(kGrids[settings_.overlay_grid]);
    if (!menu_.carrying() || grid <= 0.0f) {
        return;
    }
    canvas_.set_layer(0.0f, 0.0f, 1.0f);
    const Color color = with_opacity(theme.text, 0.13f);
    // From the middle, so that both sides are alike.
    for (float x = std::fmod(canvas_.width() / 2.0f, grid); x < canvas_.width(); x += grid) {
        canvas_.box({x, 0.0f, 0.5f, canvas_.height()}, 0.0f, color);
    }
    for (float y = std::fmod(canvas_.height() / 2.0f, grid); y < canvas_.height(); y += grid) {
        canvas_.box({0.0f, y, canvas_.width(), 0.5f}, 0.0f, color);
    }
}

void Frontend::draw_overlay(const Theme& theme, float elapsed, const Area* status_line) {
    const Area game = game_area();
    const Area* const beside = settings_.overlay_beside ? &game : nullptr;
    overlay_view_.draw(canvas_, theme, settings_.overlay_size, settings_.overlay_look,
                       overlay_pills(menu_.is_open()), elapsed, settings_.motion, status_line,
                       beside, menu_.is_open() ? demo_toast(elapsed) : toast_,
                       steady_step(canvas_, settings_.overlay_size, overlay_pills(true), status_line,
                                   beside));
    if (over_frames_ > 0 && !menu_.is_open()) {
        draw_run_over(canvas_, theme, over_, game);
    }
}

// The whole screen as it looks in the game, but small, with stripes on what is not the game.
// Below it is one of its boxes in its real size.
void Frontend::draw_small_screen(const Theme& theme, float elapsed, const Area* status_line) {
    constexpr Area kSpace = MenuView::kPicture;
    const Area whole{0.0f, 0.0f, canvas_.width(), canvas_.height()};
    const float size = kSpace.width / whole.width;
    const float left = (whole.width - Canvas::kLayoutWidth) / 2.0f; // like the menu
    const float top = (whole.height - Canvas::kLayoutHeight) / 2.0f;
    const Area small{left + kSpace.x, top + kSpace.y, kSpace.width, whole.height * size};
    const Area game = game_area();
    canvas_.set_layer(0.0f, 0.0f, menu_view_.picture_opacity());
    const std::size_t start = canvas_.mark();
    canvas_.box(whole, 0.0f, Color{0, 0, 0});
    draw_edit_areas(canvas_, theme, whole, game, nullptr);
    const std::size_t above = canvas_.mark();
    if (status_line != nullptr) {
        draw_status_panel(canvas_, *status_line);
    }
    draw_overlay(theme, elapsed, status_line);
    const MenuItem item = menu_.selected_item(settings_);
    const int chosen = menu_.page() == MenuPage::kOverlayPart ? static_cast<int>(menu_.part())
        : menu_.page() == MenuPage::kOverlay ? overlay_part(item) : -1;
    canvas_.set_layer(0.0f, 0.0f, menu_view_.picture_opacity());
    const std::vector<PlacedBox>& boxes = overlay_view_.boxes();
    const PlacedBox* const box = chosen >= 0 ? overlay_view_.box_with(chosen)
        : boxes.empty() ? nullptr : &boxes.front();
    if (box != nullptr && chosen >= 0) {
        const Area& at = box->area;
        canvas_.frame({at.x - 5.0f, at.y - 5.0f, at.width + 10.0f, at.height + 10.0f}, 6.0f, 3.0f,
                      theme.text);
    }
    canvas_.shrink(start, small);
    canvas_.frame(small, 0.0f, 1.2f, theme.edge);

    // Exactly the box from above, or only the chosen part of it if it is too wide.
    const float below = small.y + small.height + 12.0f;
    const Area space{small.x, below + 14.0f, small.width,
                     top + kSpace.y + kSpace.height - below - 14.0f};
    std::vector<Pill> pills = overlay_pills(true);
    PlacedBox real;
    if (box != nullptr) {
        real = real_size_box(canvas_, space, pills, *box, chosen);
    } else if (chosen >= 0) { // it is off, so as it would be
        pills.erase(std::remove_if(pills.begin(), pills.end(), [chosen](const Pill& pill) {
            return pill.id != chosen;
        }), pills.end());
        Pill& pill = pills.front();
        pill.place = Place::kTopMiddle;
        pill.joined = Join::kNo;
        pill.pinned = false;
        if (pill.message && pill.size == 0) {
            pill.size = std::min(static_cast<int>(settings_.overlay_size) + 2,
                                 static_cast<int>(OverlaySize::kCount));
        }
        const int step = pill.message ? 0
            : steady_step(canvas_, settings_.overlay_size, overlay_pills(true), status_line,
                          settings_.overlay_beside ? &game : nullptr);
        Placement placed = place_pills(canvas_, space, overlay_font(settings_.overlay_size), pills,
                                       step, true);
        if (!placed.boxes.empty()) {
            real = real_size_box(canvas_, space, pills, placed.boxes.front(), chosen);
        }
    }
    if (!real.pills.empty()) {
        const std::string title = "REAL SIZE";
        (void)canvas_.text(small.x + (small.width - canvas_.text_width(Font::kSmall, title)) / 2.0f,
                           below, Font::kSmall, title, theme.dim);
        draw_box(canvas_, theme, settings_.overlay_look, pills, real, real.area.width, 0.0f, {},
                 static_cast<float>(SDL_GetTicks()) / 1000.0f);
    }

    recca::render_frame_with_sprite_limit(frame_, machine_.chr, inset_framebuffer_, kAllSprites,
                                          picture_swap());
    recca::framebuffer_to_rgba(inset_framebuffer_, palette_, inset_picture_.rgba.data());
    const Display::Lines lines = shown_lines();
    inset_ = {inset_picture_.rgba.data(),
              canvas_.to_screen({small.x + game.x * size, small.y + game.y * size, game.width * size,
                                 game.height * size}),
              menu_view_.picture_opacity(), above, lines.first, lines.count};
}

void Frontend::present_game() {
    const Uint64 now = SDL_GetPerformanceCounter();
    const float elapsed = std::min(
        static_cast<float>(now - presented_at_)
            / static_cast<float>(SDL_GetPerformanceFrequency()), 0.05f);
    presented_at_ = now;
    const Theme colors = theme();
    peeking_ = peeking_ && menu_.is_open();
    menu_view_.advance(menu_, settings_, elapsed);
    (void)new_canvas();
    choose_smooth_scale();
    Area line{};
    const bool covered = covered_line(line);
    if (covered) {
        canvas_.set_layer(0.0f, 0.0f, 1.0f);
        draw_status_panel(canvas_, line);
    }
    if (settings_.hitboxes && machine_.ram[game::kGameActive] != 0u) {
        const Display::Lines lines = shown_lines();
        canvas_.set_layer(0.0f, 0.0f, 1.0f);
        draw_hitboxes(canvas_, hitboxes_, game_area(), lines.first, lines.count);
    }
    if (arranging()) {
        canvas_.set_layer(0.0f, 0.0f, 1.0f);
        draw_edit_areas(canvas_, colors, {0.0f, 0.0f, canvas_.width(), canvas_.height()}, game_area(),
                        covered ? &line : nullptr);
        draw_grid(colors);
    }
    if (!menu_.is_open()) {
        step_message(elapsed);
    }
    if (!menu_.is_open() || arranging() || peeking_) {
        draw_overlay(colors, elapsed, covered ? &line : nullptr);
    }
    if (arranging()) {
        draw_arranging(colors);
    }
    const Display::Inset* inset = nullptr;
    if (menu_view_.visible() && !peeking_) {
        const PlacedBox* const box = arranging() ? marked_box() : nullptr;
        menu_view_.draw(canvas_, colors, menu_, settings_, player_,
                        box == nullptr ? nullptr : &box->area);
        inset = menu_inset();
        if (menu_.page() == MenuPage::kManual) {
            constexpr float kAround = 9.0f;
            canvas_.set_layer(0.0f, 0.0f, 1.0f);
            const Area space = canvas_.to_screen({kAround, kAround, canvas_.width() - 2.0f * kAround,
                                                  canvas_.height() - kAround - MenuView::kBookletFooter});
            const std::size_t under = canvas_.mark();
            menu_view_.draw_booklet_footer(canvas_, colors);
            display_.set_booklet(menu_view_.booklet().draw(space, menu_view_.picture_opacity()), under);
        }
        if (menu_.picture(settings_).overlay) {
            draw_small_screen(colors, elapsed, covered ? &line : nullptr);
            inset = &inset_;
        }
    }
    display_.present(picture_.rgba.data(), picture_.width, picture_.height, shown_lines(),
                     settings_, &canvas_, inset);
}

void Frontend::update_scores() {
    if (options_.scores_path.empty() || use_route_ || replay_ != nullptr) {
        return;
    }
    HighScores current{};
    if (!read_high_scores(machine_, current)) {
        return;
    }
    if (restore_scores_) {
        restore_scores_ = false;
        write_high_scores(machine_, scores().best);
        current = scores().best;
    }
    // Wait until the game has finished writing a new entry.
    if (current != seen_scores_) {
        seen_scores_ = current;
        score_changed_at_ = machine_.frame;
        return;
    }
    if (machine_.frame - score_changed_at_ != kScoreSettleFrames
        || current == scores().best || !valid_high_scores(current)) {
        return;
    }
    scores().best = current;
    if (!scores().known) {
        scores().known = true; // the built-in table, nothing to save yet
        return;
    }
    files_.post([this, path = scores().path, best = current] {
        const bool saved = save_high_scores(path, best);
        log_.info("high scores %s", saved ? "saved" : "could not be saved");
    });
}

// The game asks for the console's RESET button on its last screen.  START does it here.
bool Frontend::watch_last_screen(std::uint8_t buttons) {
    if (!waits_for_reset(machine_)) {
        return false;
    }
    show_message("PRESS START FOR AREA 1", 2);
    if ((buttons & button_bit(Button::kStart)) == 0u) {
        return false;
    }
    go_on_to_second_quest();
    return true;
}

void Frontend::go_on_to_second_quest() {
    log_.info("reset on the last screen: the second quest");
    reset_to_title(machine_);
    write_time_limit(machine_, run_.rules().boot.time_limit);
    run_.begin_title();
    enter_game();
    show_message("NORMAL GAME NOW STARTS AT AREA 1", kStartMessageFrames);
}

void Frontend::step_game() {
    const Uint64 start = SDL_GetPerformanceCounter();
    if (!use_route_ && replay_ == nullptr && controls_.rewinding() && !waits_for_reset(machine_)) {
        rewind();
        return;
    }
    if (rewinding_) { // let go
        rewinding_ = false;
        controls_.ignore_held();
        audio_.stop();
    }
    std::uint8_t buttons = machine_.controller_state;
    std::uint8_t flags = 0;
    if (!use_route_) {
        buttons = player_buttons();
        flags = run_flags();
        constexpr int kFaster = 4;
        const int times = replay_ != nullptr
                && (buttons & (button_bit(Button::kA) | button_bit(Button::kB))) != 0u
            ? kFaster : 1;
        for (int time = 0; replay_ != nullptr && time < times; ++time) {
            if (!replay_reader_->next(buttons, flags)) {
                end_replay();
                buttons = 0;
                flags = run_flags();
            } else if (time + 1 < times) { // not shown or heard
                (void)run_.play(buttons, flags);
                machine_.flush_audio();
                (void)machine_.apu.take_samples();
            }
        }
        if (replay_ == nullptr) {
            if (watch_last_screen(buttons)) {
                buttons = 0;
            }
            if (rush_over_ && (buttons & button_bit(Button::kStart)) != 0u) {
                retry();
                buttons = 0;
            }
            if (!assisted_ && (settings_.autofire || (flags & kRunAssists) != 0u)) {
                use_scores(true);
            }
            if (watch_game_over()) {
                buttons = 0;
            }
            rewind_buffer_.add(run_, recording_.frames);
            recording_.add(buttons, flags);
        }
    }
    // The picture of a frame shows the sprites that the game placed in the frame before.
    hitboxes_ = find_hitboxes(machine_);
    const bool goes_on = run_.play(buttons, flags, [this] { rumble_.look(machine_); });
    boss_.update(machine_);
    shake();
    if (!goes_on) {
        mode_ = Mode::kQuit;
        return;
    }
    if (!use_route_) {
        watch_records();
        const BootOptions& started = run_.rules().boot;
        if (run_.stage_began() && replay_ == nullptr && started.mode != StartMode::kBossPractice
            && started.mode != StartMode::kBossRush && stage_part(started) == nullptr) {
            retry_ = run_.save();
            retry_assisted_ = assisted_;
        }
    }
    show_frame(start, true);
}

void Frontend::show_frame(Uint64 start, bool sound) {
    watch_status_line();
    parts_.game = clock_.ms_since(start);
    renderer_->start();
    if (sound) {
        synthesizer_->start();
    }
    renderer_->wait();
    const double work_ms = clock_.ms_since(start);
    parts_.picture = work_ms - parts_.game;

    // The picture does not have to wait for the sound.
    const Uint64 drawing = SDL_GetPerformanceCounter();
    present_game();
    const double draw_ms = clock_.ms_since(drawing);
    parts_.drawing = draw_ms;
    parts_.hand_over = display_.hand_over_ms();
    const Uint64 waiting = SDL_GetPerformanceCounter();
    synthesizer_->wait();
    parts_.sound = clock_.ms_since(waiting);
    music_name_ = music_.name();
    worst_picture_ms_ = std::max(worst_picture_ms_, picture_ms_);
    worst_sound_ms_ = std::max(worst_sound_ms_, sound_ms_);
    update_scores();
    if (music_.broken() != broken_music_) {
        broken_music_ = music_.broken();
        log_.info("music: cannot play %s", broken_music_.c_str());
        show_message("CANNOT PLAY " + music_title(broken_music_), kMessageFrames);
    }
    const Uint64 pause = SDL_GetPerformanceCounter();
    clock_.wait(display_.paced_by_vsync(), options_.wait_for_screen);
    parts_.pause = clock_.ms_since(pause);
    const double late_ms = clock_.count_frame(work_ms, draw_ms);

    const std::uint64_t frames = clock_.frames();
    if (frames == 1u) {
        log_.info("first game frame shown: picture_core=%d sound_core=%d output_core=%d "
                  "screen_timing=%d",
                  cores_[0].load(), cores_[1].load(), cores_[3].load(),
                  options_.wait_for_screen ? 1 : 0);
        log_.write_with(&files_);
    }
    if (settings_.overlay.item(OverlayPart::kFps).place != Place::kOff && frames % kFpsInterval == 0u) {
        char text[32];
        std::snprintf(text, sizeof(text), "%.0f FPS", clock_.display.fps());
        fps_text_ = text;
        std::snprintf(text, sizeof(text), "%.1f MS", clock_.display.worst_work_ms);
        work_text_ = text;
        clock_.display = {};
    }
    log_frame(late_ms);
    if (options_.max_frames > 0u && machine_.frame >= options_.max_frames) {
        mode_ = Mode::kQuit;
    }
}

// A line now and then, and a few more with the parts of a frame that was late.
void Frontend::log_frame(double late_ms) {
    const std::uint64_t frames = clock_.frames();
    if (late_ms > 0.0 && late_lines_ < kLateLines) {
        ++late_lines_;
        log_.info("late frame=%llu since=%llu total=%.1f game=%.1f picture=%.1f draw=%.1f "
                  "(hand_over=%.1f) sound=%.1f pause=%.1f%s",
                  static_cast<unsigned long long>(frames),
                  static_cast<unsigned long long>(frames - last_late_), late_ms, parts_.game, parts_.picture,
                  parts_.drawing, parts_.hand_over, parts_.sound, parts_.pause,
                  options_.driver_report ? options_.driver_report().c_str() : "");
    }
    if (late_ms > 0.0) {
        last_late_ = frames;
    }
    if (frames % kLogInterval != 0u) {
        return;
    }
    if (late_ms == 0.0 && options_.driver_report) { // to compare with
        log_.info("usual frame=%llu game=%.1f picture=%.1f draw=%.1f (hand_over=%.1f) "
                  "pause=%.1f%s",
                  static_cast<unsigned long long>(frames), parts_.game, parts_.picture,
                  parts_.drawing, parts_.hand_over, parts_.pause,
                  options_.driver_report().c_str());
    }
    int width = 0;
    int height = 0;
    display_.output_size(width, height);
    if (machine_.slow_frames < logged_slow_) {
        logged_slow_ = 0; // another game or a loaded state
    }
    log_.info("frame=%llu game_frame=%u pc=%04X fps=%.2f work_ms=%.2f picture_ms=%.2f "
              "sound_ms=%.2f draw_ms=%.2f frame_ms=%.2f late=%llu audio_gaps=%lu "
              "audio_late=%lu screen=%dx%d busy=%u no_slowdown=%d",
              static_cast<unsigned long long>(frames), machine_.frame,
              static_cast<unsigned>(machine_.pc), clock_.log.fps(), clock_.log.worst_work_ms,
              worst_picture_ms_, worst_sound_ms_, clock_.log.worst_draw_ms,
              clock_.log.worst_frame_ms, static_cast<unsigned long long>(clock_.late()),
              audio_.gaps(), audio_.late(), width, height, machine_.slow_frames - logged_slow_,
              machine_.no_slowdown ? 1 : 0);
    logged_slow_ = machine_.slow_frames;
    char state[kStateText];
    describe_game(machine_, state, sizeof(state));
    log_.info("game: %s music=%s", state, music_.name().c_str());
    clock_.log = {};
    worst_picture_ms_ = worst_sound_ms_ = 0.0;
    late_lines_ = 0;
}

std::function<void()> Frontend::thread_start(HelperThread thread) {
    return [this, thread] {
        if (options_.on_thread_start) {
            cores_[static_cast<std::size_t>(thread)] = options_.on_thread_start(thread);
        }
    };
}

int Frontend::run() {
    if (!options_.startup_note.empty()) {
        log_.info("%s", options_.startup_note.c_str());
    }
    if (!load_assets()) {
        return 2;
    }

    log_.info("startup: SDL video and controllers");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        const std::string controller_error = SDL_GetError();
        if (SDL_Init(SDL_INIT_VIDEO) != 0) {
            log_.error("SDL video init failed: %s", SDL_GetError());
            return 2;
        }
        log_.error("game controller subsystem unavailable: %s", controller_error.c_str());
    }
    controls_.set_swapped_names(options_.swapped_pad_names);
    open_audio();
    int width = kGameWidth * std::max(1, options_.scale);
    int height = kGameHeight * std::max(1, options_.scale);
    if (options_.window_size) {
        options_.window_size(width, height);
    }
    if (!display_.open(width, height, options_.fullscreen,
                       options_.vsync, log_)) {
        return 2;
    }
    display_.set_before_drawing(options_.before_drawing);
    renderer_ = std::make_unique<Worker>("picture", [this] {
        const Uint64 start = SDL_GetPerformanceCounter();
        render_job();
        picture_ms_ = clock_.ms_since(start);
    }, thread_start(HelperThread::kPicture));
    synthesizer_ = std::make_unique<Worker>("sound", [this] {
        const Uint64 start = SDL_GetPerformanceCounter();
        audio_job();
        sound_ms_ = clock_.ms_since(start);
    }, thread_start(HelperThread::kSound));
    previews_ = std::make_unique<PreviewMaker>(thread_start(HelperThread::kPreviews));
    log_startup();
    set_reported_machine(&machine_);
    apply_background();
    if (!start_first_rom()) {
        return 2;
    }

    while (mode_ != Mode::kQuit) {
        handle_events();
        end_shaking();
        check_music_scan();
        if (mode_ == Mode::kGame && !menu_.is_open()) {
            step_game();
        } else if (mode_ != Mode::kQuit) {
            if (mode_ == Mode::kPicker) {
                draw_picker(new_canvas(), theme(), browser_, status_);
                display_.present(nullptr, 0, 0, {}, settings_, &canvas_);
            } else {
                update_listening();
                if (listening_) {
                    synthesizer_->start();
                }
                present_game();
                synthesizer_->wait();
                if (listening_ && menu_.page() == MenuPage::kJukebox) {
                    constexpr float kFrame = 1.0f / static_cast<float>(kTargetFps);
                    player_.advance(settings_.jukebox, kFrame);
                    player_.wave().look(audio_.waiting());
                }
            }
            clock_.wait(display_.paced_by_vsync(), options_.wait_for_screen);
        }
    }
    return finish();
}

int Frontend::finish() {
    save_records();
    if (shaking_) {
        send_vibration(0.0f, 0.0f);
    }
    set_reported_machine(nullptr);
    const auto frames = static_cast<unsigned long long>(clock_.frames());
    const auto late = static_cast<unsigned long long>(clock_.late());
    const char* const audio = audio_.is_open() ? "on" : "off";
    log_.info("exit: frames=%llu game_frame=%u elapsed=%.3f fps=%.2f late=%llu audio=%s",
              frames, machine_.frame, clock_.elapsed(), clock_.fps(), late, audio);
    if (options_.stats) {
        std::printf("recca: frames=%llu elapsed=%.3f fps=%.2f late=%llu audio=%s\n",
                    frames, clock_.elapsed(), clock_.fps(), late, audio);
    }
    if (options_.screenshot_path.empty() || !started_) {
        return 0;
    }
    // With the menu open the screenshot is the whole screen, otherwise the game frame.
    recca::Image screen;
    if (menu_.is_open()) {
        display_.capture_next(screen);
        present_game();
    }
    const recca::Image& shown = menu_.is_open() ? screen : picture_;
    const bool written = !shown.empty()
        && write_ppm(options_.screenshot_path, shown.rgba.data(), shown.width, shown.height);
    if (!written) {
        log_.error("cannot write %s", options_.screenshot_path.c_str());
        return 2;
    }
    return 0;
}

} // namespace

int run_application(const AppOptions& options) {
    Logger log(options.log_path);
    const LogHooks log_hooks(log);
    int result = 0;
    {
        BackgroundWriter files;
        result = std::make_unique<Frontend>(options, log, files)->run();
        log.write_with(nullptr);
    }
    return result;
}

} // namespace recca::platform
