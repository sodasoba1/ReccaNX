#include "vibration.hpp"

#include <switch.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>

namespace recca::switch_port {
namespace {

// The handles of a controller belong to the way it is held.
struct Pad {
    HidNpadIdType id{};
    u32 style = 0;
    s32 count = 0;
    Result result = 0;
    std::array<HidVibrationDeviceHandle, 2> handles{};
};

struct Style {
    HidNpadStyleTag tag;
    s32 count; // how many sides can vibrate
};
constexpr Style kStyles[] = {
    {HidNpadStyleTag_NpadHandheld, 2}, {HidNpadStyleTag_NpadFullKey, 2},
    {HidNpadStyleTag_NpadJoyDual, 2},  {HidNpadStyleTag_NpadJoyLeft, 1},
    {HidNpadStyleTag_NpadJoyRight, 1},
};

std::array<Pad, 9> pads{{
    {HidNpadIdType_Handheld}, {HidNpadIdType_No1}, {HidNpadIdType_No2}, {HidNpadIdType_No3},
    {HidNpadIdType_No4}, {HidNpadIdType_No5}, {HidNpadIdType_No6}, {HidNpadIdType_No7},
    {HidNpadIdType_No8},
}};

// Returns true if the controller is another one than before.
bool update(Pad& pad) {
    const u32 style = hidGetNpadStyleSet(pad.id);
    if (style == pad.style) {
        return false;
    }
    pad.style = style;
    pad.count = 0;
    pad.result = 0;
    for (const Style& known : kStyles) {
        if ((style & known.tag) != 0u) {
            pad.result = hidInitializeVibrationDevices(pad.handles.data(), known.count, pad.id,
                                                       known.tag);
            pad.count = R_SUCCEEDED(pad.result) ? known.count : 0;
            break;
        }
    }
    return true;
}

} // namespace

std::string vibrate(float heavy, float light) {
    constexpr float kLowHz = 160.0f;
    constexpr float kHighHz = 320.0f;
    const HidVibrationValue value{std::clamp(heavy, 0.0f, 1.0f), kLowHz,
                                  std::clamp(light, 0.0f, 1.0f), kHighHz};
    const std::array<HidVibrationValue, 2> values{value, value};
    bool changed = false;
    std::string report;
    for (Pad& pad : pads) {
        changed = update(pad) || changed;
        Result sent = 0;
        if (pad.count > 0) {
            sent = hidSendVibrationValues(pad.handles.data(), values.data(), pad.count);
        }
        if (pad.style != 0u) {
            char text[96];
            std::snprintf(text, sizeof(text), " [pad=%d style=%x sides=%d init=%x send=%x]",
                          static_cast<int>(pad.id), pad.style, static_cast<int>(pad.count),
                          pad.result, sent);
            report += text;
        }
    }
    if (!changed) {
        return {};
    }
    bool permitted = false;
    const Result asked = hidIsVibrationPermitted(&permitted);
    const char* const setting = R_FAILED(asked) ? "unknown" : permitted ? "on" : "OFF";
    return std::string("vibration: console setting=") + setting + report;
}

} // namespace recca::switch_port
