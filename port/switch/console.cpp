#include "console.hpp"

#include <switch.h>

#include <cstddef>
#include <vector>

namespace recca::switch_port {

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

void move_to_core(int core) {
    u64 allowed = 0;
    if (R_SUCCEEDED(svcGetInfo(&allowed, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0))
        && (allowed & (1ull << core)) != 0u) {
        svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, 1u << core);
        svcSleepThread(0); // yield, so that the move happens now
    }
}

void screen_size(int& width, int& height) {
    const bool handheld = appletGetOperationMode() == AppletOperationMode_Handheld;
    width = handheld ? 1280 : 1920;
    height = handheld ? 720 : 1080;
}

bool ask_text(std::string& text, const char* guide, int most_letters) {
    SwkbdConfig keyboard;
    if (R_FAILED(swkbdCreate(&keyboard, 0))) {
        return false;
    }
    swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetGuideText(&keyboard, guide);
    swkbdConfigSetInitialText(&keyboard, text.c_str());
    swkbdConfigSetStringLenMax(&keyboard, static_cast<u32>(most_letters));
    std::vector<char> typed(static_cast<std::size_t>(most_letters) * 4u + 1u, '\0'); // UTF-8
    const bool done = R_SUCCEEDED(swkbdShow(&keyboard, typed.data(), typed.size()));
    swkbdClose(&keyboard);
    if (done) {
        text = typed.data();
    }
    return done;
}

} // namespace recca::switch_port
