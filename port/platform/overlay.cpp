#include "platform/overlay.hpp"

#include "runtime/game_addresses.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <iterator>
#include <utility>

namespace recca::platform {
namespace {

constexpr float kGlowSeconds = 1.2f;
constexpr int kMoveLimit = 1000; // more than any screen

// The sizes inside a pill follow the text.
struct PillShape {
    float cap;     // height of a capital letter
    float height;
    float padding;
    float space;   // between the parts
    float mark;    // width of one mark
    float margin;  // to the edge of the screen
    float gap;     // between pills
    float pad;     // unit of the controller
    float bar;     // width of a level

    PillShape(const Canvas& canvas, Font font)
        : cap(canvas.atlas().cap_height(font) / canvas.atlas().scale()), height(cap * 2.3f),
          padding(cap * 1.0f), space(cap * 0.7f), mark(cap * 0.75f), margin(cap * 0.85f), gap(cap * 0.4f),
          pad(cap * 0.8f), bar(cap * 11.0f) {}

    float height_of(const Pill& pill) const {
        return pill.buttons < 0 ? height : pad * 4.6f;
    }
};

constexpr std::size_t kGameMode = 0x00FDu; // the title's choice
constexpr std::uint8_t kNormalMode = 0u;
constexpr std::uint8_t kScoreAttackMode = 2u;
constexpr std::uint8_t kTimeAttackMode = 4u;
constexpr std::size_t kNormalBest = 0x07F4u;      // seven digit tiles like the score
constexpr std::size_t kScoreAttackBest = 0x00F0u;
constexpr std::size_t kBestTime = 0x00F7u;        // minutes, seconds, hundredths
constexpr std::size_t kTime = 0x007Fu;            // the same, of this game
constexpr std::size_t kLives = 0x0086u;
constexpr std::size_t kEnergy = 0x008Eu; // high half: marks in the status line
constexpr std::size_t kScoreLow = 0x0078u; // seven digit tiles, lowest digit first
constexpr std::uint8_t kDigitTile = 0x20u;
constexpr std::size_t kSpeedStep = 0x008Du; // 0..7, one up with each SELECT

bool at_top(Place place) {
    return place <= Place::kTopRight;
}

bool at_bottom(Place place) {
    return place >= Place::kBottomLeft && place <= Place::kBottomRight;
}

// 0 = left, 1 = middle, 2 = right
int column(Place place) {
    return (static_cast<int>(place) - 1) % 3;
}

// The digit tiles at these addresses as text, or an empty string if one is not a digit.
std::string digits(const Machine& machine, std::initializer_list<std::size_t> addresses) {
    std::string text;
    for (const std::size_t address : addresses) {
        const int value = machine.ram[address] - kDigitTile;
        if (value < 0 || value > 9) {
            return std::string();
        }
        text += static_cast<char>('0' + value);
    }
    return text;
}

// Six digits as MM:SS:HH.
std::string clock_text(const Machine& machine, std::size_t start) {
    const std::string time = digits(
        machine, {start, start + 1u, start + 2u, start + 3u, start + 4u, start + 5u});
    return time.empty() ? time
        : time.substr(0, 2) + ":" + time.substr(2, 2) + ":" + time.substr(4, 2);
}

constexpr const char* kPartNames[] = { // in the settings file
    "fps", "music", "score", "high_score", "lives", "energy", "speed", "time", "buttons",
    "boss",
};
static_assert(sizeof(kPartNames) / sizeof(kPartNames[0]) == kOverlayParts, "one for each part");

constexpr const char* kJoinMarks[] = {"", "+", "/"}; // for Join, in the settings file

Font overlay_font(OverlaySize size) {
    return static_cast<Font>(static_cast<int>(Font::kOverlayTiny) + static_cast<int>(size));
}

Font pill_font(const Pill& pill, Font others, int smaller) {
    const Font wanted = pill.size > 0
        ? overlay_font(static_cast<OverlaySize>(pill.size - 1)) : others;
    const Font smallest = wanted >= Font::kOverlayTiny ? Font::kOverlayTiny : Font::kTiny;
    return static_cast<Font>(std::max(static_cast<int>(wanted) - smaller,
                                      static_cast<int>(smallest)));
}

// Width of everything in a pill but the value, without the space around it.
float fixed_width(const Canvas& canvas, Font font, const PillShape& shape, const Pill& pill) {
    if (pill.buttons >= 0) {
        return shape.pad * 12.2f;
    }
    float width = 0.0f;
    int parts = pill.value.empty() ? 0 : 1;
    if (!pill.label.empty()) {
        width += canvas.text_width(font, pill.label);
        ++parts;
    }
    if (pill.note) {
        width += shape.cap;
        ++parts;
    }
    if (!pill.detail.empty()) {
        width += canvas.text_width(font, pill.detail);
        ++parts;
    }
    if (pill.level >= 0.0f) {
        width += shape.bar;
        ++parts;
    }
    if (pill.marks >= 0) {
        width += static_cast<float>(pill.mark_count) * shape.mark;
        ++parts;
    }
    return width + static_cast<float>(std::max(parts - 1, 0)) * shape.space;
}

// A note as high as a capital letter.
void draw_note(Canvas& canvas, float left, float middle, float cap, Color color) {
    const float top = middle - cap * 0.6f;
    const float bottom = middle + cap * 0.55f;
    const float stem = left + cap * 0.52f;
    const float thickness = std::max(cap * 0.14f, 1.0f);
    canvas.box({left, bottom - cap * 0.42f, cap * 0.6f, cap * 0.42f}, cap * 0.2f, color);
    canvas.box({stem - thickness / 2.0f, top, thickness, cap * 0.95f}, 0.0f, color);
    canvas.polygon({{stem, top}, {stem + cap * 0.42f, top + cap * 0.32f},
                    {stem + cap * 0.42f, top + cap * 0.58f}, {stem, top + cap * 0.3f}}, color);
}

// A NES controller: directions, SELECT and START, B and A.
void draw_controller(Canvas& canvas, const Theme& theme, Font font, float left, float middle,
                     float unit, const ButtonLights& lights) {
    const auto light = [&](Button button) { return lights[static_cast<std::size_t>(button)]; };
    const auto color = [&](Button button) {
        return mix(with_opacity(theme.dim, 0.35f), theme.second, light(button));
    };
    const float arm = unit * 1.1f;
    const float center = left + unit * 1.65f;
    const float half = arm / 2.0f;
    canvas.box({center - half, middle - half, arm, arm}, 0.0f, with_opacity(theme.dim, 0.35f));
    const float corner = unit * 0.3f;
    canvas.box({center - half, middle - half - arm, arm, arm}, corner, color(Button::kUp));
    canvas.box({center - half, middle + half, arm, arm}, corner, color(Button::kDown));
    canvas.box({center - half - arm, middle - half, arm, arm}, corner, color(Button::kLeft));
    canvas.box({center + half, middle - half, arm, arm}, corner, color(Button::kRight));

    float x = left + unit * 4.1f;
    for (const Button button : {Button::kSelect, Button::kStart}) {
        canvas.box({x, middle + unit * 0.3f, unit * 1.3f, unit * 0.55f}, unit * 0.27f,
                   color(button));
        x += unit * 1.6f;
    }
    x = left + unit * 7.9f;
    const float size = unit * 2.0f;
    for (const Button button : {Button::kB, Button::kA}) {
        const std::string name = button == Button::kA ? "A" : "B";
        canvas.box({x, middle - size / 2.0f, size, size}, size / 2.0f, color(button));
        (void)canvas.text(x + (size - canvas.text_width(font, name)) / 2.0f, middle, font, name,
                          mix(theme.text, theme.panel, light(button)));
        x += unit * 2.3f;
    }
}

// Slanted bars or arrowheads, like the ones in the game's status line.
void draw_marks(Canvas& canvas, const Theme& theme, const PillShape& shape, const Pill& pill,
                float x, float middle) {
    const float top = middle - shape.cap / 2.0f;
    const float bottom = middle + shape.cap / 2.0f;
    for (int mark = 0; mark < pill.mark_count; ++mark) {
        const float left = x + static_cast<float>(mark) * shape.mark;
        const Color color = mark < pill.marks ? theme.main : with_opacity(theme.dim, 0.3f);
        if (pill.arrows) {
            canvas.polygon({{left, top}, {left + shape.mark * 0.8f, middle}, {left, bottom}},
                           color);
            continue;
        }
        const float slant = shape.cap * 0.35f;
        const float width = shape.mark * 0.55f;
        canvas.polygon({{left + slant, top}, {left + slant + width, top}, {left + width, bottom},
                        {left, bottom}}, color);
    }
}

void draw_content(Canvas& canvas, const Theme& theme, Font font, const PillShape& shape,
                  const Pill& pill, const std::string& value, float x, float middle,
                  const ButtonLights& lights) {
    if (pill.buttons >= 0) {
        draw_controller(canvas, theme, font, x, middle, shape.pad, lights);
        return;
    }
    if (pill.note) {
        draw_note(canvas, x, middle, shape.cap, theme.second);
        x += shape.cap + shape.space;
    }
    if (!pill.label.empty()) {
        x = canvas.text(x, middle, font, pill.label, theme.second) + shape.space;
    }
    if (!value.empty()) {
        x = canvas.text(x, middle, font, value, theme.text) + shape.space;
    }
    if (!pill.detail.empty()) {
        x = canvas.text(x, middle, font, pill.detail, theme.dim) + shape.space;
    }
    if (pill.level >= 0.0f) {
        const Area bar{x, middle - shape.cap * 0.35f, shape.bar, shape.cap * 0.7f};
        canvas.box(bar, bar.height / 2.0f, with_opacity(theme.dim, 0.3f));
        const float width = std::max(bar.width * std::min(pill.level, 1.0f), bar.height);
        if (pill.level > 0.0f) {
            canvas.box({bar.x, bar.y, width, bar.height}, bar.height / 2.0f,
                       {theme.main, theme.second});
        }
        x += shape.bar + shape.space;
    }
    if (pill.marks >= 0) {
        draw_marks(canvas, theme, shape, pill, x, middle);
    }
}

float between(const PillShape& shape) { // joined pills, with a line in the middle
    return 2.0f * shape.space;
}

// The width of the row that the box ends with, or of its widest one.
float row_width(const PillShape& shape, const PlacedBox& box, bool widest) {
    float row = 0.0f;
    float most = 0.0f;
    for (const PlacedPill& pill : box.pills) {
        row = pill.new_row ? pill.width : row + between(shape) + pill.width;
        most = std::max(most, row);
    }
    return widest ? most : row;
}

// The size of the box, and where its pills are in it.  Rows go to the side of the
// screen that the box is on.
void arrange_rows(const Canvas& canvas, const std::vector<Pill>& pills, PlacedBox& box) {
    const PillShape shape(canvas, box.font);
    const float content = row_width(shape, box, true);
    box.area.width = content + 2.0f * shape.padding;
    const float less = shape.cap * 0.55f; // rows are closer than boxes
    float top = 0.0f;
    for (std::size_t start = 0; start < box.pills.size();) {
        std::size_t end = start + 1u;
        float width = box.pills[start].width;
        float height = shape.height_of(pills[box.pills[start].index]);
        for (; end < box.pills.size() && !box.pills[end].new_row; ++end) {
            width += between(shape) + box.pills[end].width;
            height = std::max(height, shape.height_of(pills[box.pills[end].index]));
        }
        top -= start > 0u ? less : 0.0f;
        const int side = column(box.place);
        float x = shape.padding
            + (content - width) * (side == 0 ? 0.0f : side == 1 ? 0.5f : 1.0f);
        for (; start < end; ++start) {
            box.pills[start].x = x;
            box.pills[start].middle = top + height / 2.0f;
            x += box.pills[start].width + between(shape);
        }
        top += height;
    }
    box.area.height = top;
}

bool touch(const Area& a, const Area& b, float gap) {
    return a.x < b.x + b.width + gap && b.x < a.x + a.width + gap
        && a.y < b.y + b.height + gap && b.y < a.y + a.height + gap;
}

} // namespace

OverlayLayout::OverlayLayout() {
    for (std::size_t part = 0; part < kOverlayParts; ++part) {
        items_[part].part = static_cast<OverlayPart>(part);
    }
}

const OverlayItem& OverlayLayout::item(OverlayPart part) const {
    return *std::find_if(items_.begin(), items_.end(),
                         [part](const OverlayItem& item) { return item.part == part; });
}

OverlayItem& OverlayLayout::item(OverlayPart part) {
    return *std::find_if(items_.begin(), items_.end(),
                         [part](const OverlayItem& item) { return item.part == part; });
}

int OverlayLayout::position(OverlayPart part) const {
    const Place place = item(part).place;
    int number = 0;
    for (const OverlayItem& other : items_) {
        number += other.place == place ? 1 : 0;
        if (other.part == part) {
            break;
        }
    }
    return number;
}

int OverlayLayout::count_at(Place place) const {
    return static_cast<int>(
        std::count_if(items_.begin(), items_.end(),
                      [place](const OverlayItem& item) { return item.place == place; }));
}

OverlayPart OverlayLayout::before(OverlayPart part) const {
    const Place place = item(part).place;
    OverlayPart last = part;
    for (const OverlayItem& other : items_) {
        if (other.part == part) {
            return last;
        }
        last = other.place == place ? other.part : last;
    }
    return part;
}

OverlayPart OverlayLayout::leader(OverlayPart part) const {
    while (item(part).joined != Join::kNo && before(part) != part) {
        part = before(part);
    }
    return part;
}

OverlayPart OverlayLayout::last(OverlayPart part) const {
    const OverlayPart first = leader(part);
    OverlayPart result = first;
    for (const OverlayItem& other : items_) {
        if (other.place == item(first).place && leader(other.part) == first) {
            result = other.part;
        }
    }
    return result;
}

void OverlayLayout::move(OverlayPart part, int direction) {
    std::vector<std::size_t> same; // where the parts at this place are in the list
    std::size_t at = 0;
    for (std::size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].place == item(part).place) {
            at = items_[i].part == part ? same.size() : at;
            same.push_back(i);
        }
    }
    const std::size_t next = (at + same.size() + (direction > 0 ? 1u : same.size() - 1u))
        % same.size();
    // At the ends the part goes around all others, so that they keep their order.
    if (direction > 0 && next < at) {
        for (std::size_t i = at; i > 0u; --i) {
            std::swap(items_[same[i]], items_[same[i - 1u]]);
        }
    } else if (direction < 0 && next > at) {
        for (std::size_t i = at; i < next; ++i) {
            std::swap(items_[same[i]], items_[same[i + 1u]]);
        }
    } else {
        OverlayItem& one = items_[same[at]];
        OverlayItem& two = items_[same[next]];
        const bool same_box = leader(one.part) == leader(two.part);
        std::swap(one, two);
        if (same_box) { // the box stays as it is
            std::swap(one.joined, two.joined);
            std::swap(one.pinned, two.pinned);
            std::swap(one.x, two.x);
            std::swap(one.y, two.y);
            std::swap(one.size, two.size);
        }
    }
}

void OverlayLayout::move_box(OverlayPart first, Place place) {
    std::vector<OverlayItem> box;
    std::vector<OverlayItem> rest;
    for (const OverlayItem& other : items_) {
        const bool moves = other.place == item(first).place && leader(other.part) == first;
        (moves ? box : rest).push_back(other);
    }
    for (OverlayItem& moved : box) {
        moved.place = place;
    }
    box.front().joined = Join::kNo;
    rest.insert(rest.end(), box.begin(), box.end());
    std::copy(rest.begin(), rest.end(), items_.begin());
}

void OverlayLayout::set_place(OverlayPart part, Place place) {
    const OverlayPart first = leader(part);
    const bool alone = last(part) == first;
    if (part == first && !alone && place != Place::kOff) {
        item(part).pinned = false;
        move_box(part, place);
        return;
    }
    if (part == first && !alone) { // the next one leads now
        const OverlayItem old = item(part);
        const auto next = std::find_if(items_.begin(), items_.end(), [&](const OverlayItem& other) {
            return other.part != part && other.place == old.place && leader(other.part) == part;
        });
        next->joined = Join::kNo;
        next->pinned = old.pinned;
        next->x = old.x;
        next->y = old.y;
        next->size = old.size;
    }
    OverlayItem& moved = item(part);
    moved.place = place;
    moved.joined = Join::kNo;
    moved.pinned = false;
    moved.x = moved.y = 0;
    if (place != Place::kOff && last(part) != part) { // it would split another box
        for (OverlayItem& other : items_) {
            if (other.part == part) {
                std::rotate(&other, &other + 1, items_.data() + items_.size());
                break;
            }
        }
    }
}

void OverlayLayout::pin(OverlayPart part, const Area& box, const Area& screen) {
    const OverlayPart first = leader(part);
    const float middle = box.x + box.width / 2.0f - screen.x;
    const int side = middle < screen.width / 3.0f ? 0 : middle <= screen.width * 2.0f / 3.0f ? 1 : 2;
    const bool top = box.y + box.height / 2.0f - screen.y < screen.height / 2.0f;
    const Place place = static_cast<Place>((top ? 1 : 4) + side);
    if (item(first).place != place) {
        move_box(first, place);
    }
    OverlayItem& pinned = item(first);
    const float free = screen.width - box.width;
    pinned.joined = Join::kNo;
    pinned.pinned = true;
    pinned.x = static_cast<int>(std::lround(box.x - screen.x - free * 0.5f * static_cast<float>(side)));
    pinned.y = static_cast<int>(
        std::lround(box.y - screen.y - (top ? 0.0f : screen.height - box.height)));
}

void OverlayLayout::join(OverlayPart part, OverlayPart to, Join how) {
    const OverlayPart first = leader(part);
    const OverlayPart target = leader(to);
    if (first == target || item(target).place == Place::kOff) {
        return;
    }
    std::vector<OverlayItem> box;
    std::vector<OverlayItem> rest;
    for (const OverlayItem& other : items_) {
        const bool moves = other.place == item(first).place && leader(other.part) == first;
        (moves ? box : rest).push_back(other);
    }
    const Place place = item(target).place;
    std::size_t end = 0; // right behind the target's box
    for (std::size_t i = 0; i < rest.size(); ++i) {
        end = rest[i].place == place && leader(rest[i].part) == target ? i + 1u : end;
    }
    for (OverlayItem& moved : box) {
        moved.place = place;
        moved.pinned = false;
        moved.x = moved.y = 0;
    }
    box.front().joined = how;
    rest.insert(rest.begin() + static_cast<std::ptrdiff_t>(end), box.begin(), box.end());
    std::copy(rest.begin(), rest.end(), items_.begin());
}

std::string OverlayLayout::to_text() const {
    std::string text;
    for (const OverlayItem& item : items_) {
        text += (text.empty() ? "" : " ")
            + std::string(kPartNames[static_cast<std::size_t>(item.part)])
            + std::to_string(static_cast<int>(item.place)) + kJoinMarks[static_cast<std::size_t>(item.joined)];
        text += item.pinned ? "h" + std::to_string(item.x) + "v" + std::to_string(item.y) : "";
        text += item.size != 0 ? "s" + std::to_string(item.size) : "";
    }
    return text;
}

void OverlayLayout::from_text(const std::string& text) {
    std::array<OverlayItem, kOverlayParts> items{};
    std::array<bool, kOverlayParts> known{};
    std::size_t count = 0;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t end = std::min(text.find(' ', start), text.size());
        const std::string word = text.substr(start, end - start);
        start = end + 1u;
        const std::size_t digit = word.find_first_of("0123456789");
        const int place = digit == std::string::npos ? -1 : word[digit] - '0';
        if (place < 0 || place >= static_cast<int>(Place::kCount)) {
            continue;
        }
        const auto number = [&](char name, int limit) {
            const std::size_t at = word.find(name, digit);
            return at == std::string::npos ? 0
                : static_cast<int>(std::clamp(std::strtol(word.c_str() + at + 1u, nullptr, 10),
                                              static_cast<long>(-limit), static_cast<long>(limit)));
        };
        for (std::size_t part = 0; part < kOverlayParts; ++part) {
            if (!known[part] && word.compare(0, digit, kPartNames[part]) == 0) {
                known[part] = true;
                items[count++] = {static_cast<OverlayPart>(part), static_cast<Place>(place),
                                  word.find('+', digit) != std::string::npos ? Join::kBeside
                                  : word.find('/', digit) != std::string::npos ? Join::kBelow
                                                                               : Join::kNo,
                                  word.find('h', digit) != std::string::npos,
                                  number('h', kMoveLimit), number('v', kMoveLimit),
                                  std::max(number('s', static_cast<int>(OverlaySize::kCount)), 0)};
                // Version 1.0 saved how far a box was from where it would be otherwise.
                OverlayItem& item = items[count - 1u];
                const int x = number('x', kMoveLimit);
                const int y = number('y', kMoveLimit);
                if ((x != 0 || y != 0) && item.place != Place::kOff && !in_status_line(item.place)) {
                    constexpr int kOldMargin = 8;
                    item.pinned = true;
                    item.x = x + kOldMargin * (1 - column(item.place));
                    item.y = y + (at_top(item.place) ? kOldMargin : -kOldMargin);
                }
            }
        }
    }
    for (std::size_t part = 0; part < kOverlayParts; ++part) {
        if (!known[part]) {
            items[count++].part = static_cast<OverlayPart>(part);
        }
    }
    items_ = items;
}

namespace {

// For each pill the first one of its box.
std::vector<std::size_t> leaders_of(const std::vector<Pill>& pills) {
    std::vector<std::size_t> leaders(pills.size());
    std::array<int, static_cast<std::size_t>(Place::kCount)> last;
    last.fill(-1);
    for (std::size_t i = 0; i < pills.size(); ++i) {
        int& first = last[static_cast<std::size_t>(pills[i].place)];
        first = first < 0 || pills[i].joined == Join::kNo ? static_cast<int>(i) : first;
        leaders[i] = static_cast<std::size_t>(first);
    }
    return leaders;
}

// Where a pinned box is: inside the area, also after it became wider.
void put_pinned(PlacedBox& box, const Pill& pill, const Area& area) {
    const float free_x = std::max(area.width - box.area.width, 0.0f);
    const float free_y = std::max(area.height - box.area.height, 0.0f);
    const float x = pill.x + free_x * 0.5f * static_cast<float>(column(box.place));
    const float y = pill.y + (at_top(box.place) ? 0.0f : free_y);
    box.area.x = area.x + std::clamp(x, 0.0f, free_x);
    box.area.y = area.y + std::clamp(y, 0.0f, free_y);
}

// taken: pinned boxes that are placed already.
Placement place_around(const Canvas& canvas, const Area& area, Font font,
                       const std::vector<Pill>& pills, int smaller, bool keep_joined,
                       const Area* status_line, std::vector<Area> taken) {
    constexpr std::size_t kPlaces = static_cast<std::size_t>(Place::kCount);
    const auto shown = [](const Pill& pill) { return pill.place != Place::kOff && !pill.empty(); };
    const auto place_of = [status_line](const Pill& pill) {
        return status_line != nullptr ? pill.place : without_status_line(pill.place);
    };
    const std::vector<std::size_t> leaders = leaders_of(pills);
    const auto pinned = [&](std::size_t pill) { return pills[leaders[pill]].pinned; };
    std::array<bool, kPlaces> used{};
    for (std::size_t i = 0; i < pills.size(); ++i) {
        used[static_cast<std::size_t>(place_of(pills[i]))] |= shown(pills[i]) && !pinned(i);
    }
    const PillShape usual(canvas, pill_font({}, font, smaller)); // for margins and gaps
    Placement result;

    // Into the box that it is joined with, or a new one.
    const auto add = [&](std::size_t i, float room, float widest, int less) {
        const Pill& pill = pills[i];
        // The first pill of a box decides how large its text is.
        const Font wanted = pill_font(pills[leaders[i]], font, less);
        PlacedBox* box = nullptr;
        for (PlacedBox& other : result.boxes) {
            box = other.leader == leaders[i] ? &other : box;
        }
        const PillShape shape(canvas, wanted);
        const float fixed = fixed_width(canvas, wanted, shape, pill);
        const bool beside = pill.joined == Join::kBeside;
        if (box != nullptr && beside
            && row_width(shape, *box, false) + between(shape) + fixed
                    + canvas.text_width(wanted, pill.value) + 2.0f * shape.padding > widest) {
            box = nullptr;
        }
        const bool first = box == nullptr;
        if (first) {
            result.boxes.push_back({place_of(pill), wanted, {}, pinned(i), leaders[i], {}});
            box = &result.boxes.back();
        }
        PlacedPill placed;
        placed.index = i;
        placed.new_row = first || !beside;
        placed.value = pill.value;
        if (placed.new_row) {
            placed.value = canvas.fit(wanted, pill.value, room - fixed - 2.0f * shape.padding, false);
            // Only the name of a track may be cut.
            result.fits = result.fits && (!keep_joined || pill.note || placed.value == pill.value);
        }
        placed.width = fixed + canvas.text_width(wanted, placed.value);
        box->pills.push_back(std::move(placed));
    };

    for (std::size_t i = 0; i < pills.size(); ++i) {
        if (shown(pills[i]) && pinned(i)) {
            add(i, area.width, area.width, 0);
        }
    }
    for (PlacedBox& box : result.boxes) {
        arrange_rows(canvas, pills, box);
        put_pinned(box, pills[box.leader], area);
        taken.push_back(box.area);
    }
    const std::size_t first_free = result.boxes.size();
    result.fits = true; // the others cannot change these

    // The sides first: the middle gets what they leave.
    float widest_side = 0.0f;
    for (const std::size_t place : {1u, 3u, 2u, 4u, 6u, 5u, 7u, 9u, 8u}) {
        const bool in_line = in_status_line(static_cast<Place>(place));
        const Area& around = in_line && status_line != nullptr ? *status_line : area;
        const std::size_t first_box = result.boxes.size();
        const std::size_t row = (place - 1u) / 3u * 3u + 1u;
        const bool in_middle = place == row + 1u;
        if (place == row) {
            widest_side = 0.0f;
        }
        // Up to three share a row; without one in the middle, half of it is free.
        const int neighbors = used[row] + used[row + 1u] + used[row + 2u];
        const int share = used[row + 1u] && neighbors > 1 ? 3 : std::max(neighbors, 1);
        const float room = in_middle && widest_side > 0.0f
            ? around.width - 2.0f * (widest_side + usual.margin + usual.gap)
            : around.width / static_cast<float>(share) - 2.0f * usual.margin;
        for (std::size_t i = 0; i < pills.size(); ++i) {
            if (static_cast<std::size_t>(place_of(pills[i])) == place && shown(pills[i])
                && !pinned(i)) {
                add(i, room, keep_joined ? around.width - 2.0f * usual.margin : room, smaller);
            }
        }

        float height = 0.0f;
        float width = 0.0f; // of all side by side
        for (std::size_t i = first_box; i < result.boxes.size(); ++i) {
            arrange_rows(canvas, pills, result.boxes[i]);
            const Area& box = result.boxes[i].area;
            height += box.height + (i > first_box ? usual.gap : 0.0f);
            width += box.width + (i > first_box ? usual.gap : 0.0f);
            widest_side = std::max(widest_side, box.width);
        }
        const int side = column(static_cast<Place>(place));
        if (in_line && width <= room + 0.5f) {
            widest_side = std::max(widest_side, width);
            float x = around.x + (side == 0 ? usual.margin
                : side == 1 ? (around.width - width) / 2.0f : around.width - usual.margin - width);
            for (std::size_t i = first_box; i < result.boxes.size(); ++i) {
                Area& box = result.boxes[i].area;
                box.x = x;
                box.y = around.y + (around.height - box.height) / 2.0f;
                x += box.width + usual.gap;
            }
            continue;
        }
        if (in_line) { // no room side by side
            result.fits = result.fits && height <= around.height;
        }
        float bottom = in_line ? around.y + (around.height + height) / 2.0f + usual.margin
                               : area.y + area.height;
        const bool line_used = status_line != nullptr && (used[7] || used[8] || used[9]);
        for (std::size_t i = first_box; line_used && !in_line && i < result.boxes.size(); ++i) {
            // Above the panel, unless there is enough room beside it.
            const float inside = result.boxes[i].area.width + usual.margin;
            const bool beside_it = (side == 0 && area.x + inside <= status_line->x)
                || (side == 2 && area.x + area.width - inside >= status_line->x + status_line->width);
            bottom = beside_it ? bottom : status_line->y;
        }
        const bool top = at_top(static_cast<Place>(place));
        float y = top ? area.y + usual.margin : bottom - usual.margin - height;
        for (std::size_t i = first_box; i < result.boxes.size(); ++i) {
            Area& box = result.boxes[i].area;
            box.x = around.x + (side == 0 ? usual.margin
                : side == 1 ? (around.width - box.width) / 2.0f
                            : around.width - usual.margin - box.width);
            box.y = y;
            y += box.height + usual.gap;
        }
        if (in_line) {
            continue;
        }
        // Past the pinned ones, away from the edge; those behind move along.
        const std::size_t count = result.boxes.size() - first_box;
        float moved = 0.0f;
        for (std::size_t number = 0; number < count; ++number) {
            Area& box = result.boxes[top ? first_box + number : result.boxes.size() - 1u - number].area;
            Area wanted = box;
            wanted.y += moved;
            for (std::size_t tries = 0; tries <= taken.size(); ++tries) {
                const auto hit = std::find_if(taken.begin(), taken.end(), [&](const Area& other) {
                    return touch(wanted, other, usual.gap * 0.5f);
                });
                if (hit == taken.end()) {
                    break;
                }
                wanted.y = top ? hit->y + hit->height + usual.gap
                               : hit->y - usual.gap - wanted.height;
            }
            if (wanted.y >= area.y && wanted.y + wanted.height <= area.y + area.height) {
                moved = wanted.y - box.y;
                box = wanted;
            }
        }
    }
    for (std::size_t i = first_free; i < result.boxes.size(); ++i) {
        const Area& box = result.boxes[i].area;
        result.fits = result.fits && box.x >= area.x && box.y >= area.y
            && box.x + box.width <= area.x + area.width
            && box.y + box.height <= area.y + area.height;
        for (std::size_t other = first_free; other < i; ++other) {
            result.fits = result.fits && !touch(box, result.boxes[other].area, usual.gap * 0.5f);
        }
    }
    return result;
}

} // namespace

Placement place_pills(const Canvas& canvas, const Area& area, Font font,
                      const std::vector<Pill>& pills, int smaller, bool keep_joined,
                      const Area* status_line) {
    return place_around(canvas, area, font, pills, smaller, keep_joined, status_line, {});
}

Placement place_beside(const Canvas& canvas, const Area& area, const Area& game, Font font,
                       const std::vector<Pill>& pills, int smaller, bool keep_joined,
                       const Area* status_line) {
    const float least_width = area.width * 0.11f;
    const float least_height = area.height * 0.067f;
    enum Panel { kLeftPanel, kRightPanel, kTopPanel, kBottomPanel, kLinePanel,
                 kPinned, kPanels };
    const float right = game.x + game.width;
    const float bottom = game.y + game.height;
    const std::array<Area, kPanels> panels{{
        {area.x, area.y, game.x - area.x, area.height},
        {right, area.y, area.x + area.width - right, area.height},
        {area.x, area.y, area.width, game.y - area.y},
        {area.x, bottom, area.width, area.y + area.height - bottom},
        area,
        area,
    }};
    const bool on_left = panels[kLeftPanel].width >= least_width;
    const bool on_right = panels[kRightPanel].width >= least_width;
    const bool at_sides = on_left || on_right;
    const bool above = panels[kTopPanel].height >= least_height;
    const bool below = panels[kBottomPanel].height >= least_height;
    if (!at_sides && !above && !below) {
        return place_pills(canvas, area, font, pills, smaller, keep_joined, status_line);
    }
    const bool wider_left = panels[kLeftPanel].width > panels[kRightPanel].width;
    const auto panel_of = [&](Place place) {
        const int side = column(place);
        const bool left = side == 1 ? wider_left : side == 0;
        return at_sides ? (left ? (on_left ? kLeftPanel : kRightPanel)
                                : (on_right ? kRightPanel : kLeftPanel))
            : at_top(place) ? (above ? kTopPanel : kBottomPanel)
                            : (below ? kBottomPanel : kTopPanel);
    };
    // Each panel gets a list of its own, with the places of the screen one after another.
    std::array<std::vector<Pill>, kPanels> lists;
    std::array<std::vector<std::size_t>, kPanels> numbers;
    const std::vector<std::size_t> leaders = leaders_of(pills);
    for (int place = 1; place < static_cast<int>(Place::kCount); ++place) {
        bool first = true;
        for (std::size_t i = 0; i < pills.size(); ++i) {
            const bool in_line = in_status_line(pills[i].place) && status_line != nullptr;
            const Place wanted = in_line ? pills[i].place : without_status_line(pills[i].place);
            if (static_cast<int>(wanted) != place) {
                continue;
            }
            Pill pill = pills[i];
            if (pills[leaders[i]].pinned) {
                lists[kPinned].push_back(std::move(pill));
                numbers[kPinned].push_back(i);
                continue;
            }
            const std::size_t panel = in_line ? kLinePanel : panel_of(wanted);
            pill.place = !in_line && at_sides
                ? (at_top(wanted) ? Place::kTopMiddle : Place::kBottomMiddle) : wanted;
            pill.joined = first ? Join::kNo : pill.joined;
            first = false;
            lists[panel].push_back(std::move(pill));
            numbers[panel].push_back(i);
        }
    }
    Placement result;
    std::vector<Area> taken;
    for (std::size_t number = 0; number < kPanels; ++number) {
        const std::size_t panel = (number + kPinned) % kPanels; // the pinned ones first
        Placement part = place_around(canvas, panels[panel], font, lists[panel], smaller,
                                      keep_joined, panel == kLinePanel ? status_line : nullptr,
                                      taken);
        for (const PlacedBox& box : part.boxes) {
            if (panel == kPinned) {
                taken.push_back(box.area);
            }
        }
        result.fits = result.fits && part.fits;
        for (PlacedBox& box : part.boxes) {
            box.leader = numbers[panel][box.leader];
            for (PlacedPill& pill : box.pills) {
                pill.index = numbers[panel][pill.index];
            }
            result.boxes.push_back(std::move(box));
        }
    }
    return result;
}

Theme OverlayLook::colors(Theme theme) const {
    const auto use = [](Color& color, int number) {
        if (number > 0) {
            color = kOverlayColors[std::min(number, kOverlayColorCount) - 1].color;
        }
    };
    use(theme.text, text_color);
    use(theme.second, name_color);
    use(theme.panel, box_color);
    use(theme.main, frame_color);
    return theme;
}

void draw_status_panel(Canvas& canvas, const Theme& theme, const Area& area) {
    canvas.box(area, 0.0f, mix(theme.panel, Color{0, 0, 0}, 0.35f));
    const float line = std::max(area.height * 0.03f, 1.0f);
    canvas.polygon({{area.x, area.y}, {area.x + area.width, area.y},
                    {area.x + area.width, area.y + line}, {area.x, area.y + line}}, theme.main);
}

void draw_box(Canvas& canvas, const Theme& menu_theme, const OverlayLook& look,
              const std::vector<Pill>& pills, const PlacedBox& box, float width, float glow,
              const std::vector<ButtonLights>& lights) {
    const Theme theme = look.colors(menu_theme);
    const BoxStyle style = look.boxes;
    const Font font = box.font;
    const PillShape shape(canvas, font);
    Area area = box.area;
    const int side = column(box.place);
    area.x += (area.width - width) * (side == 0 ? 0.0f : side == 1 ? 0.5f : 1.0f);
    area.width = width;
    const float radius = look.shape == BoxShape::kSquare ? 0.0f
        : look.shape == BoxShape::kPill ? shape.height / 2.0f : shape.height * 0.25f;
    canvas.set_cut_corners(look.shape == BoxShape::kCut);
    if (style != BoxStyle::kNone) {
        const float strength = style == BoxStyle::kClear ? 0.45f : 1.0f;
        if (glow > 0.0f) {
            const float reach = 3.0f * glow;
            canvas.box({area.x - reach, area.y - reach, area.width + 2.0f * reach,
                        area.height + 2.0f * reach},
                       radius + reach, with_opacity(theme.second, 0.35f * glow));
        }
        const Color edge = mix(theme.main, theme.second, glow);
        canvas.box(area, radius,
                   style == BoxStyle::kOpaque ? theme.panel : with_opacity(theme.panel, 0.84f * strength));
        if (look.frame > 0) {
            // A thin frame gets weaker to the right, a thick one is the same all around.
            const float far_side = look.frame <= 2 ? 0.25f : 0.9f;
            canvas.frame(area, radius, static_cast<float>(look.frame) * 0.5f,
                         {with_opacity(edge, 0.9f * strength), with_opacity(edge, far_side * strength)});
        }
    }
    canvas.set_cut_corners(false);
    Theme shadow = theme;
    shadow.main = shadow.second = shadow.text = shadow.dim = Color{0, 0, 0, 190};
    Theme around = shadow;
    around.main = around.second = around.text = around.dim = Color{0, 0, 0};
    static const ButtonLights kNoLights{};
    for (std::size_t i = 0; i < box.pills.size(); ++i) {
        const PlacedPill& placed = box.pills[i];
        const float x = area.x + placed.x;
        const float middle = area.y + placed.middle;
        const ButtonLights& light =
            placed.index < lights.size() ? lights[placed.index] : kNoLights;
        const float reach = static_cast<float>(look.outline) * 0.6f;
        for (int step = 0; look.outline > 0 && step < 8; ++step) {
            const float angle = static_cast<float>(step) * 0.78539816f;
            draw_content(canvas, around, font, shape, pills[placed.index], placed.value,
                         x + reach * std::cos(angle), middle + reach * std::sin(angle), light);
        }
        if (look.outline == 0
            && (style == BoxStyle::kClear || style == BoxStyle::kNone)) { // readable on any picture
            draw_content(canvas, shadow, font, shape, pills[placed.index], placed.value, x + 0.9f,
                         middle + 0.9f, light);
        }
        draw_content(canvas, theme, font, shape, pills[placed.index], placed.value, x, middle,
                     light);
        if (!placed.new_row) {
            canvas.box({x - shape.space - 0.5f, middle - shape.cap * 0.6f, 1.0f,
                        shape.cap * 1.2f}, 0.0f, with_opacity(theme.dim, 0.45f));
        }
    }
}

void OverlayView::draw(Canvas& canvas, const Theme& theme, OverlaySize size,
                       const OverlayLook& look, const std::vector<Pill>& pills, float elapsed,
                       bool motion, const Area* status_line, const Area* game) {
    const Area screen{0.0f, 0.0f, canvas.width(), canvas.height()};
    const Font font = overlay_font(size);
    // What the user joined stays together, if necessary with a little smaller text.
    // After that, too many boxes at one side get smaller still.
    constexpr int kSmallerJoined = 2;
    const auto place = [&](int smaller, bool keep_joined) {
        return game == nullptr
            ? place_pills(canvas, screen, font, pills, smaller, keep_joined, status_line)
            : place_beside(canvas, screen, *game, font, pills, smaller, keep_joined, status_line);
    };
    Placement placement = place(0, true);
    for (int smaller = 1; !placement.fits && smaller <= kSmallerJoined; ++smaller) {
        placement = place(smaller, true);
    }
    for (int smaller = 0; !placement.fits && smaller < static_cast<int>(OverlaySize::kCount);
         ++smaller) {
        placement = place(smaller, false);
    }
    states_.resize(pills.size());
    lights_.resize(pills.size());
    for (std::size_t i = 0; i < pills.size(); ++i) {
        State& state = states_[i];
        const Pill& pill = pills[i];
        if (pill.place == Place::kOff || pill.empty()) {
            state = State{};
            continue;
        }
        if (state.value != pill.value || state.marks != pill.marks) {
            state.glow = pill.glows && motion && state.opacity > 0.0f ? 1.0f : 0.0f;
            state.value = pill.value;
            state.marks = pill.marks;
        }
        state.opacity = motion ? std::min(state.opacity + elapsed * 5.0f, 1.0f) : 1.0f;
        state.glow = std::max(state.glow - elapsed / kGlowSeconds, 0.0f);
        for (std::size_t button = 0; pill.buttons >= 0 && button < kButtonCount; ++button) {
            // On at once, off within a tenth of a second.
            float& light = lights_[i][button];
            const bool pressed = ((pill.buttons >> button) & 1) != 0;
            light = pressed ? 1.0f : motion ? std::max(light - elapsed * 10.0f, 0.0f) : 0.0f;
        }
    }
    bottom_ = 0.0f;
    for (const PlacedBox& box : placement.boxes) {
        State& first = states_[box.pills.front().index];
        first.width = motion && first.width > 0.0f
            ? approach(first.width, box.area.width, elapsed) : box.area.width;
        float glow = 0.0f;
        for (const PlacedPill& pill : box.pills) {
            glow = std::max(glow, states_[pill.index].glow);
        }
        canvas.set_layer(0.0f, 0.0f, first.opacity);
        draw_box(canvas, theme, look, pills, box, first.width, glow, lights_);
        if (game == nullptr && at_bottom(box.place) && !box.pinned) {
            bottom_ = std::max(bottom_, canvas.height() - box.area.y);
        }
    }
    if (status_line != nullptr) { // messages stay above it
        bottom_ = std::max(bottom_, canvas.height() - status_line->y);
    }
    boxes_ = std::move(placement.boxes);
}

int OverlayView::toward(std::size_t pill, int x, int y) const {
    const PlacedBox* const from = box_of(pill);
    int found = -1;
    float least = 0.0f;
    for (const PlacedBox& box : boxes_) {
        if (from == nullptr || &box == from) {
            continue;
        }
        const float across = box.area.x + box.area.width / 2.0f - from->area.x - from->area.width / 2.0f;
        const float down = box.area.y + box.area.height / 2.0f - from->area.y - from->area.height / 2.0f;
        const float ahead = x != 0 ? across * static_cast<float>(x) : down * static_cast<float>(y);
        const float aside = std::fabs(x != 0 ? down : across);
        if (ahead < 1.0f) {
            continue;
        }
        const float distance = ahead + 2.0f * aside;
        if (found < 0 || distance < least) {
            found = static_cast<int>(box.leader);
            least = distance;
        }
    }
    return found;
}

int OverlayView::nearest(std::size_t pill) const {
    const PlacedBox* const from = box_of(pill);
    int found = -1;
    float least = 0.0f;
    for (const PlacedBox& box : boxes_) {
        if (from == nullptr || &box == from) {
            continue;
        }
        const Area& a = from->area;
        const Area& b = box.area;
        const float x = std::max({a.x - b.x - b.width, b.x - a.x - a.width, 0.0f});
        const float y = std::max({a.y - b.y - b.height, b.y - a.y - a.height, 0.0f});
        // Boxes that overlap are told apart by their middles.
        const float middles = std::hypot(a.x + a.width / 2.0f - b.x - b.width / 2.0f,
                                         a.y + a.height / 2.0f - b.y - b.height / 2.0f);
        const float distance = std::hypot(x, y) + middles * 0.01f;
        if (found < 0 || distance < least) {
            found = static_cast<int>(box.leader);
            least = distance;
        }
    }
    return found;
}

const PlacedBox* OverlayView::box_of(std::size_t pill) const {
    for (const PlacedBox& box : boxes_) {
        if (box.leader == pill) {
            return &box;
        }
    }
    return nullptr;
}

void OverlayView::draw_message(Canvas& canvas, const Theme& theme, const std::string& message,
                               float opacity) const {
    const std::vector<Pill> pills{{Place::kBottomMiddle, "", message}};
    const Placement placement = place_pills(
        canvas, {0.0f, 0.0f, canvas.width(), canvas.height() - bottom_}, Font::kBody, pills);
    canvas.set_layer(0.0f, (1.0f - opacity) * 8.0f, opacity);
    for (const PlacedBox& box : placement.boxes) {
        draw_box(canvas, theme, {}, pills, box, box.area.width, 0.0f,
                 {});
    }
}

void BossHealth::update(const Machine& machine) {
    // A boss is always the first enemy.
    const std::uint8_t type = machine.ram[game::kEnemyType];
    const bool there = (machine.ram[game::kEnemyFlags] & 0x80u) != 0u
        && std::any_of(std::begin(game::kFights), std::end(game::kFights),
                       [type](const game::Fight& fight) { return fight.enemy == type; });
    if (!there) {
        *this = {};
        return;
    }
    if (enemy_ != type) {
        *this = {};
        enemy_ = type;
    }
    const std::uint8_t points = machine.ram[game::kEnemyHp];
    if (points != 0u && (points & 0x80u) == 0u) { // it can be hit now
        points_ = points;
        most_ = std::max(most_, points_);
    }
}

const char* BossHealth::name() const {
    for (const game::Fight& fight : game::kFights) {
        if (fight.enemy == enemy_) {
            return fight.name;
        }
    }
    return "";
}

std::string score_text(const Machine& machine) {
    return digits(machine, {kScoreLow + 6u, kScoreLow + 5u, kScoreLow + 4u, kScoreLow + 3u,
                            kScoreLow + 2u, kScoreLow + 1u, kScoreLow});
}

std::string high_score_text(const Machine& machine) {
    const std::uint8_t mode = machine.ram[kGameMode];
    if (mode == kTimeAttackMode) {
        return clock_text(machine, kBestTime);
    }
    if (mode != kNormalMode && mode != kScoreAttackMode) {
        return std::string();
    }
    const std::size_t low = mode == kNormalMode ? kNormalBest : kScoreAttackBest;
    const std::string best =
        digits(machine, {low + 6u, low + 5u, low + 4u, low + 3u, low + 2u, low + 1u, low});
    return std::max(best, score_text(machine)); // as long as each other
}

int lives(const Machine& machine) {
    const int left = machine.ram[kLives];
    return left == 0xFF ? 0 : left; // one below zero when the game is over
}

int energy(const Machine& machine) {
    return std::min(machine.ram[kEnergy] >> 4, kEnergyMax);
}

std::string time_text(const Machine& machine) {
    return clock_text(machine, kTime);
}

int ship_speed(const Machine& machine) {
    const int step = machine.ram[kSpeedStep] & 7;
    return std::min(step, 8 - step); // the table at $E9A3 goes up and down again
}

} // namespace recca::platform
