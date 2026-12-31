#include "platform/jukebox_page.hpp"

#include "platform/ui_parts.hpp"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace recca::platform {
namespace {

constexpr float kButton = 15.0f; // radius
constexpr float kButtonStep = 2.0f * kButton + 8.0f;
constexpr float kRow = 18.5f;     // of the list

Area player_area(const PageLayout& page) {
    return {page.left, page.first_row - 2.0f, page.right - page.left, page.player};
}

float list_top(const PageLayout& page) {
    return page.first_row + page.player + 2.0f * kRow + 10.0f;
}

// Where the cursor is in the list, and what right does there.
std::string help(const Jukebox& jukebox) {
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

std::string minutes(float time) {
    const int seconds = static_cast<int>(time);
    const std::string rest = std::to_string(seconds % 60);
    return std::to_string(seconds / 60) + ":" + (rest.size() < 2u ? "0" : "") + rest;
}

void draw_player(Canvas& canvas, const Theme& theme, const PageLayout& page,
                 const JukeboxPlayer& player) {
    const Area area = player_area(page);
    const float buttons_left =
        page.right - static_cast<float>(Jukebox::kButtonCount) * kButtonStep - 2.0f;
    using Focus = Jukebox::Focus;
    const Jukebox& jukebox = player.list();
    const float middle = area.y + area.height / 2.0f;
    const Jukebox::Track* const current = jukebox.current();
    const bool sounds = current != nullptr && !jukebox.paused();

    canvas.box(area, 6.0f, {with_opacity(theme.main, 0.35f), with_opacity(theme.main, 0.10f)});
    std::string large = std::to_string(jukebox.track_count());
    std::string small = jukebox.ready() ? "TRACKS" : "READING FILES";
    if (current != nullptr) {
        large = minutes(jukebox.seconds());
        small = jukebox.paused() ? "PAUSED"
            : current->number.songs > 1 ? "SONG " + std::to_string(current->number.song) + " OF "
                  + std::to_string(current->number.songs)
            : jukebox.format();
    }
    (void)canvas.text(area.x + 12.0f, middle - 7.0f, Font::kLarge, large, theme.text);
    (void)canvas.text(area.x + 12.0f, middle + 11.0f, Font::kSmall, small, theme.dim);

    const float text_left = area.x + 104.0f;
    const float space = buttons_left - 14.0f - text_left;
    // The name is in the header, so this is where the file is.
    const std::string text = current == nullptr ? "PICK A TRACK"
        : canvas.fit(Font::kBody, current->game_track >= 0 ? "FROM THE GAME" : current->choice.file,
                     space, true);
    (void)canvas.text(text_left + (space - canvas.text_width(Font::kBody, text)) / 2.0f, middle,
                      Font::kBody, text, theme.dim);

    for (int button = 0; button < Jukebox::kButtonCount; ++button) {
        const float x = buttons_left + kButton + static_cast<float>(button) * kButtonStep;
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
        } else if (button == Jukebox::kViewButton) { // corners of a screen
            for (const float side : {-1.0f, 1.0f}) {
                canvas.box({x + side * 6.0f - 1.0f, middle - 5.0f, 2.0f, 4.0f}, 0.0f, ink);
                canvas.box({x + side * 6.0f - 1.0f, middle + 1.0f, 2.0f, 4.0f}, 0.0f, ink);
                canvas.box({x + side * 4.5f - 2.5f, middle - 6.0f, 5.0f, 2.0f}, 0.0f, ink);
                canvas.box({x + side * 4.5f - 2.5f, middle + 4.0f, 5.0f, 2.0f}, 0.0f, ink);
            }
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
}

// From the first time that the wave goes up through the middle, so that it stands still.
void draw_wave(Canvas& canvas, const Theme& theme, const std::vector<float>& samples,
               const Area& area) {
    constexpr std::size_t kShown = 1024; // of 4096
    std::size_t start = (samples.size() - kShown) / 2u;
    for (std::size_t i = start; i > start - kShown; --i) {
        if (samples[i - 1u] < 0.0f && samples[i] >= 0.0f) {
            start = i;
            break;
        }
    }
    constexpr float kLoud = 2.2f; // music is far from the largest sample
    const float middle = area.y + area.height / 2.0f;
    canvas.box({area.x, middle - 0.4f, area.width, 0.8f}, 0.0f, with_opacity(theme.dim, 0.4f));
    constexpr int kPoints = 340;
    const auto at = [&](int point) {
        const std::size_t i = start + static_cast<std::size_t>(point) * kShown / kPoints;
        const float value = std::clamp(samples[std::min(i, samples.size() - 1u)] * kLoud, -1.0f, 1.0f);
        return Point{area.x + area.width * static_cast<float>(point) / kPoints,
                     middle - value * area.height * 0.48f};
    };
    for (int point = 1; point < kPoints; ++point) {
        const Point a = at(point - 1);
        const Point b = at(point);
        canvas.line(a, b, 1.4f, mix(theme.main, theme.second, static_cast<float>(point) / kPoints));
    }
}

} // namespace

void JukeboxPage::draw_title(Canvas& canvas, const Theme& theme, const PageLayout& page, const Jukebox& jukebox,
                             const std::string& otherwise, float left) {
    if (starts_ != jukebox.starts()) {
        starts_ = jukebox.starts();
        title_since_ = time_;
    }
    if (const Jukebox::Track* const current = jukebox.current()) {
        draw_moving_title(canvas, theme, current->name, left, page.right, time_ - title_since_,
                          page.header);
    } else {
        canvas.text_right(page.right, page.header, Font::kTitle, otherwise, theme.text);
    }
}

void JukeboxPage::draw_footer(Canvas& canvas, const Theme& theme, const PageLayout& page, const JukeboxPlayer& player,
                              const char* back) const {
    const Jukebox& jukebox = player.list();
    if (view_open_) {
        const float left = draw_hint(canvas, theme, page.right, "B", "LIST", page.footer);
        (void)draw_hint(canvas, theme, left, "A", jukebox.paused() ? "PLAY" : "PAUSE", page.footer);
        (void)canvas.text(page.left, page.footer, Font::kSmall,
                          jukebox.current() == nullptr ? "" : minutes(jukebox.seconds()), theme.dim);
        return;
    }
    const bool picking = jukebox.picking() != Jukebox::Picking::kNo;
    float hint = draw_hint(canvas, theme, page.right, "B", jukebox.in_folder() ? "UP" : back, page.footer);
    hint = draw_hint(canvas, theme, hint, "A", picking ? "CHOOSE" : "SELECT", page.footer);
    hint = draw_hint(canvas, theme, hint, "ZL ZR", "PAGE", page.footer);
    hint = draw_hint(canvas, theme, hint, "-", "FAVORITE", page.footer);
    hint = draw_hint(canvas, theme, hint, "Y X", "LETTER", page.footer);
    (void)canvas.text(page.left, page.footer, Font::kSmall,
                      canvas.fit(Font::kSmall, help(jukebox), hint - page.left, false),
                      theme.dim);
}

void JukeboxPage::draw(Canvas& canvas, const Theme& theme, const PageLayout& page, const JukeboxPlayer& player,
                            const JukeboxOptions& options) const {
    if (view_open_) {
        const Area picture{page.left, page.first_row, page.right - page.left,
                           page.footer - 16.0f - page.first_row};
        canvas.box(picture, 5.0f, with_opacity(Color{0, 0, 0}, 0.35f));
        draw_wave(canvas, theme, player.wave().samples(),
                  {picture.x + 6.0f, picture.y + 6.0f, picture.width - 12.0f, picture.height - 12.0f});
        return;
    }
    using Focus = Jukebox::Focus;
    const float options_top = page.first_row + page.player + 4.0f;
    const float top_of_list = list_top(page);
    const std::size_t list_rows = rows_shown(page);
    const Jukebox& jukebox = player.list();
    draw_player(canvas, theme, page, player);

    // Two in a row.
    const auto option = [&](Focus focus, const char* label, const std::string& text) {
        const int place = static_cast<int>(focus) - static_cast<int>(Focus::kShow);
        const float top = options_top + (place >= 2 ? kRow : 0.0f);
        const float half = (page.right - page.left) / 2.0f;
        const float left = place % 2 == 0 ? page.left : page.left + half + 8.0f;
        const float right = place % 2 == 0 ? page.left + half - 8.0f : page.right;
        const std::string value = canvas.fit(Font::kBody, text, half - 110.0f, false);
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
    option(Focus::kShow, "SHOW", jukebox.show_name(options.show));
    option(Focus::kView, "VIEW", jukebox_view_name(options.view));
    option(Focus::kOrder, "ORDER", jukebox_order_name(options.order));
    if (jukebox.can_find()) {
        option(Focus::kFind, "FIND",
               jukebox.found_text().empty() ? "PRESS A" : jukebox.found_text());
    }
    canvas.box({page.left, top_of_list - 4.0f, page.right - page.left, 1.0f}, 0.0f,
               with_opacity(theme.dim, 0.4f));

    const std::vector<Jukebox::Row>& rows = jukebox.rows();
    if (rows.empty()) {
        (void)canvas.text(page.left + 2.0f, top_of_list + kRow, Font::kBody,
                          !jukebox.found_text().empty() ? "NOTHING FOUND"
                              : options.show == JukeboxShow::kFavorites
                              ? "PRESS MINUS ON A TRACK TO MARK IT AS A FAVORITE"
                              : "PUT MUSIC FILES IN THE MUSIC FOLDER", theme.dim);
        return;
    }
    const std::size_t last_first = rows.size() > list_rows ? rows.size() - list_rows : 0u;
    const std::size_t first = std::min(
        jukebox.cursor() > list_rows / 2u ? jukebox.cursor() - list_rows / 2u : 0u, last_first);
    for (std::size_t row = first; row < std::min(first + list_rows, rows.size()); ++row) {
        const Jukebox::Row& entry = rows[row];
        using Type = Jukebox::Row::Type;
        const float top = top_of_list + static_cast<float>(row - first) * kRow;
        const float row_middle = top + (kRow - 1.0f) / 2.0f;
        const bool chosen = jukebox.focus() == Focus::kTracks && row == jukebox.cursor();
        if (chosen) {
            draw_highlight(canvas, theme, top, page.right - 8.0f, kRow, page.left);
        }
        const bool playing = jukebox.is_current(rows[row]);
        if (playing) {
            canvas.polygon({{page.left + 3.0f, row_middle - 4.0f}, {page.left + 9.5f, row_middle},
                            {page.left + 3.0f, row_middle + 4.0f}}, theme.second);
        }
        const bool choice = entry.type == Type::kOriginal || entry.type == Type::kAnyFavorite
            || entry.type == Type::kAnyFile;
        if (choice) {
            draw_star(canvas, page.left + 6.0f, row_middle, 5.0f, theme.second);
        } else if (entry.type != Type::kTrack) { // a folder, or an arrow out of it
            if (entry.type == Type::kUp) {
                draw_chevron(canvas, page.left + 6.0f, row_middle, -1.0f, theme.second);
            } else {
                canvas.box({page.left + 1.0f, row_middle - 5.0f, 5.0f, 3.0f}, 1.0f, theme.second);
                canvas.box({page.left + 1.0f, row_middle - 3.5f, 11.0f, 8.0f}, 1.0f, theme.second);
            }
        }
        const std::string kind = entry.type == Type::kUp ? "BACK"
            : entry.type == Type::kOriginal ? ""
            : entry.type == Type::kAnyFavorite ? std::to_string(jukebox.favorites().size())
            : entry.type != Type::kTrack ? std::to_string(entry.count)
            : jukebox.row_format(entry);
        if (jukebox.is_favorite(entry)) {
            draw_star(canvas, page.right - 58.0f, row_middle, 5.0f, theme.second);
        }
        (void)canvas.text(page.left + 16.0f, row_middle, Font::kBody,
                          canvas.fit(Font::kBody, jukebox.row_name(entry),
                                     page.right - page.left - 122.0f, false),
                          chosen ? kWhite : playing ? theme.second : theme.text);
        canvas.text_right(page.right - 18.0f, row_middle, Font::kSmall, kind, theme.dim);
    }
    if (last_first > 0u) {
        const float list_height = static_cast<float>(list_rows) * kRow;
        const float part = static_cast<float>(list_rows) / static_cast<float>(rows.size());
        const float height = std::max(list_height * part, 10.0f);
        const float place = static_cast<float>(first) / static_cast<float>(last_first);
        canvas.box({page.right - 4.0f, top_of_list + place * (list_height - height), 3.0f, height},
                   1.5f, theme.second);
    }
}

PageAction JukeboxPage::press(JukeboxPlayer& player, JukeboxOptions& options, UiKey key) {
    Jukebox& list = player.list();
    if (view_open_) {
        switch (key) {
        case UiKey::kAccept: list.toggle(options); return PageAction::kDone;
        case UiKey::kBack: view_open_ = false; return PageAction::kDone;
        case UiKey::kJoin: return PageAction::kFavorite;
        case UiKey::kMenu:
        case UiKey::kStart:
        case UiKey::kEscape: return PageAction::kNone;
        default: return PageAction::kDone;
        }
    }
    if (key == UiKey::kAccept && list.focus() == Jukebox::Focus::kButtons
        && list.button() == Jukebox::kViewButton) {
        view_open_ = list.current() != nullptr;
        return PageAction::kDone;
    }
    if (key == UiKey::kAccept && list.focus() == Jukebox::Focus::kFind) {
        return PageAction::kFind;
    }
    if (key == UiKey::kJoin) {
        return PageAction::kFavorite;
    }
    return jukebox_key(list, options, key) ? PageAction::kDone : PageAction::kNone;
}

std::size_t JukeboxPage::rows_shown(const PageLayout& page) {
    return static_cast<std::size_t>((page.footer - 9.0f - list_top(page)) / kRow);
}

} // namespace recca::platform
