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
#include "platform/display.hpp"
#include "platform/file_picker.hpp"
#include "platform/game_state.hpp"
#include "platform/hitboxes.hpp"
#include "platform/jukebox.hpp"
#include "platform/logger.hpp"
#include "platform/music.hpp"
#include "platform/options.hpp"
#include "platform/overlay.hpp"
#include "platform/preview.hpp"
#include "platform/rom.hpp"
#include "platform/rom_data.hpp"
#include "platform/screens.hpp"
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
    void log_frame(double late_ms);
    void update_scores();
    void update_lives();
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
    void keep_loadout();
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
    void push_listened(float gain);
    void play_jukebox(std::size_t frames);
    bool jukebox_key(UiKey key);
    void find_music();
    bool arrange_key(UiKey key);
    bool arranging() const { return menu_.is_open() && menu_.page() == MenuPage::kArrange; }
    bool status_shown() const;
    const PlacedBox* marked_box() const;
    void choose_box(int x, int y);
    void keep_boxes();
    void carry(float x, float y, bool to_line);
    void carry_held(Uint32 now_ms);
    void join_nearest();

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
    HighScores scores_{};
    HighScores seen_scores_{};
    bool have_scores_ = false;
    bool restore_scores_ = false;
    std::uint32_t score_changed_at_ = 0;
    bool lives_forced_ = false;
    bool in_intro_ = false;     // finish_intro() is still needed
    bool logo_pending_ = false;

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
    float carried_x_ = 0.0f;
    float carried_y_ = 0.0f;
    Uint32 held_since_ = 0; // a direction, 0 for none
    Uint32 held_at_ = 0;    // the last step
    Uint64 presented_at_ = 0;
    std::string shown_background_;    // the file that display_ has
    std::string message_;
    int message_frames_ = 0; // still to show
    int message_length_ = 0;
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
    std::unique_ptr<Machine> saved_state_;
    // The last part that was started, just after it began, for the next try
    struct PartStart {
        std::unique_ptr<Machine> machine;
        int stage = 0;
        int part = 0;
        bool enemy_00 = false;
        bool enemy_3e = false;
    };
    PartStart part_start_;
    bool loadout_pending_ = false; // take_loadout() once the stage runs
    bool own_loadout_ = false;     // and again for each new ship
    bool ship_lost_ = false;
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
    Jukebox jukebox_;
    std::unique_ptr<MusicScanner> music_scanner_; // until it is done
    Uint64 music_scan_start_ = 0;
    std::uint32_t jukebox_starts_ = 0; // of the track that listen_music_ plays
    bool jukebox_silent_ = false;      // what the last frame of it was like
    bool jukebox_over_ = false;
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
        have_scores_ = load_high_scores(options_.scores_path, scores_);
        log_.info("high scores %s: %s", options_.scores_path.c_str(),
                  have_scores_ ? "loaded" : "none saved");
    }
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
    jukebox_.set_files(files);
    jukebox_.open(settings_.jukebox);
    log_.info("music: %zu files in %s, found in %llu ms", files->files.size(),
              options_.music_directory.c_str(),
              static_cast<unsigned long long>(SDL_GetTicks64() - music_scan_start_));
}

// The game's own tracks, as random music, come from a second machine.  Starting it
// takes a moment, so do it before play.
void Frontend::prepare_music() {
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
    saved_state_.reset();
    part_start_ = {};
    menu_.set_state_available(false);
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
    boot_game(machine_, boot_options, have_scores_ ? &scores_ : nullptr, [&] {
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

void Frontend::boot(const BootOptions& boot_options) {
    log_.info("boot: mode=%s stage=%d part=%d boss=%d (%s) weapon=%d.%d option=%d",
              start_mode_name(boot_options.mode), boot_options.stage, boot_options.part,
              boot_options.boss, boss_name(boot_options.boss), boot_options.weapon,
              boot_options.weapon_level, boot_options.option);
    apply_chr();
    place_unused_enemies(machine_, base_prg_, settings_.enemy_00 && !use_route_,
                         settings_.enemy_3e && !use_route_);
    if (stage_part(boot_options) != nullptr) {
        start_part(boot_options);
    } else {
        boot_game(machine_, boot_options, have_scores_ ? &scores_ : nullptr);
    }
    own_loadout_ = (boot_options.mode == StartMode::kNormal
                    || boot_options.mode == StartMode::kBossPractice)
        && (boot_options.weapon > 0 || boot_options.option > 0) && !use_route_;
    loadout_pending_ = own_loadout_ && !ship_is_ready(machine_);
    ship_lost_ = false;
    in_intro_ = boot_options.mode == StartMode::kIntro && !use_route_;
    logo_pending_ = in_intro_ && settings_.show_logo;
    restore_scores_ = have_scores_; // for the modes that start before the table exists
    score_changed_at_ = 0;
    machine_.controller_state = use_route_ ? route_(0) : 0;
    music_.stop();
    prepare_music();
    audio_.stop();
    controls_.ignore_held();
    clock_.resume();
    mode_ = Mode::kGame;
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
        enhance.swap = settings_.swap;
        recca::render_frame_enhanced(frame_, machine_.chr, enhance, picture_);
        return;
    }
    const unsigned sprite_limit = settings_.no_flicker ? kAllSprites : kSpriteLimit;
    if (settings_.smoothed_tiles) {
        recca::render_frame_layers(frame_, machine_.chr, layers_, sprite_limit, settings_.swap);
        smoother_.render(layers_, palette_, smooth_scale_, picture_);
        return;
    }
    if (picture_.width != kGameWidth || picture_.height != kGameHeight) {
        picture_ = recca::Image(kGameWidth, kGameHeight);
    }
    recca::render_frame_with_sprite_limit(frame_, machine_.chr, framebuffer_,
                                          sprite_limit, settings_.swap);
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
        play_jukebox(frames);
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
    push_listened(1.0f);
}

void Frontend::push_listened(float gain) {
    for (float& sample : music_samples_) {
        sample *= gain * static_cast<float>(settings_.music_volume) / 10.0f;
    }
    stage_.process(music_samples_, settings_.stage);
    audio_.push(music_samples_, settings_.volume);
}

// One frame of the jukebox.  The main thread reads the result once this is done.
void Frontend::play_jukebox(std::size_t frames) {
    const Jukebox::Track* const track = jukebox_.current();
    jukebox_silent_ = jukebox_over_ = false;
    if (track == nullptr || jukebox_.paused()) {
        music_samples_.assign(frames * 2u, 0.0f);
        push_listened(1.0f);
        return;
    }
    if (jukebox_starts_ != jukebox_.starts()) {
        jukebox_starts_ = jukebox_.starts();
        audio_.stop();
        listen_track_ = -1;
        listen_music_.stop();
        if (track->game_track >= 0) {
            listen_music_.prepare_game_tracks(base_prg_, base_chr_);
            listen_music_.play_game_track(track->game_track);
        } else {
            listen_music_.play(track->choice);
        }
    }
    jukebox_over_ = !listen_music_.render(music_samples_, frames);
    const auto range = std::minmax_element(music_samples_.begin(), music_samples_.end());
    if (track->game_track < 0) {
        jukebox_.set_number(listen_music_.song());
    }
    jukebox_silent_ = *range.second - *range.first < 0.002f;
    push_listened(jukebox_.gain(settings_.jukebox));
}

// --- Menu ------------------------------------------------------------------

void Frontend::log_menu(const char* action) {
    std::string settings = settings_to_text(settings_);
    std::replace(settings.begin(), settings.end(), '\n', ' ');
    log_.info("menu %s: open=%d item=%s %s", action, menu_.is_open() ? 1 : 0,
              menu_.label(menu_.selected_item(settings_)), settings.c_str());
}

void Frontend::open_menu() {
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
        jukebox_.stop();
        listen_music_.stop();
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
    if (options_.ask_text(text)) {
        jukebox_.find(settings_.jukebox, text);
    }
}

// Everything but the menu button belongs to the jukebox on its page, and B while there
// is a folder to leave.
bool Frontend::jukebox_key(UiKey key) {
    switch (key) {
    case UiKey::kUp: jukebox_.move(-1); return true;
    case UiKey::kDown: jukebox_.move(1); return true;
    case UiKey::kLeft: jukebox_.adjust(settings_.jukebox, -1); return true;
    case UiKey::kRight: jukebox_.adjust(settings_.jukebox, 1); return true;
    case UiKey::kAccept:
        if (MusicChoice choice; jukebox_.pick(choice)) {
            menu_.take_music(settings_, choice);
        } else if (jukebox_.focus() == Jukebox::Focus::kFind) {
            find_music();
        } else {
            jukebox_.activate(settings_.jukebox);
        }
        return true;
    case UiKey::kSmaller: jukebox_.jump(-1); return true;
    case UiKey::kLarger: jukebox_.jump(1); return true;
    case UiKey::kBack:
        return jukebox_.leave_folder(settings_.jukebox);
    case UiKey::kPageUp: jukebox_.jump_page(-1); return true;
    case UiKey::kPageDown: jukebox_.jump_page(1); return true;
    case UiKey::kJoin:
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
    default: return false;
    }
}

// Join the marked box with the nearest one, below or beside it, as they are now.
void Frontend::join_nearest() {
    const auto& items = settings_.overlay.items();
    const auto found = std::find_if(items.begin(), items.end(), [this](const OverlayItem& item) {
        return item.part == menu_.part();
    });
    const std::size_t index = static_cast<std::size_t>(found - items.begin());
    const int nearest = overlay_view_.nearest(index);
    const PlacedBox* const box = overlay_view_.box_of(index);
    if (nearest < 0 || box == nullptr) {
        menu_.join(settings_, nullptr);
        return;
    }
    const std::size_t other = static_cast<std::size_t>(nearest);
    const Area& a = box->area;
    const Area& b = overlay_view_.box_of(other)->area;
    const float x = a.x + a.width / 2.0f - b.x - b.width / 2.0f;
    const float y = a.y + a.height / 2.0f - b.y - b.height / 2.0f;
    const bool below = std::fabs(y) >= std::min(a.height, b.height) / 2.0f;
    const OptionsMenu::Neighbor neighbor{items[other].part, below ? Join::kBelow : Join::kBeside,
                                         (below ? y : x) >= 0.0f};
    menu_.join(settings_, &neighbor);
}

const PlacedBox* Frontend::marked_box() const {
    const auto& items = settings_.overlay.items();
    const auto found = std::find_if(items.begin(), items.end(), [this](const OverlayItem& item) {
        return item.part == menu_.part();
    });
    return overlay_view_.box_of(static_cast<std::size_t>(found - items.begin()));
}

void Frontend::choose_box(int x, int y) {
    const PlacedBox* const box = marked_box();
    const int next = box == nullptr ? -1 : overlay_view_.toward(box->leader, x, y);
    if (next < 0) {
        menu_.choose_next(settings_, x + y);
    } else {
        menu_.choose(settings_, settings_.overlay.items()[static_cast<std::size_t>(next)].part);
    }
}

// The user moves one box, so all others stay where they are from now on.  Those in the
// status line belong to its panel.
void Frontend::keep_boxes() {
    const Area screen{0.0f, 0.0f, canvas_.width(), canvas_.height()};
    std::vector<std::pair<OverlayPart, Area>> free;
    for (const PlacedBox& box : overlay_view_.boxes()) {
        const OverlayItem& item = settings_.overlay.items()[box.leader];
        const bool first = std::none_of(free.begin(), free.end(), [&](const auto& other) {
            return other.first == item.part;
        });
        if (item.pinned || !first) {
            continue;
        }
        // Pinned boxes do not get smaller by themselves; this one may have.
        const int size = static_cast<int>(box.font) - static_cast<int>(Font::kOverlayTiny) + 1;
        const int usual = static_cast<int>(settings_.overlay_size) + 1;
        const bool marked = item.part == menu_.part();
        if ((marked || !in_status_line(box.place)) && size != (item.size > 0 ? item.size : usual)) {
            settings_.overlay.item(item.part).size =
                std::clamp(size, 1, static_cast<int>(OverlaySize::kCount));
        }
        if (!marked && !in_status_line(box.place)) {
            free.emplace_back(item.part, box.area);
        }
    }
    for (const auto& [part, area] : free) {
        settings_.overlay.pin(part, area, screen);
    }
}

// Move the carried box.  With to_line one step: to the next line of the grid.
void Frontend::carry(float x, float y, bool to_line) {
    const PlacedBox* const box = marked_box();
    if (box == nullptr) {
        return;
    }
    const Area screen{0.0f, 0.0f, canvas_.width(), canvas_.height()};
    Area area = box->area;
    if (!carried_ || to_line) {
        carried_x_ = area.x;
        carried_y_ = area.y;
    }
    if (!carried_) {
        carried_ = true;
        keep_boxes();
    }
    const float grid = static_cast<float>(kGrids[settings_.overlay_grid]);
    // The edge that points to the side of the screen snaps, or the middle.
    const auto place = [&](float& at, float step, float size, float whole, bool has_middle) {
        const float limit = std::max(whole - size, 0.0f);
        const auto part_of = [&](float from) {
            const float middle = from + size / 2.0f;
            return has_middle ? (middle < whole / 3.0f ? 0.0f : middle <= whole * 2.0f / 3.0f ? 0.5f : 1.0f)
                              : (middle < whole / 2.0f ? 0.0f : 1.0f);
        };
        if (grid <= 0.0f) {
            at = std::clamp(at + step, 0.0f, limit);
            return at;
        }
        const auto line_of = [&](float from) { // in lines from the middle of the screen
            return (from + size * part_of(from) - whole / 2.0f) / grid;
        };
        const auto on_line = [&](float from, float line) {
            return whole / 2.0f + line * grid - size * part_of(from);
        };
        if (to_line && step != 0.0f) {
            constexpr float kOnLine = 0.07f; // the numbers are rounded when they are saved
            const float line = line_of(at);
            at = on_line(at, step > 0.0f ? std::floor(line + kOnLine) + 1.0f
                                         : std::ceil(line - kOnLine) - 1.0f);
            at = std::clamp(at, 0.0f, limit);
            return at;
        }
        at = std::clamp(at + step, 0.0f, limit);
        if (step == 0.0f) {
            return at;
        }
        return at <= 0.0f || at >= limit
            ? at : std::clamp(on_line(at, std::round(line_of(at))), 0.0f, limit);
    };
    const float new_x = place(carried_x_, x, area.width, screen.width, true);
    const float new_y = place(carried_y_, y, area.height, screen.height, false);
    area.x = x != 0.0f ? new_x : area.x;
    area.y = y != 0.0f ? new_y : area.y;
    menu_.put(settings_, area, screen);
}

// A held direction moves the box every frame, faster and faster.
void Frontend::carry_held(Uint32 now_ms) {
    constexpr Uint32 kWaitMs = 180u; // until then it was a press, for one step
    constexpr float kSlow = 70.0f;   // in units per second
    constexpr float kFast = 340.0f;
    constexpr float kFasterMs = 900.0f;
    float x = 0.0f;
    float y = 0.0f;
    controls_.direction(x, y);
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
    if (held < kWaitMs) {
        return;
    }
    const float faster = std::min(static_cast<float>(held - kWaitMs) / kFasterMs, 1.0f);
    const float step = (kSlow + (kFast - kSlow) * faster) * seconds;
    carry(x * step, y * step, false);
}

bool Frontend::arrange_key(UiKey key) {
    const int x = key == UiKey::kLeft ? -1 : key == UiKey::kRight ? 1 : 0;
    const int y = key == UiKey::kUp ? -1 : key == UiKey::kDown ? 1 : 0;
    if (x != 0 || y != 0) {
        if (menu_.carrying()) {
            carry(static_cast<float>(x), static_cast<float>(y), true);
        } else {
            choose_box(x, y);
        }
        return true;
    }
    carried_ = false; // its size may change, or another one is next
    switch (key) {
    case UiKey::kPageUp: menu_.step_grid(settings_, -1); return true;
    case UiKey::kPageDown: menu_.step_grid(settings_, 1); return true;
    case UiKey::kSmaller: menu_.resize(settings_, -1); return true;
    case UiKey::kLarger: menu_.resize(settings_, 1); return true;
    case UiKey::kJoin: join_nearest(); return true;
    default: return false;
    }
}

void Frontend::menu_key(UiKey key) {
    if (menu_.page() == MenuPage::kJukebox && jukebox_key(key)) {
        return;
    }
    if (menu_.page() == MenuPage::kArrange && arrange_key(key)) {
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
        menu_.adjust(settings_, -1);
        break;
    case UiKey::kRight:
        menu_.adjust(settings_, 1);
        break;
    case UiKey::kAccept:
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
        saved_state_ = std::make_unique<Machine>(machine_);
        menu_.set_state_available(true);
        show_message("STATE SAVED", kMessageFrames);
        break;
    case MenuAction::kLoadState:
        if (saved_state_ != nullptr) {
            // The same music goes on instead of starting again.
            const std::uint8_t track = machine_.music_track;
            const std::uint32_t starts = machine_.music_starts;
            machine_ = *saved_state_;
            if (machine_.music_track == track) {
                machine_.music_starts = starts;
            } else {
                machine_.music_starts = starts + 1u;
            }
            apply_chr();
            audio_.stop();
            show_message("STATE LOADED", kMessageFrames);
        }
        break;
    case MenuAction::kReset:
        boot(launch_options());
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
    const bool carrying = mode_ == Mode::kGame && arranging() && menu_.carrying();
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

// A new ship gets the weapons that were chosen for the practice, too.
void Frontend::keep_loadout() {
    constexpr std::uint8_t kExploding = 1u;
    const std::uint8_t type = machine_.ram[game::kShipType];
    if (own_loadout_ && !loadout_pending_ && ship_lost_ && type == 0u
        && machine_.ram[game::kGameActive] != 0u) {
        take_loadout(machine_, settings_.boot);
    }
    ship_lost_ = type == kExploding;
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
    message_ = text;
    message_frames_ = message_length_ = frames;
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
        switch (item.part) {
        case OverlayPart::kFps:
            pill.value = fps_text_;
            pill.detail = work_text_;
            break;
        case OverlayPart::kMusic:
            pill.value = audio_.is_open() ? music_name_ : "";
            pill.note = pill.glows = true;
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
        case OverlayPart::kCount:
            break;
        }
        if (samples && pill.empty()) {
            constexpr const char* kSamples[] = {"60 FPS", "MUSIC NAME", "0012300", "0098700", "3",
                                                "", "2", "01:23:45", "", "40"};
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
    return pills;
}

// The box that the user moves, marked, and the box's place as far as it could go.
void Frontend::draw_arranging(const Theme& theme) {
    const auto& items = settings_.overlay.items();
    const auto found = std::find_if(items.begin(), items.end(), [this](const OverlayItem& item) {
        return item.part == menu_.part();
    });
    const PlacedBox* const box =
        overlay_view_.box_of(static_cast<std::size_t>(found - items.begin()));
    if (box == nullptr) {
        return;
    }
    const Area around{box->area.x - 4.0f, box->area.y - 4.0f, box->area.width + 8.0f,
                      box->area.height + 8.0f};
    canvas_.set_layer(0.0f, 0.0f, 1.0f);
    canvas_.frame(around, 6.0f, menu_.carrying() ? 2.4f : 1.2f,
                  menu_.carrying() ? theme.second : theme.text);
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
    overlay_view_.draw(canvas_, theme, settings_.overlay_size, settings_.overlay_look,
                       overlay_pills(menu_.is_open()), elapsed, settings_.motion, status_line,
                       settings_.overlay_beside ? &game : nullptr);
    if (message_frames_ > 0 && !menu_.is_open()) {
        constexpr float kFadeFrames = 10.0f;
        const int from_end = std::min(message_frames_, message_length_ - message_frames_ + 1);
        const float opacity = settings_.motion
            ? std::min(static_cast<float>(from_end) / kFadeFrames, 1.0f) : 1.0f;
        overlay_view_.draw_message(canvas_, theme, message_, opacity);
        --message_frames_;
    }
}

void Frontend::present_game() {
    const Uint64 now = SDL_GetPerformanceCounter();
    const float elapsed = std::min(
        static_cast<float>(now - presented_at_)
            / static_cast<float>(SDL_GetPerformanceFrequency()), 0.05f);
    presented_at_ = now;
    const Theme colors = theme();
    // The page about the overlay's text is at the left, so show the overlay beside a game
    // there on the other side.
    const Side side = settings_.picture_side;
    if (menu_.is_open() && menu_.page() == MenuPage::kOverlayText && settings_.overlay_beside
        && side != Side::kLeft) {
        settings_.picture_side = Side::kLeft;
    }
    menu_view_.advance(menu_, settings_, elapsed);
    (void)new_canvas();
    choose_smooth_scale();
    Area line{};
    const bool covered = covered_line(line);
    if (covered) {
        canvas_.set_layer(0.0f, 0.0f, 1.0f);
        draw_status_panel(canvas_, colors, line);
    }
    if (settings_.hitboxes && machine_.ram[game::kGameActive] != 0u) {
        const Display::Lines lines = shown_lines();
        canvas_.set_layer(0.0f, 0.0f, 1.0f);
        draw_hitboxes(canvas_, hitboxes_, game_area(), lines.first, lines.count);
    }
    if (arranging()) {
        draw_grid(colors);
    }
    if (!menu_.is_open() || arranging() || menu_.page() == MenuPage::kOverlayText) {
        draw_overlay(colors, elapsed, covered ? &line : nullptr);
    }
    if (arranging()) {
        draw_arranging(colors);
    }
    const Display::Inset* inset = nullptr;
    if (menu_view_.visible()) {
        const PlacedBox* const box = arranging() ? marked_box() : nullptr;
        menu_view_.draw(canvas_, colors, menu_, settings_, jukebox_,
                        box == nullptr ? nullptr : &box->area);
        inset = menu_inset();
    }
    display_.present(picture_.rgba.data(), picture_.width, picture_.height, shown_lines(),
                     settings_, &canvas_, inset);
    settings_.picture_side = side;
}

void Frontend::update_scores() {
    if (options_.scores_path.empty() || use_route_) {
        return;
    }
    HighScores current{};
    if (!read_high_scores(machine_, current)) {
        return;
    }
    if (restore_scores_) {
        restore_scores_ = false;
        write_high_scores(machine_, scores_);
        current = scores_;
    }
    // Wait until the game has finished writing a new entry.
    if (current != seen_scores_) {
        seen_scores_ = current;
        score_changed_at_ = machine_.frame;
        return;
    }
    if (machine_.frame - score_changed_at_ != kScoreSettleFrames
        || current == scores_ || !valid_high_scores(current)) {
        return;
    }
    scores_ = current;
    if (!have_scores_) {
        have_scores_ = true; // the built-in table, nothing to save yet
        return;
    }
    files_.post([this, scores = scores_] {
        const bool saved = save_high_scores(options_.scores_path, scores);
        log_.info("high scores %s", saved ? "saved" : "could not be saved");
    });
}

// Keep the flag on while the setting is on, and clear it once when the setting
// goes off.  Otherwise leave it to the game's own hidden code.
void Frontend::update_lives() {
    if (settings_.infinite_lives || lives_forced_) {
        set_infinite_lives(machine_, settings_.infinite_lives);
        lives_forced_ = settings_.infinite_lives;
    }
}

void Frontend::step_game() {
    const Uint64 start = SDL_GetPerformanceCounter();
    if (!use_route_) {
        machine_.controller_state = controls_.game_buttons(settings_);
        update_lives();
        // The demo repeats recorded buttons, so it keeps the timing they were made for.
        const bool demo = (machine_.ram[kDemoFlag] & 0x80u) != 0u;
        machine_.no_slowdown = settings_.no_slowdown && !demo;
    }
    // The picture of a frame shows the sprites that the game placed in the frame before.
    hitboxes_ = find_hitboxes(machine_);
    const std::uint32_t frame = machine_.frame;
    while (machine_.frame == frame && machine_.frame < machine_.frame_limit) {
        in_intro_ = in_intro_ && !finish_intro(machine_, settings_.boot, logo_pending_);
        recca::run_block(machine_);
        rumble_.look(machine_);
    }
    if (loadout_pending_ && ship_is_ready(machine_)) {
        loadout_pending_ = false;
        take_loadout(machine_, settings_.boot);
    }
    keep_loadout();
    boss_.update(machine_);
    shake();
    if (machine_.frame == frame) {
        mode_ = Mode::kQuit;
        return;
    }
    watch_status_line();
    parts_.game = clock_.ms_since(start);
    renderer_->start();
    synthesizer_->start();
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
                    jukebox_.advance(settings_.jukebox, 1.0f / static_cast<float>(kTargetFps),
                                     jukebox_silent_, jukebox_over_);
                }
            }
            clock_.wait(display_.paced_by_vsync(), options_.wait_for_screen);
        }
    }
    return finish();
}

int Frontend::finish() {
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
