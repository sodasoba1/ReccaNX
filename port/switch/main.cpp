// Nintendo Switch entry point.  The shared SDL2 frontend lives in
// port/platform/: this file only selects the Switch defaults (ROM, extracted
// data, settings and log next to the NRO, built-in picker when no ROM is found),
// assigns the helper threads to CPU cores, follows the screen and writes a
// crash report to the log folder.
#include "driver_report.hpp"
#include "vibration.hpp"
#include "platform/app.hpp"
#include "platform/game_state.hpp"
#include "platform/rom_data.hpp"

#include <switch.h>

#include <cstdint>
#include <cstdio>
#include <string>

namespace {

using recca::platform::HelperThread;

// Fixed buffer: the crash handler must not allocate.
char crash_path[512] = "sdmc:/recca_crash.log";

// Returns the NRO folder without a trailing slash ("sdmc:/switch"), or
// "sdmc:/" for the card root and when argv[0] has no usable device path.
std::string nro_directory(const char* argv0) {
    const std::string root = "sdmc:/";
    if (argv0 == nullptr || *argv0 == '\0') {
        return root;
    }
    std::string path = argv0;
    if (path[0] == '/') {
        path = "sdmc:" + path;
    } else if (path.rfind("sdmc:/", 0) != 0) {
        return root;
    }
    const std::size_t slash = path.find_last_of('/');
    if (slash + 1u <= root.size()) {
        return root;
    }
    return path.substr(0, slash);
}

// The game stays on core 0.  The picture and the sound get the two other cores that
// applications may use; the fourth belongs to the system.  Everything runs at the
// standard clocks.
int choose_core(HelperThread thread) {
    const int core =
        thread == HelperThread::kPicture || thread == HelperThread::kPreviews ? 1 : 2;
    u64 allowed = 0;
    if (R_SUCCEEDED(svcGetInfo(&allowed, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0))
        && (allowed & (1ull << core)) != 0u) {
        svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, 1u << core);
        svcSleepThread(0); // yield, so that the move happens now
    }
    // New threads start with the lowest priority, and SDL leaves its sound thread
    // there, on the game's core: whenever it waited too long the sound broke off.
    constexpr int kLikeTheGame = 0x2C;
    constexpr int kFirst = 0x20; // lower numbers go first
    if (thread == HelperThread::kOutput) {
        svcSetThreadPriority(CUR_THREAD_HANDLE, kFirst);
    } else if (thread != HelperThread::kPreviews) {
        svcSetThreadPriority(CUR_THREAD_HANDLE, kLikeTheGame);
    }
    return static_cast<int>(svcGetCurrentProcessorNumber());
}

// Signals each time the screen starts to show the next picture.
class ScreenEvent {
public:
    ScreenEvent() {
        service_ = R_SUCCEEDED(viInitialize(ViServiceType_Default));
        ready_ = service_ && R_SUCCEEDED(viOpenDefaultDisplay(&display_))
            && R_SUCCEEDED(viGetDisplayVsyncEvent(&display_, &event_));
    }
    ~ScreenEvent() {
        if (ready_) {
            eventClose(&event_);
        }
        if (service_) {
            viExit();
        }
    }
    ScreenEvent(const ScreenEvent&) = delete;
    ScreenEvent& operator=(const ScreenEvent&) = delete;

    // At once if it happened since the last time.
    bool wait() {
        constexpr u64 kLongest = 50'000'000; // three pictures, in nanoseconds
        return ready_ && R_SUCCEEDED(eventWait(&event_, kLongest));
    }

private:
    ViDisplay display_{};
    Event event_{};
    bool service_ = false;
    bool ready_ = false;
};

// As many pixels as the screen has.  SDL changes the size of the window when the console
// is put into the dock or taken out.
void screen_size(int& width, int& height) {
    const bool handheld = appletGetOperationMode() == AppletOperationMode_Handheld;
    width = handheld ? 1280 : 1920;
    height = handheld ? 720 : 1080;
}

// The system's keyboard, over the game.
bool ask_text(std::string& text) {
    SwkbdConfig keyboard;
    if (R_FAILED(swkbdCreate(&keyboard, 0))) {
        return false;
    }
    swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetGuideText(&keyboard, "Part of a name");
    swkbdConfigSetInitialText(&keyboard, text.c_str());
    swkbdConfigSetStringLenMax(&keyboard, 40);
    char typed[40 * 4 + 1] = ""; // UTF-8
    const bool done = R_SUCCEEDED(swkbdShow(&keyboard, typed, sizeof(typed)));
    swkbdClose(&keyboard);
    if (done) {
        text = typed;
    }
    return done;
}

} // namespace

extern "C" {

// libnx calls __libnx_exception_handler on a CPU fault, on this stack.
alignas(16) u8 __nx_exception_stack[0x8000];
u64 __nx_exception_stack_size = sizeof(__nx_exception_stack);

void __libnx_exception_handler(ThreadExceptionDump* ctx) {
    std::FILE* file = std::fopen(crash_path, "w");
    if (file == nullptr) {
        return;
    }
    // The NRO loads at a random address.  Add an offset below to this
    // function's address in recca.elf, then use aarch64-none-elf-addr2line.
    const unsigned long long base =
        static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(&__libnx_exception_handler));
    const unsigned long long pc = ctx->pc.x;
    const unsigned long long lr = ctx->lr.x;
    std::fprintf(file, "recca crash: error=0x%x esr=0x%x\n",
                 static_cast<unsigned>(ctx->error_desc), static_cast<unsigned>(ctx->esr));
    std::fprintf(file, "handler=0x%llx\n", base);
    std::fprintf(file, "pc=0x%llx (handler%+lld)\n", pc, static_cast<long long>(pc - base));
    std::fprintf(file, "lr=0x%llx (handler%+lld)\n", lr, static_cast<long long>(lr - base));
    std::fprintf(file, "sp=0x%llx fp=0x%llx far=0x%llx\n",
                 static_cast<unsigned long long>(ctx->sp.x),
                 static_cast<unsigned long long>(ctx->fp.x),
                 static_cast<unsigned long long>(ctx->far.x));
    for (int i = 0; i < 29; ++i) {
        std::fprintf(file, "x%d=0x%llx\n", i,
                     static_cast<unsigned long long>(ctx->cpu_gprs[i].x));
    }
    // Written last: if the game's memory is what broke, the lines above are safe.
    std::fflush(file);
    if (const recca::Machine* const machine = recca::platform::reported_machine()) {
        static char state[600];
        recca::platform::describe_game(*machine, state, sizeof(state));
        std::fprintf(file, "game: %s\n", state);
    }
    std::fclose(file);
}

} // extern "C"

int main(int argc, char** argv) {
    using recca::platform::join_path;
    const char* const argv0 = argc > 0 ? argv[0] : nullptr;
    const std::string dir = nro_directory(argv0);
    std::snprintf(crash_path, sizeof(crash_path), "%s",
                  join_path(dir, "recca_crash.log").c_str());

    recca::platform::AppOptions options;
    options.default_rom_path = join_path(dir, "Recca.nes");
    options.browser_directory = dir;
    options.scan_rom_directory = true;
    options.data_directory = join_path(dir, "recca_data");
    options.settings_path = join_path(dir, "recca.cfg");
    options.scores_path = join_path(dir, "recca_scores.bin");
    options.palette_directory = join_path(dir, "palettes");
    options.music_directory = join_path(dir, "music");
    options.favorites_path = join_path(dir, "recca_favorites.txt");
    options.ask_text = ask_text;
    options.background_directory = join_path(dir, "background");
    options.log_path = join_path(dir, "recca.log");
    options.startup_note = std::string("switch: argv0=")
        + (argv0 != nullptr ? argv0 : "(none)") + " folder=" + dir
        + " applet_type=" + std::to_string(static_cast<int>(appletGetAppletType()));
    options.start_message = "PRESS %BUTTONS% FOR THE MENU";
    options.on_thread_start = choose_core;
    ScreenEvent screen;
    options.wait_for_screen = [&screen] { return screen.wait(); };
    options.window_size = screen_size;
    options.before_drawing = recca::switch_port::finish_last_picture;
    options.driver_report = recca::switch_port::driver_report;
    options.vibrate = recca::switch_port::vibrate;
    options.swapped_pad_names = true;
    options.fullscreen = false; // SDL only changes the size of a normal window
    options.audio = true;
    options.vsync = true;
    options.pace = true;
    return recca::platform::run_application(options);
}
