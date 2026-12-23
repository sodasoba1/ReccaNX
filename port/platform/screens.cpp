#include "platform/screens.hpp"

#include "platform/overlay.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace recca::platform {
namespace {

constexpr Area kSheet{28.0f, 14.0f, 584.0f, 332.0f};
constexpr float kSheetRadius = 10.0f;
constexpr float kInsideLeft = kSheet.x + 16.0f;
constexpr float kInsideRight = kSheet.x + kSheet.width - 16.0f;
constexpr float kHeaderMiddle = kSheet.y + 26.0f;
constexpr float kHeaderLine = kSheet.y + 50.0f;
constexpr float kFirstRow = kSheet.y + 60.0f;
constexpr float kFooterMiddle = kSheet.y + kSheet.height - 15.0f;
constexpr float kRowsHeight = 241.0f; // all rows of a page together
constexpr float kLogoSize = 36.0f;

constexpr float kValuePadding = 10.0f;
constexpr float kChevronSpace = 14.0f;
constexpr float kSwatchSpace = 16.0f;
constexpr float kCheckSize = 13.0f;
constexpr int kLevelSteps = 10;
constexpr float kLevelStep = 7.0f;
constexpr float kLevelSpace = kLevelSteps * kLevelStep + 6.0f;

const Color kWhite{255, 255, 255};
const Color kError{255, 130, 120};

// pointing is 1 for right, -1 for left.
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

// The box, the header with the logo, and the line under it.
void draw_sheet(Canvas& canvas, const Theme& theme, const std::string& title, float opacity,
                float right = kInsideRight) {
    const Area sheet{kSheet.x, kSheet.y, right + kInsideLeft - 2.0f * kSheet.x, kSheet.height};
    canvas.box(sheet, kSheetRadius, {with_opacity(mix(theme.panel, theme.main, 0.10f), opacity),
                                      with_opacity(theme.panel, opacity), true});
    canvas.frame(sheet, kSheetRadius, 1.2f,
                 {with_opacity(theme.main, 0.9f), with_opacity(theme.main, 0.25f), true});
    canvas.logo(kInsideLeft, kHeaderMiddle - kLogoSize / 2.0f, kLogoSize, theme.main,
                theme.second);
    canvas.text_right(right, kHeaderMiddle, Font::kTitle, title, theme.text);
    canvas.box({kInsideLeft, kHeaderLine, right - kInsideLeft, 1.6f}, 0.0f,
               {theme.main, theme.second});
}

// A button name in a circle and what it does; ends at right.  Returns its left end.
float draw_hint(Canvas& canvas, const Theme& theme, float right, const std::string& button,
                const std::string& action) {
    constexpr float kSize = 14.0f;
    const float text_left = right - canvas.text_width(Font::kSmall, action);
    (void)canvas.text(text_left, kFooterMiddle, Font::kSmall, action, theme.dim);
    const float width = std::max(kSize, canvas.text_width(Font::kSmall, button) + 8.0f);
    const float left = text_left - 4.0f - width;
    canvas.box({left, kFooterMiddle - kSize / 2.0f, width, kSize}, kSize / 2.0f,
               with_opacity(theme.dim, 0.25f));
    (void)canvas.text(left + (width - canvas.text_width(Font::kSmall, button)) / 2.0f,
                      kFooterMiddle, Font::kSmall, button, theme.text);
    return left - 10.0f;
}

void draw_highlight(Canvas& canvas, const Theme& theme, float top, float right,
                    float row_height, float left = MenuView::kRowLeft) {
    const Area area{left - 6.0f, top, right - left + 6.0f,
                    row_height - 1.0f};
    canvas.box(area, 4.0f, {theme.highlight, with_opacity(theme.highlight, 0.45f)});
    canvas.box({area.x, area.y + 3.0f, 3.0f, area.height - 6.0f}, 1.5f, theme.second);
}

// A small screen that shows where the parts of the overlay go.
void draw_overlay_sample(Canvas& canvas, const Theme& theme, const Settings& settings) {
    constexpr Area kPicture = MenuView::kPicture;
    constexpr Area kSample{kPicture.x, kPicture.y, kPicture.width, kPicture.width * 0.75f};
    constexpr float kGameWidth = kPicture.width * 0.6f; // as on a 16:9 screen
    const float free = kSample.width - kGameWidth;
    const Area game{kSample.x + (settings.picture_side == Side::kLeft ? 0.0f
                                 : settings.picture_side == Side::kRight ? free : free / 2.0f),
                    kSample.y, kGameWidth, kSample.height};
    canvas.box(kSample, 5.0f, mix(theme.panel, theme.main, 0.35f));
    canvas.box(game, 0.0f, Color{8, 8, 12});
    canvas.frame(kSample, 5.0f, 1.2f, theme.edge);
    // Short names in the order of OverlayPart.
    constexpr const char* kNames[] = {"FPS", "MUSIC", "SCORE", "HIGH", "LIVES", "ENERGY",
                                      "SPEED", "TIME", "PAD", "BOSS"};
    static_assert(sizeof(kNames) / sizeof(kNames[0]) == kOverlayParts, "one for each part");
    std::vector<Pill> pills;
    for (const OverlayItem& item : settings.overlay.items()) {
        Pill pill{item.place, "", kNames[static_cast<std::size_t>(item.part)], "", item.joined};
        pill.pinned = item.pinned;
        pill.x = static_cast<float>(item.x) * kSample.width / Canvas::kLayoutWidth;
        pill.y = static_cast<float>(item.y) * kSample.height / Canvas::kLayoutHeight;
        pills.push_back(std::move(pill));
    }
    const Area line{game.x,
                    kSample.y + kSample.height * 208.0f / 240.0f, kGameWidth,
                    kSample.height * 32.0f / 240.0f};
    const bool covered = settings.status_line == StatusLine::kCovered;
    if (covered) {
        draw_status_panel(canvas, theme, line);
    }
    const Area* const status = covered ? &line : nullptr;
    const Placement placement = settings.overlay_beside
        ? place_beside(canvas, kSample, game, Font::kOverlayTiny, pills, 0, true, status)
        : place_pills(canvas, kSample, Font::kOverlayTiny, pills, 0, true, status);
    for (const PlacedBox& box : placement.boxes) {
        draw_box(canvas, theme, settings.overlay_look, pills, box, box.area.width, 0.0f, {});
    }
}

float faded_out(float value, float elapsed, float seconds) {
    return std::max(value - elapsed / seconds, 0.0f);
}

// Fast at first and slow at the end.
float eased(float value) {
    return 1.0f - (1.0f - value) * (1.0f - value) * (1.0f - value);
}

} // namespace

void draw_picker(Canvas& canvas, const Theme& theme, const RomBrowser& browser,
                 const std::string& status) {
    constexpr std::size_t kRows = 10u;
    constexpr float kList = kFirstRow + 22.0f;
    canvas.set_centered_layer(0.0f, 0.0f, 1.0f);
    draw_sheet(canvas, theme, "SELECT ROM", 1.0f);
    const float width = kInsideRight - kInsideLeft;
    (void)canvas.text(kInsideLeft, kFirstRow + 8.0f, Font::kSmall,
                      canvas.fit(Font::kSmall, browser.directory(), width, true), theme.second);
    if (!browser.has_entries()) {
        (void)canvas.text(kInsideLeft, kList + 12.0f, Font::kBody,
                          "NO .NES FILES OR FOLDERS HERE", theme.dim);
    }
    const std::size_t selected = browser.selected_index();
    const std::size_t first = selected >= kRows ? selected - kRows + 1u : 0u;
    const std::size_t last = std::min(browser.size(), first + kRows);
    for (std::size_t index = first; index < last; ++index) {
        const BrowserEntry* entry = browser.entry(index);
        if (entry == nullptr) {
            continue;
        }
        const float top = kList + static_cast<float>(index - first) * MenuView::kRowHeight;
        const float middle = top + (MenuView::kRowHeight - 1.0f) / 2.0f;
        const float right = MenuView::kFullRight;
        if (index == selected) {
            draw_highlight(canvas, theme, top, right, MenuView::kRowHeight);
        }
        if (entry->directory) {
            draw_chevron(canvas, right - kValuePadding, middle, 1.0f, theme.second);
        }
        (void)canvas.text(MenuView::kRowLeft + 4.0f, middle, Font::kBody,
                          canvas.fit(Font::kBody, entry->name, width - 40.0f, false),
                          index == selected ? kWhite : theme.text);
    }
    float hint = draw_hint(canvas, theme, kInsideRight, "START", "QUIT");
    hint = draw_hint(canvas, theme, hint, "B", "PARENT FOLDER");
    hint = draw_hint(canvas, theme, hint, "A", "OPEN");
    (void)canvas.text(kInsideLeft, kFooterMiddle, Font::kSmall,
                      canvas.fit(Font::kSmall,
                                 status.empty() ? "PICK A .NES FILE OR FOLDER" : status,
                                 hint - kInsideLeft, false),
                      status.empty() ? theme.dim : kError);
}

void draw_message(Canvas& canvas, const Theme& theme, const std::string& message) {
    constexpr float kSize = 90.0f;
    canvas.set_centered_layer(0.0f, 0.0f, 1.0f);
    canvas.logo((Canvas::kLayoutWidth - canvas.logo_width(kSize)) / 2.0f, 105.0f, kSize,
                theme.main, theme.second);
    (void)canvas.text((Canvas::kLayoutWidth - canvas.text_width(Font::kLarge, message)) / 2.0f,
                      235.0f, Font::kLarge, message, theme.text);
}

void MenuView::advance(const OptionsMenu& menu, const Settings& settings, float elapsed) {
    constexpr float kOpenSeconds = 0.18f;
    const float before = shown_;
    if (!settings.motion) {
        shown_ = menu.is_open() ? 1.0f : 0.0f;
    } else if (menu.is_open()) {
        shown_ = std::min(shown_ + elapsed / kOpenSeconds, 1.0f);
    } else {
        shown_ = faded_out(shown_, elapsed, kOpenSeconds);
    }
    time_ = std::fmod(time_ + elapsed, 60.0f);
    if (!menu.is_open()) {
        return;
    }
    const MenuItem item = menu.selected_item(settings);
    const float row = static_cast<float>(menu.selected());
    const std::string value = menu.value(settings, item);
    const bool new_page = before <= 0.0f || menu.page() != page_;
    if (new_page) {
        direction_ = menu.page() < page_ ? -1.0f : 1.0f;
        arrival_ = before <= 0.0f ? 0.0f : 1.0f;
        nudge_ = 0.0f;
    } else {
        arrival_ = faded_out(arrival_, elapsed, 0.16f);
        nudge_ = menu.selected() == row_ && value != value_
            ? 1.0f : faded_out(nudge_, elapsed, 0.2f);
    }
    if (new_page || !settings.motion) {
        highlight_ = row;
    } else {
        // approach() ends within a twentieth, so count in layout units.
        highlight_ = approach(highlight_ * row_height_, row * row_height_, elapsed) / row_height_;
    }
    if (!settings.motion) {
        arrival_ = nudge_ = 0.0f;
    }
    const bool live = menu.picture(settings).live;
    const float clear = item == MenuItem::kBackground || live ? 1.0f : 0.0f;
    clearness_ = settings.motion ? approach(clearness_, clear, elapsed) : clear;
    row_height_ = std::min(kRowHeight,
                           kRowsHeight / static_cast<float>(menu.items(settings).size()));
    page_ = menu.page();
    row_ = menu.selected();
    value_ = value;
}

float MenuView::value_space(const Settings& settings, MenuItem item) {
    float space = 2.0f * kValuePadding;
    if (OptionsMenu::is_checkbox(item)) {
        return space + kCheckSize;
    }
    space += OptionsMenu::opens_page(item) ? kChevronSpace : 2.0f * kChevronSpace;
    if (OptionsMenu::level(settings, item) >= 0.0f) {
        space += kLevelSpace;
    }
    if (item == MenuItem::kTheme || item == MenuItem::kMainColor
        || item == MenuItem::kSecondColor) {
        space += (item == MenuItem::kTheme ? 2.0f : 1.0f) * kSwatchSpace;
    }
    return space;
}

void MenuView::draw_value(Canvas& canvas, const Theme& theme, const OptionsMenu& menu,
                          const Settings& settings, MenuItem item, float right, float middle,
                          bool selected) const {
    const std::string value = menu.value(settings, item);
    right -= kValuePadding;
    if (OptionsMenu::is_checkbox(item)) {
        draw_checkbox(canvas, theme, right, middle, value == "[X]", selected);
        return;
    }
    const Color arrow = selected ? kWhite : theme.dim;
    if (OptionsMenu::opens_page(item)) {
        draw_chevron(canvas, right - 3.0f, middle, 1.0f, arrow);
        canvas.text_right(right - kChevronSpace, middle, Font::kBody, value, theme.second);
        return;
    }
    if (value.empty()) {
        return;
    }
    const float nudge = selected ? nudge_ : 0.0f;
    if (selected) {
        draw_chevron(canvas, right - 3.0f + 2.0f * nudge, middle, 1.0f, arrow);
    }
    right -= kChevronSpace;
    const Color color = mix(theme.second, kWhite, nudge);
    canvas.text_right(right, middle, Font::kBody, value, color);
    float left = right - canvas.text_width(Font::kBody, value);
    const float level = OptionsMenu::level(settings, item);
    if (level >= 0.0f) {
        // The bars stay in place while the number changes its width.
        left = right - canvas.text_width(Font::kBody, "100%") - kLevelSpace;
        draw_level(canvas, theme, left, middle, level);
    }
    const auto swatch = [&](Color fill) {
        left -= kSwatchSpace;
        canvas.box({left, middle - 5.5f, 11.0f, 11.0f}, 5.5f, fill);
        canvas.frame({left, middle - 5.5f, 11.0f, 11.0f}, 5.5f, 1.0f,
                     with_opacity(kWhite, 0.6f));
    };
    if (item == MenuItem::kTheme || item == MenuItem::kSecondColor) {
        swatch(theme.second);
    }
    if (item == MenuItem::kTheme || item == MenuItem::kMainColor) {
        swatch(theme.main);
    }
    if (selected) {
        draw_chevron(canvas, left - 9.0f - 2.0f * nudge, middle, -1.0f, arrow);
    }
}

void MenuView::draw_rows(Canvas& canvas, const Theme& theme, const OptionsMenu& menu,
                         const Settings& settings, float right) const {
    int row = 0;
    for (const MenuItem item : menu.items(settings)) {
        const bool selected = row == menu.selected();
        const float middle =
            kFirstRow + static_cast<float>(row) * row_height_ + (row_height_ - 1.0f) / 2.0f;
        // The selected row moves a little to the right with the highlight.
        const float distance = std::fabs(highlight_ - static_cast<float>(row));
        const float shift = 4.0f * std::max(1.0f - distance, 0.0f);
        (void)canvas.text(kRowLeft + 2.0f + shift, middle, Font::kBody, menu.label(item),
                          selected ? kWhite : theme.text);
        draw_value(canvas, theme, menu, settings, item, right, middle, selected);
        ++row;
    }
}

// Where the cursor is in the list, and what right does there.
std::string jukebox_help(const Jukebox& jukebox) {
    if (jukebox.focus() != Jukebox::Focus::kTracks || jukebox.rows().empty()) {
        return "LEFT AND RIGHT CHANGE IT";
    }
    const bool folder = jukebox.rows()[jukebox.cursor()].count > 0u;
    const std::string place =
        std::to_string(jukebox.cursor() + 1u) + " OF " + std::to_string(jukebox.rows().size());
    if (jukebox.picking() != Jukebox::Picking::kNo) {
        return place + "   RIGHT: LISTEN";
    }
    return place + (folder ? "   RIGHT: PLAY ALL" : "");
}

// The player at the top, then what the list shows, then the list.
void MenuView::draw_jukebox(Canvas& canvas, const Theme& theme, const Jukebox& jukebox,
                            const Settings& settings) const {
    using Focus = Jukebox::Focus;
    constexpr Area kPlayer{kInsideLeft, kFirstRow - 2.0f, kInsideRight - kInsideLeft, 44.0f};
    constexpr float kRow = 18.5f;
    constexpr float kOptionsTop = kPlayer.y + kPlayer.height + 6.0f;
    constexpr float kListTop = kOptionsTop + 2.0f * kRow + 6.0f;
    constexpr std::size_t kListRows = kJukeboxRows;
    constexpr float kButton = 15.0f; // radius
    const float middle = kPlayer.y + kPlayer.height / 2.0f;
    const Jukebox::Track* const current = jukebox.current();
    const bool sounds = current != nullptr && !jukebox.paused();

    canvas.box(kPlayer, 6.0f, {with_opacity(theme.main, 0.35f), with_opacity(theme.main, 0.10f)});
    for (int bar = 0; bar < 5; ++bar) { // dancing while something plays
        const float at = static_cast<float>(bar);
        const float wave = std::fabs(std::sin(time_ * (5.0f + 1.3f * at) + at * 1.7f));
        const float height = !sounds ? 3.0f : settings.motion ? 4.0f + 20.0f * wave : 14.0f;
        canvas.box({kPlayer.x + 12.0f + at * 6.0f, middle + 12.0f - height, 4.0f, height}, 1.0f,
                   theme.second);
    }
    const float text_left = kPlayer.x + 52.0f;
    const float buttons_left = kInsideRight - 6.0f * kButton - 26.0f;
    const std::string name = current == nullptr ? "PICK A TRACK" : current->name;
    (void)canvas.text(text_left, middle - 8.0f, Font::kLarge,
                      canvas.fit(Font::kLarge, name, buttons_left - text_left - 10.0f, false),
                      theme.text);
    std::string detail = std::to_string(jukebox.track_count()) + " TRACKS";
    if (!jukebox.ready()) {
        detail = "READING THE MUSIC FOLDER";
    }
    if (current != nullptr) {
        const int seconds = static_cast<int>(jukebox.seconds());
        const std::string rest = std::to_string(seconds % 60);
        detail = std::to_string(seconds / 60) + ":" + (rest.size() < 2u ? "0" : "") + rest
            + (current->number.songs > 1 ? "   SONG " + std::to_string(current->number.song)
                   + " OF " + std::to_string(current->number.songs) : "")
            + (jukebox.paused() ? "   PAUSED" : "");
    }
    (void)canvas.text(text_left, middle + 11.0f, Font::kSmall, detail, theme.dim);

    for (int button = 0; button < Jukebox::kButtonCount; ++button) {
        const float x = buttons_left + kButton + static_cast<float>(button) * (2.0f * kButton + 8.0f);
        const bool chosen = jukebox.focus() == Focus::kButtons && jukebox.button() == button;
        const Area circle{x - kButton, middle - kButton, 2.0f * kButton, 2.0f * kButton};
        canvas.box(circle, kButton, chosen ? theme.second : with_opacity(theme.dim, 0.25f));
        const Color ink = chosen ? theme.panel : theme.text;
        if (button == Jukebox::kPlayButton && sounds) {
            canvas.box({x - 5.5f, middle - 6.0f, 4.0f, 12.0f}, 0.5f, ink);
            canvas.box({x + 1.5f, middle - 6.0f, 4.0f, 12.0f}, 0.5f, ink);
        } else if (button == Jukebox::kPlayButton) {
            canvas.polygon({{x - 4.0f, middle - 7.0f}, {x + 7.0f, middle}, {x - 4.0f, middle + 7.0f}},
                           ink);
        } else {
            const float side = button == Jukebox::kBackButton ? -1.0f : 1.0f;
            std::vector<Point> arrow{{x - 5.0f * side, middle - 5.5f},
                                             {x + 3.5f * side, middle},
                                             {x - 5.0f * side, middle + 5.5f}};
            if (side < 0.0f) {
                std::reverse(arrow.begin(), arrow.end()); // the same way around
            }
            canvas.polygon(arrow, ink);
            canvas.box({x + (side > 0.0f ? 4.0f : -6.0f), middle - 5.5f, 2.0f, 11.0f}, 0.0f, ink);
        }
    }

    // Two in a row.
    const auto option = [&](Focus focus, const char* label, const std::string& text) {
        const int place = static_cast<int>(focus) - static_cast<int>(Focus::kShow);
        const float top = kOptionsTop + (place >= 2 ? kRow : 0.0f);
        constexpr float kHalf = (kFullRight - kRowLeft) / 2.0f;
        const float left = place % 2 == 0 ? kRowLeft : kRowLeft + kHalf + 8.0f;
        const float right = place % 2 == 0 ? kRowLeft + kHalf - 8.0f : kFullRight;
        const std::string value = canvas.fit(Font::kBody, text, 170.0f, false);
        const float row_middle = top + (kRow - 1.0f) / 2.0f;
        const bool chosen = jukebox.focus() == focus;
        if (chosen) {
            draw_highlight(canvas, theme, top, right, kRow, left);
            draw_chevron(canvas, right - kValuePadding - 3.0f, row_middle, 1.0f, kWhite);
            draw_chevron(canvas, right - kValuePadding - kChevronSpace - 9.0f
                                     - canvas.text_width(Font::kBody, value),
                         row_middle, -1.0f, kWhite);
        }
        (void)canvas.text(left + 2.0f, row_middle, Font::kBody, label,
                          chosen ? kWhite : theme.text);
        canvas.text_right(right - kValuePadding - kChevronSpace, row_middle, Font::kBody,
                          value, theme.second);
    };
    option(Focus::kShow, "SHOW", jukebox_show_name(settings.jukebox.show));
    option(Focus::kView, "VIEW", jukebox_view_name(settings.jukebox.view));
    option(Focus::kOrder, "ORDER", jukebox_order_name(settings.jukebox.order));
    if (jukebox.can_find()) {
        option(Focus::kFind, "FIND",
               jukebox.found_text().empty() ? "PRESS A" : jukebox.found_text());
    }
    canvas.box({kInsideLeft, kListTop - 4.0f, kInsideRight - kInsideLeft, 1.0f}, 0.0f,
               with_opacity(theme.dim, 0.4f));

    const std::vector<Jukebox::Row>& rows = jukebox.rows();
    if (rows.empty()) {
        (void)canvas.text(kRowLeft + 2.0f, kListTop + kRow, Font::kBody,
                          !jukebox.found_text().empty() ? "NOTHING FOUND"
                              : settings.jukebox.show == JukeboxShow::kFavorites
                              ? "PRESS MINUS ON A TRACK TO MARK IT AS A FAVORITE"
                              : "PUT .NSF AND .MP3 FILES IN THE MUSIC FOLDER", theme.dim);
        return;
    }
    const std::size_t last_first = rows.size() > kListRows ? rows.size() - kListRows : 0u;
    const std::size_t first = std::min(
        jukebox.cursor() > kListRows / 2u ? jukebox.cursor() - kListRows / 2u : 0u, last_first);
    for (std::size_t row = first; row < std::min(first + kListRows, rows.size()); ++row) {
        const Jukebox::Row& entry = rows[row];
        using Type = Jukebox::Row::Type;
        const float top = kListTop + static_cast<float>(row - first) * kRow;
        const float row_middle = top + (kRow - 1.0f) / 2.0f;
        const bool chosen = jukebox.focus() == Focus::kTracks && row == jukebox.cursor();
        if (chosen) {
            draw_highlight(canvas, theme, top, kFullRight - 8.0f, kRow);
        }
        const bool playing = jukebox.is_current(rows[row]);
        if (playing) {
            canvas.polygon({{kRowLeft + 3.0f, row_middle - 4.0f}, {kRowLeft + 9.5f, row_middle},
                            {kRowLeft + 3.0f, row_middle + 4.0f}}, theme.second);
        }
        const bool choice = entry.type == Type::kOriginal || entry.type == Type::kAnyFavorite
            || entry.type == Type::kAnyFile;
        if (choice) {
            draw_star(canvas, kRowLeft + 6.0f, row_middle, 5.0f, theme.second);
        } else if (entry.type != Type::kTrack) { // a folder, or an arrow out of it
            if (entry.type == Type::kUp) {
                draw_chevron(canvas, kRowLeft + 6.0f, row_middle, -1.0f, theme.second);
            } else {
                canvas.box({kRowLeft + 1.0f, row_middle - 5.0f, 5.0f, 3.0f}, 1.0f, theme.second);
                canvas.box({kRowLeft + 1.0f, row_middle - 3.5f, 11.0f, 8.0f}, 1.0f, theme.second);
            }
        }
        const Jukebox::Kind track_kind = jukebox.row_kind(entry);
        const std::string kind = entry.type == Type::kUp ? "BACK"
            : entry.type == Type::kOriginal ? ""
            : entry.type == Type::kAnyFavorite ? std::to_string(jukebox.favorites().size())
            : entry.type != Type::kTrack ? std::to_string(entry.count)
            : track_kind == Jukebox::Kind::kMp3 ? "MP3"
            : track_kind == Jukebox::Kind::kGame ? "RECCA" : "NSF";
        if (jukebox.is_favorite(entry)) {
            draw_star(canvas, kFullRight - 58.0f, row_middle, 5.0f, theme.second);
        }
        (void)canvas.text(kRowLeft + 16.0f, row_middle, Font::kBody,
                          canvas.fit(Font::kBody, jukebox.row_name(entry), 430.0f, false),
                          chosen ? kWhite : playing ? theme.second : theme.text);
        canvas.text_right(kFullRight - 18.0f, row_middle, Font::kSmall, kind, theme.dim);
    }
    if (last_first > 0u) {
        const float list_height = static_cast<float>(kListRows) * kRow;
        const float part = static_cast<float>(kListRows) / static_cast<float>(rows.size());
        const float height = std::max(list_height * part, 10.0f);
        const float place = static_cast<float>(first) / static_cast<float>(last_first);
        canvas.box({kFullRight - 4.0f, kListTop + place * (list_height - height), 3.0f, height},
                   1.5f, theme.second);
    }
}

// A few lines in the middle of the screen, out of the way of the overlay.
static void draw_arrange_help(Canvas& canvas, const Theme& theme, const OptionsMenu& menu,
                              const Settings& settings, const Area* marked) {
    const MenuItem item = static_cast<MenuItem>(static_cast<int>(MenuItem::kFps)
                                                + static_cast<int>(menu.part()));
    const bool any = settings.overlay.item(menu.part()).place != Place::kOff;
    const std::string name = any ? menu.label(item) : "NOTHING IS ON YET";
    const std::string help = !any ? "CHOOSE A PRESET, OR A PLACE FOR A PART     B: BACK"
        : menu.carrying() ? "DIRECTIONS: MOVE, HOLD: FASTER     A: PUT IT HERE     B: UNDO"
                                             : "DIRECTIONS: CHOOSE     A: PICK UP     B: DONE";
    const int grid = kGrids[settings.overlay_grid];
    const std::string more = any ? "Y: SMALLER     X: LARGER     MINUS: JOIN, AGAIN TO CHANGE     ZL, ZR: GRID "
            + (grid == 0 ? std::string("OFF") : std::to_string(grid)) : "";
    const float width =
        std::max(canvas.text_width(Font::kSmall, help), canvas.text_width(Font::kSmall, more))
        + 32.0f;
    const float left = (Canvas::kLayoutWidth - width) / 2.0f;
    canvas.set_centered_layer(0.0f, 0.0f, 1.0f);
    const float height = any ? 62.0f : 48.0f;
    // Not over the box that it is about.
    float panel_top = 150.0f;
    for (const float top : {150.0f, 230.0f, 60.0f}) {
        constexpr float kFree = 10.0f;
        const bool over = marked != nullptr && marked->y < top + height + kFree
            && marked->y + marked->height > top - kFree;
        if (!over) {
            panel_top = top;
            break;
        }
    }
    const Area panel{left, panel_top, width, height};
    canvas.box(panel, 8.0f, with_opacity(theme.panel, 0.88f));
    canvas.frame(panel, 8.0f, 1.2f, theme.edge);
    (void)canvas.text((Canvas::kLayoutWidth - canvas.text_width(Font::kBody, name)) / 2.0f, panel_top + 14.0f,
                      Font::kBody, name, theme.second);
    float y = panel_top + 34.0f;
    for (const std::string& line : {help, more}) {
        (void)canvas.text((Canvas::kLayoutWidth - canvas.text_width(Font::kSmall, line)) / 2.0f, y,
                          Font::kSmall, line, theme.text);
        y += 16.0f;
    }
}

void MenuView::draw(Canvas& canvas, const Theme& theme, const OptionsMenu& menu,
                    const Settings& settings, const Jukebox& jukebox, const Area* marked) {
    const float open = eased(shown_);
    const float rise = (1.0f - open) * 14.0f;
    if (menu.is_open() && menu.picture(settings).arrange) {
        draw_arrange_help(canvas, theme, menu, settings, marked);
        return;
    }
    canvas.set_layer(0.0f, 0.0f, open);
    canvas.box({0.0f, 0.0f, canvas.width(), canvas.height()}, 0.0f,
               with_opacity(Color{0, 0, 0}, 0.55f * (1.0f - clearness_)));

    canvas.set_centered_layer(0.0f, rise, open);
    const MenuPicture wanted = menu.picture(settings);
    const float right = row_right(wanted);
    const bool is_jukebox = menu.page() == MenuPage::kJukebox;
    float hint = right;
    if (wanted.live) {
        draw_sheet(canvas, theme, menu.title(), 0.93f, right);
    } else {
        draw_sheet(canvas, theme, menu.title(), 0.93f - 0.5f * clearness_);
        hint = draw_hint(canvas, theme, kInsideRight, "B", "BACK");
        const bool picking = is_jukebox && jukebox.picking() != Jukebox::Picking::kNo;
        hint = draw_hint(canvas, theme, hint, "A", picking ? "CHOOSE" : "SELECT");
        if (is_jukebox) {
            hint = draw_hint(canvas, theme, hint, "ZL ZR", "PAGE");
            hint = draw_hint(canvas, theme, hint, "-", "FAVORITE");
            hint = draw_hint(canvas, theme, hint, "Y X", "LETTER");
        }
    }
    (void)canvas.text(kInsideLeft, kFooterMiddle, Font::kSmall,
                      canvas.fit(Font::kSmall, is_jukebox ? jukebox_help(jukebox)
                                                          : std::string(menu.help(settings)),
                                 hint - kInsideLeft, false),
                      theme.dim);

    const float arrived = eased(1.0f - arrival_);
    canvas.set_centered_layer(0.0f, rise, open * arrived);
    if (is_jukebox) {
        draw_jukebox(canvas, theme, jukebox, settings);
        return;
    }
    draw_highlight(canvas, theme, kFirstRow + highlight_ * row_height_, right, row_height_);
    canvas.set_centered_layer(direction_ * (1.0f - arrived) * 24.0f, rise, open * arrived);
    draw_rows(canvas, theme, menu, settings, right);

    canvas.set_centered_layer(0.0f, rise, open * arrived);
    if (const char* const* line = menu.story(settings)) {
        for (float y = 190.0f; *line != nullptr; ++line, y += 17.0f) {
            (void)canvas.text(kRowLeft + 2.0f, y, Font::kSmall, *line, theme.dim);
        }
    }
    picture_area_ = canvas.to_screen(kPicture);
    picture_opacity_ = open * arrived;
    if (wanted.overlay) {
        draw_overlay_sample(canvas, theme, settings);
    } else if (wanted.shown) {
        canvas.box(kPicture, 0.0f, Color{8, 8, 12});
        canvas.frame({kPicture.x - 2.0f, kPicture.y - 2.0f, kPicture.width + 4.0f,
                      kPicture.height + 4.0f}, 3.0f, 2.0f, {theme.main, theme.second});
        const std::string loading = "LOADING";
        const float middle = kPicture.y + kPicture.height / 2.0f;
        const float center = kPicture.x + kPicture.width / 2.0f;
        (void)canvas.text(center - canvas.text_width(Font::kBody, loading) / 2.0f, middle - 8.0f,
                          Font::kBody, loading, theme.dim);
        for (int dot = 0; dot < 3; ++dot) {
            const float wave =
                0.5f + 0.5f * std::sin(time_ * 6.0f - static_cast<float>(dot) * 0.9f);
            canvas.box({center - 14.0f + static_cast<float>(dot) * 11.0f, middle + 8.0f, 6.0f,
                        6.0f}, 3.0f,
                       with_opacity(theme.second, settings.motion ? 0.25f + 0.75f * wave : 0.8f));
        }
    }
}

} // namespace recca::platform
