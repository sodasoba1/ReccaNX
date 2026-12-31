#include "platform/screens.hpp"

#include "platform/overlay.hpp"
#include "platform/ui_parts.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace recca::platform {
namespace {

const Color kError{255, 130, 120};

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
    (void)draw_game_logo(canvas, theme);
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
    jukebox_page_.advance(elapsed);
    const bool reading = visible() && menu.page() == MenuPage::kManual;
    if (reading != booklet_.is_open()) {
        reading ? booklet_.open() : booklet_.close();
    }
    booklet_.advance(elapsed, settings.motion);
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

// A few lines in the middle of the screen, out of the way of the overlay.
static void draw_arrange_help(Canvas& canvas, const Theme& theme, const OptionsMenu& menu,
                              const Settings& settings, const Area* marked) {
    const MenuItem item = static_cast<MenuItem>(static_cast<int>(MenuItem::kFps)
                                                + static_cast<int>(menu.part()));
    const bool any = settings.overlay.item(menu.part()).place != Place::kOff;
    const std::string name = !any ? "NOTHING IS ON YET"
        : menu.joining() ? menu.join_text() : menu.label(item);
    const std::string help = !any ? "CHOOSE A PRESET, OR A PLACE FOR A PART     B: BACK"
        : menu.joining() ? "DIRECTIONS: WITH WHICH BOX     A: JOIN     B: CANCEL"
        : menu.carrying() ? "STICK OR DIRECTIONS: MOVE     A: PUT IT HERE     B: UNDO"
                                             : "DIRECTIONS: CHOOSE     A: PICK UP     B: DONE";
    const int grid = kGrids[settings.overlay_grid];
    const std::string more = !any ? ""
        : menu.joining() ? "MINUS: OTHER SIDE     X: TAKE ITS LAST PART OUT"
        : std::string("Y: SMALLER     X: LARGER     ")
            + (menu.part() == OverlayPart::kMessage ? "" : "MINUS: JOIN     ") + "ZL, ZR: GRID "
            + (grid == 0 ? std::string("OFF") : std::to_string(grid));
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

void draw_run_over(Canvas& canvas, const Theme& theme, const RunOver& over, const Area& game) {
    constexpr float kHeight = 62.0f;
    constexpr float kBelow = 6.0f;
    const float width = std::max({canvas.text_width(Font::kBody, over.title),
                                  canvas.text_width(Font::kSmall, over.result),
                                  canvas.text_width(Font::kSmall, over.keys)}) + 28.0f;
    const float middle = std::clamp(game.x + game.width / 2.0f, width / 2.0f + kBelow,
                                    canvas.width() - width / 2.0f - kBelow);
    const Area panel{middle - width / 2.0f, canvas.height() - kHeight - kBelow, width, kHeight};
    canvas.set_layer(0.0f, 0.0f, 1.0f);
    canvas.box(panel, 8.0f, with_opacity(theme.panel, 0.88f));
    canvas.frame(panel, 6.0f, 1.0f, {theme.main, theme.second});
    const auto line = [&](Font font, float y, const std::string& text, const Color& color) {
        (void)canvas.text(middle - canvas.text_width(font, text) / 2.0f, panel.y + y, font, text, color);
    };
    line(Font::kBody, 14.0f, over.title, theme.text);
    line(Font::kSmall, 32.0f, over.result, theme.second);
    line(Font::kSmall, 49.0f, over.keys, over.buttons ? theme.text : theme.dim);
}

void MenuView::draw_booklet_footer(Canvas& canvas, const Theme& theme) const {
    canvas.set_layer(0.0f, 0.0f, picture_opacity_);
    const float middle = canvas.height() - 11.0f;
    canvas.box({0.0f, canvas.height() - kBookletFooter, canvas.width(), kBookletFooter}, 0.0f,
               Color{0, 0, 0, 200}); // also over a page that is large
    const float right = (canvas.width() + Canvas::kLayoutWidth) / 2.0f - 24.0f;
    const float left = right - Canvas::kLayoutWidth + 48.0f;
    const bool large = booklet_.zoomed();
    float hint = draw_hint(canvas, theme, right, "B", large ? "SMALLER" : "BACK", middle);
    if (!large) {
        hint = draw_hint(canvas, theme, hint, "A", "LARGER", middle);
    }
    (void)draw_hint(canvas, theme, hint, "ZL ZR", "TURN THE PAGE", middle);
    (void)canvas.text(left, middle, Font::kSmall,
                      booklet_.place() + (large ? "     DIRECTIONS: MOVE" : ""), theme.dim);
}

void MenuView::draw(Canvas& canvas, const Theme& theme, const OptionsMenu& menu,
                    const Settings& settings, const JukeboxPlayer& jukebox, const Area* marked) {
    const float open = eased(shown_);
    const float rise = (1.0f - open) * 14.0f;
    if (menu.is_open() && menu.picture(settings).arrange) {
        draw_arrange_help(canvas, theme, menu, settings, marked);
        return;
    }
    canvas.set_layer(0.0f, 0.0f, open);
    if (menu.page() == MenuPage::kManual) { // the caller draws the pages on top
        canvas.box({0.0f, 0.0f, canvas.width(), canvas.height()}, 0.0f, with_opacity(Color{0, 0, 0}, 0.86f));
        picture_opacity_ = open * eased(1.0f - arrival_);
        return;
    }
    canvas.box({0.0f, 0.0f, canvas.width(), canvas.height()}, 0.0f,
               with_opacity(Color{0, 0, 0}, 0.55f * (1.0f - clearness_)));

    canvas.set_centered_layer(0.0f, rise, open);
    const MenuPicture wanted = menu.picture(settings);
    const float right = row_right(wanted);
    const bool is_jukebox = menu.page() == MenuPage::kJukebox;
    float hint = right;
    if (wanted.live) {
        draw_sheet(canvas, theme, menu.title(), 0.93f, right);
        (void)draw_game_logo(canvas, theme);
    } else {
        draw_sheet(canvas, theme, is_jukebox ? "" : menu.title(), 0.93f - 0.5f * clearness_);
        const float logo_right = draw_game_logo(canvas, theme);
        if (is_jukebox) {
            jukebox_page_.draw_title(canvas, theme, {}, jukebox.list(), menu.title(), logo_right + 20.0f);
        } else {
            hint = draw_hint(canvas, theme, kInsideRight, "B", "BACK");
            hint = draw_hint(canvas, theme, hint, "A", "SELECT");
            if (wanted.overlay) {
                hint = draw_hint(canvas, theme, hint, "Y", "FULL SCREEN");
            }
        }
    }
    if (!is_jukebox) {
        (void)canvas.text(kInsideLeft, kFooterMiddle, Font::kSmall,
                          canvas.fit(Font::kSmall, menu.help(settings), hint - kInsideLeft, false),
                          theme.dim);
    }

    const float arrived = eased(1.0f - arrival_);
    canvas.set_centered_layer(0.0f, rise, open * arrived);
    if (is_jukebox) {
        jukebox_page_.draw(canvas, theme, {}, jukebox, settings.jukebox);
        jukebox_page_.draw_footer(canvas, theme, {}, jukebox, "BACK");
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
    if (wanted.shown && !wanted.overlay) { // the caller draws the overlay's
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
