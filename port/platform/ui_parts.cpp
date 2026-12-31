#include "platform/ui_parts.hpp"

#include <algorithm>
#include <cmath>

namespace recca::platform {

void draw_chevron(Canvas& canvas, float x, float middle, float pointing, Color color) {
    const float reach = 2.2f * pointing;
    canvas.line({x - reach, middle - 4.0f}, {x + reach, middle + 0.4f}, 1.7f, color);
    canvas.line({x + reach, middle - 0.4f}, {x - reach, middle + 4.0f}, 1.7f, color);
}

void draw_star(Canvas& canvas, float x, float middle, float radius, Color color) {
    // Five points, each a triangle that reaches over the middle.
    constexpr float kTurn = 6.2831853f / 5.0f;
    for (int point = 0; point < 5; ++point) {
        const float angle = kTurn * static_cast<float>(point);
        const auto at = [&](float turn, float reach) {
            return Point{x + std::sin(angle + turn) * reach, middle - std::cos(angle + turn) * reach};
        };
        canvas.polygon({at(0.0f, radius), at(kTurn / 2.0f, radius * 0.45f), {x, middle},
                        at(-kTurn / 2.0f, radius * 0.45f)}, color);
    }
}

void draw_checkbox(Canvas& canvas, const Theme& theme, float right, float middle, bool on,
                   bool selected) {
    const Area box{right - kCheckSize, middle - kCheckSize / 2.0f, kCheckSize, kCheckSize};
    if (!on) {
        canvas.frame(box, 3.0f, 1.3f, selected ? kWhite : theme.dim);
        return;
    }
    canvas.box(box, 3.0f, theme.second);
    const Color tick = theme.panel;
    canvas.line({box.x + 3.0f, middle + 0.2f}, {box.x + 5.8f, middle + 3.2f}, 1.9f, tick);
    canvas.line({box.x + 5.2f, middle + 3.2f}, {box.x + 10.2f, middle - 3.2f}, 1.9f, tick);
}

void draw_level(Canvas& canvas, const Theme& theme, float left, float middle, float level) {
    for (int step = 0; step < kLevelSteps; ++step) {
        const bool lit = static_cast<float>(step) + 0.5f < level * kLevelSteps;
        const float x = left + static_cast<float>(step) * kLevelStep;
        canvas.box({x, middle - 5.0f, kLevelStep - 2.5f, 10.0f}, 1.5f,
                   lit ? theme.second : with_opacity(theme.dim, 0.35f));
    }
}

void draw_sheet(Canvas& canvas, const Theme& theme, const std::string& title, float opacity,
                float right) {
    const Area sheet{kSheet.x, kSheet.y, right + kInsideLeft - 2.0f * kSheet.x, kSheet.height};
    canvas.box(sheet, kSheetRadius, {with_opacity(mix(theme.panel, theme.main, 0.10f), opacity),
                                      with_opacity(theme.panel, opacity), true});
    canvas.frame(sheet, kSheetRadius, 1.2f,
                 {with_opacity(theme.main, 0.9f), with_opacity(theme.main, 0.25f), true});
    canvas.text_right(right, kHeaderMiddle, Font::kTitle, title, theme.text);
    canvas.box({kInsideLeft, kHeaderLine, right - kInsideLeft, 1.6f}, 0.0f,
               {theme.main, theme.second});
}

PageLayout PageLayout::whole(const Canvas& canvas) {
    constexpr float kSide = 18.0f;
    PageLayout page;
    page.left = kSide;
    page.right = canvas.width() - kSide;
    page.header = 23.0f;
    page.first_row = 52.0f;
    page.footer = canvas.height() - 13.0f;
    page.player = 62.0f;
    return page;
}

void draw_whole_page(Canvas& canvas, const Theme& theme, const PageLayout& page) {
    canvas.box({0.0f, 0.0f, canvas.width(), canvas.height()}, 0.0f,
               {mix(theme.panel, theme.main, 0.12f), theme.panel, true});
    canvas.box({0.0f, page.first_row - 9.0f, canvas.width(), 1.6f}, 0.0f, {theme.main, theme.second});
}

float draw_game_logo(Canvas& canvas, const Theme& theme) {
    canvas.logo(kInsideLeft, kHeaderMiddle - kLogoSize / 2.0f, kLogoSize, theme.main,
                theme.second);
    return kInsideLeft + canvas.logo_width(kLogoSize);
}

void draw_moving_title(Canvas& canvas, const Theme& theme, const std::string& title, float left,
                       float right, float seconds, float middle) {
    constexpr float kWait = 2.0f; // seconds at the start of each round
    constexpr float kPerSecond = 40.0f;
    constexpr float kGap = 48.0f; // between the end and the next start
    const float width = canvas.text_width(Font::kTitle, title);
    if (width <= right - left) {
        (void)canvas.text(left, middle, Font::kTitle, title, theme.text);
        return;
    }
    const float whole = width + kGap;
    const float now = std::fmod(seconds, kWait + whole / kPerSecond);
    const float x = left - std::max(now - kWait, 0.0f) * kPerSecond;
    canvas.begin_clip(left, right);
    (void)canvas.text(x, middle, Font::kTitle, title, theme.text);
    (void)canvas.text(x + whole, middle, Font::kTitle, title, theme.text);
    canvas.end_clip();
}

float draw_hint(Canvas& canvas, const Theme& theme, float right, const std::string& button,
                const std::string& action, float middle) {
    constexpr float kSize = 14.0f;
    const float text_left = right - canvas.text_width(Font::kSmall, action);
    (void)canvas.text(text_left, middle, Font::kSmall, action, theme.dim);
    const float width = std::max(kSize, canvas.text_width(Font::kSmall, button) + 8.0f);
    const float left = text_left - 4.0f - width;
    canvas.box({left, middle - kSize / 2.0f, width, kSize}, kSize / 2.0f,
               with_opacity(theme.dim, 0.25f));
    (void)canvas.text(left + (width - canvas.text_width(Font::kSmall, button)) / 2.0f,
                      middle, Font::kSmall, button, theme.text);
    return left - 10.0f;
}

void draw_highlight(Canvas& canvas, const Theme& theme, float top, float right,
                    float row_height, float left) {
    const Area area{left - 6.0f, top, right - left + 6.0f,
                    row_height - 1.0f};
    canvas.box(area, 4.0f, {theme.highlight, with_opacity(theme.highlight, 0.45f)});
    canvas.box({area.x, area.y + 3.0f, 3.0f, area.height - 6.0f}, 1.5f, theme.second);
}

} // namespace recca::platform
