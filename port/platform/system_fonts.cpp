#include "platform/system_fonts.hpp"

#ifdef __SWITCH__
#include <switch.h>
#else
#include <cstdio>
#include <cstdlib>
#include <string>
#endif

namespace recca::platform {

#ifdef __SWITCH__

std::vector<FontFile> system_fonts() {
    static const bool ready = R_SUCCEEDED(plInitialize(PlServiceType_User));
    std::vector<FontFile> fonts;
    for (const PlSharedFontType type :
         {PlSharedFontType_Standard, PlSharedFontType_ChineseSimplified,
          PlSharedFontType_ExtChineseSimplified, PlSharedFontType_ChineseTraditional,
          PlSharedFontType_KO, PlSharedFontType_NintendoExt}) {
        PlFontData font{};
        if (ready && R_SUCCEEDED(plGetSharedFontByType(&font, type))) {
            fonts.push_back({static_cast<const std::uint8_t*>(font.address), 0});
        }
    }
    return fonts;
}

#else

namespace {

// The first of these files that exists; nullptr for none.
const std::vector<std::uint8_t>* load_first(const std::vector<std::string>& paths) {
    for (const std::string& path : paths) {
        std::FILE* const file = std::fopen(path.c_str(), "rb");
        if (file == nullptr) {
            continue;
        }
        auto* const data = new std::vector<std::uint8_t>(); // for as long as the program runs
        std::uint8_t part[65536];
        for (std::size_t count = 0; (count = std::fread(part, 1u, sizeof(part), file)) > 0u;) {
            data->insert(data->end(), part, part + count);
        }
        std::fclose(file);
        if (data->size() > 1024u) {
            return data;
        }
        delete data;
    }
    return nullptr;
}

} // namespace

std::vector<FontFile> system_fonts() {
    std::string windows = "C:/Windows";
#ifdef _WIN32
    if (const char* const root = std::getenv("SystemRoot")) {
        windows = root;
    }
#endif
    windows += "/Fonts/";
    const std::string mac = "/System/Library/Fonts/";
    const std::string noto = "/usr/share/fonts/";
    static const std::vector<FontFile> fonts = [&] {
        std::vector<FontFile> found;
        for (const std::vector<std::string>& paths : std::vector<std::vector<std::string>>{
                 // Japanese, or all of East Asia
                 {windows + "YuGothM.ttc", windows + "meiryo.ttc", windows + "msgothic.ttc",
                  mac + "ヒラギノ角ゴシック W4.ttc", mac + "Hiragino Sans GB.ttc",
                  noto + "opentype/noto/NotoSansCJK-Regular.ttc",
                  noto + "noto-cjk/NotoSansCJK-Regular.ttc",
                  noto + "google-noto-cjk/NotoSansCJK-Regular.ttc",
                  noto + "google-noto-sans-cjk-fonts/NotoSansCJK-Regular.ttc",
                  noto + "truetype/fonts-japanese-gothic.ttf",
                  noto + "opentype/ipafont-gothic/ipag.ttf"},
                 {windows + "msyh.ttc", mac + "PingFang.ttc"}, // Chinese
                 {windows + "malgun.ttf", mac + "AppleSDGothicNeo.ttc"}, // Korean
                 {windows + "segoeui.ttf", mac + "Helvetica.ttc", noto + "truetype/dejavu/DejaVuSans.ttf",
                  noto + "TTF/DejaVuSans.ttf"}}) {
            if (const auto* const data = load_first(paths)) {
                found.push_back({data->data(), 0});
            }
        }
        return found;
    }();
    return fonts;
}

#endif

} // namespace recca::platform
