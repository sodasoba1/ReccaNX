#ifndef RECCA_PLATFORM_OVERLAY_HPP
#define RECCA_PLATFORM_OVERLAY_HPP

#include "platform/canvas.hpp"
#include "platform/input.hpp"
#include "platform/theme.hpp"
#include "runtime/machine.hpp"

#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace recca::platform {

// Where a part of the overlay sits on the screen.  The last three are in the panel that
// can cover the game's status line; without it they are like the ones at the bottom.
// Saved by number.
enum class Place {
    kOff, kTopLeft, kTopMiddle, kTopRight, kBottomLeft, kBottomMiddle, kBottomRight,
    kStatusLeft, kStatusMiddle, kStatusRight, kCount
};
constexpr bool in_status_line(Place place) {
    return place >= Place::kStatusLeft && place <= Place::kStatusRight;
}
constexpr Place without_status_line(Place place) {
    return in_status_line(place) ? static_cast<Place>(static_cast<int>(place) - 3) : place;
}

// In one box with the part before it at the same place?
enum class Join { kNo, kBeside, kBelow, kCount };

enum class OverlaySize { kTiny, kSmall, kMedium, kLarge, kHuge, kCount };
enum class BoxStyle { kSolid, kClear, kNone, kOpaque, kCount };
enum class BoxShape { kPill, kRounded, kSquare, kCut, kCount };
// The line around a box.  Most have two colors.  Saved by number.
enum class FrameStyle {
    kFade, kGradient, kDown, kSolid, kDouble, kDashes, kCorners, kNeon, kFlow, kLight, kCount
};
const char* frame_style_name(FrameStyle style);

// How a message comes and goes.  Saved by number.
enum class MessageMotion { kNone, kFade, kSlide, kPop, kBounce, kUnroll, kFlip, kType, kGlitch, kCount };
const char* message_motion_name(MessageMotion motion);
// How long that takes.
float message_motion_seconds(MessageMotion motion, const std::string& text);

constexpr int kFrameMax = 5;   // half layout units
constexpr int kOutlineMax = 3;

// How the boxes and their text look.  A color is 0 for the one of the theme, or one more
// than its number in kOverlayColors.
struct OverlayLook {
    BoxStyle boxes = BoxStyle::kSolid;
    BoxShape shape = BoxShape::kPill;
    int frame = 2;   // thickness, 0..kFrameMax
    int outline = 0; // around the letters, 0..kOutlineMax
    int text_color = 0;
    int name_color = 0;
    int box_color = 0;
    int frame_color = 0; // also of the marks
    int frame_color_2 = 0;
    FrameStyle frame_style = FrameStyle::kFade;

    Theme colors(Theme theme) const;
};

enum class OverlayPart {
    kFps, kMusic, kScore, kHighScore, kLives, kEnergy, kSpeed, kTime, kButtons, kBoss,
    kMessage, // for a moment only, in a box of its own that no other part joins
    kCount
};
constexpr std::size_t kOverlayParts = static_cast<std::size_t>(OverlayPart::kCount);

struct OverlayItem {
    OverlayPart part = OverlayPart::kFps;
    Place place = Place::kOff;
    Join joined = Join::kNo;
    // The user put the box here.  It stays there whatever the others do; x and y are the
    // distance, in layout units, from the edge or middle of the screen that place names.
    // The first part of a box decides for all of it.
    bool pinned = false;
    int x = 0;
    int y = 0;
    int size = 0;        // 0 = like the others, then an OverlaySize plus one
};

// Every part once.  At the same place, the first one is at the top.
class OverlayLayout {
public:
    OverlayLayout();

    const std::array<OverlayItem, kOverlayParts>& items() const { return items_; }
    OverlayItem& item(OverlayPart part);
    const OverlayItem& item(OverlayPart part) const;

    // The part's number, from 1, among those at its place, and how many there are.
    int position(OverlayPart part) const;
    int count_at(Place place) const;
    // The part before this one at the same place, or this one if it is the first.
    OverlayPart before(OverlayPart part) const;
    // The first part of the box that this one is in.
    OverlayPart leader(OverlayPart part) const;
    // Swap with the next one at the same place, or go to the other end.
    void move(OverlayPart part, int direction);

    // Put the whole box of a part into the box of another one, behind all that is there.
    void join(OverlayPart part, OverlayPart to, Join how);
    // The same, or in front of it.  Either way the box stays where the other one is.
    void attach(OverlayPart part, OverlayPart to, Join how, bool in_front);
    // Take the last part out of a box with several.
    void take_out(OverlayPart part);
    // In one box with the part before it, or out of it.
    void set_joined(OverlayPart part, Join how);

    // Another place for a part.  The first one of a box takes the box along; any other
    // one, or a part that is turned off, leaves it.
    void set_place(OverlayPart part, Place place);

    // Put the whole box of a part exactly here on the screen.
    void pin(OverlayPart part, const Area& box, const Area& screen);

    // The last part of the box that this one is in.
    OverlayPart last(OverlayPart part) const;

    // For the settings file: "score3 high_score3+ time1h12v8s2 fps0 ...", with the
    // place, a plus for parts joined beside the one before or a slash below it, where it
    // is pinned and its size.  Unknown words are ignored.
    std::string to_text() const;
    void from_text(const std::string& text);

    // Without the message, which is not a part of the presets.
    bool operator==(const OverlayLayout& other) const;

private:
    // Behind everything that is at this place.
    void move_box(OverlayPart first, Place place);

    std::array<OverlayItem, kOverlayParts> items_;
};

// Ready-made layouts for the menu.
struct NamedLayout {
    const char* name;
    const char* text; // see OverlayLayout::to_text()
};
constexpr NamedLayout kLayouts[] = {
    {"OFF", ""},
    {"CORNERS", "score1 high_score1 time3 music3 speed4 lives4 energy6"},
    {"TOP LINE", "score1 high_score1+ time2 lives3 energy3+ speed3"},
    {"BOTTOM LINE", "speed5 energy5+ lives5+ score5 high_score5+ time5+"},
    {"STATUS LINE", "score7 high_score7/ energy8 time8/ lives9 speed9/"},
    {"EVERYTHING", "score1 high_score1 time1 boss2 fps3 music3 buttons4 speed6 energy6 lives6"},
};
constexpr int kLayoutCount = static_cast<int>(sizeof(kLayouts) / sizeof(kLayouts[0]));

// One part of the overlay: a colored label, a bright value, a dim detail and marks.
// Each can be missing.
struct Pill {
    Place place = Place::kOff;
    std::string label{};
    std::string value{};
    std::string detail{};
    Join joined = Join::kNo;
    int marks = -1;       // marks that are lit, -1 for none
    int mark_count = 4;
    bool arrows = false;  // marks as arrowheads, otherwise slanted bars
    bool glows = false;   // for a moment when the value changes
    bool note = false;    // a music note instead of the label
    float level = -1.0f;  // a bar that is filled this far, 0..1, below 0 for none
    int buttons = -1;     // draw a controller with these buttons pressed, -1 for none
    bool pinned = false;  // like OverlayItem
    float x = 0.0f;
    float y = 0.0f;
    int size = 0;
    float most = 0.0f;    // the most that is seen of the value, in letters, 0 = any
    bool scrolls = false; // a value that is longer moves through its place
    bool message = false;
    int id = -1;          // stays the same when the order changes

    bool empty() const { return value.empty() && marks < 0 && buttons < 0 && level < 0.0f; }
};

Font overlay_font(OverlaySize size);

// A small rounded box with one or more pills, side by side and in rows.
struct PlacedPill {
    std::size_t index = 0; // in the list of pills
    bool new_row = false;  // the first one of a row
    float width = 0.0f;    // of its content
    float x = 0.0f;        // of its content, from the left of the box
    float middle = 0.0f;   // of its row, from the top of the box
    std::string value;     // shortened if there is no room
    float window = 0.0f;   // for one that scrolls: what is seen of it, otherwise 0
    float scrolled = 0.0f;
};
struct PlacedBox {
    Place place = Place::kOff;
    Font font = Font::kOverlaySmall;
    Area area;
    bool pinned = false;
    std::size_t leader = 0; // the pill that starts the box, shown or not
    std::vector<PlacedPill> pills;
};
struct Placement {
    std::vector<PlacedBox> boxes; // of the pills that are on and not empty
    bool fits = true;             // everything is inside the area, and nothing touches
};

// Where the boxes go: along the edges of the area, stacked when they share a place.
// Joined pills get a box of their own when there is no room beside the others.  Pinned
// boxes keep their position and size, and the others make room for them.  font is for the pills
// without a size of their own; all are smaller by some steps.  With keep_joined, joined
// pills share a box as long as the screen is wide enough for it.  In the status line the
// boxes are side by side if there is room; without an area for it, its pills go to the
// bottom.
Placement place_pills(const Canvas& canvas, const Area& area, Font font,
                      const std::vector<Pill>& pills, int smaller = 0, bool keep_joined = false,
                      const Area* status_line = nullptr,
                      const std::vector<Area>& taken = {});

// The same with the boxes next to the game, which covers the area game.  Without enough
// room there it is place_pills().
Placement place_beside(const Canvas& canvas, const Area& area, const Area& game, Font font,
                       const std::vector<Pill>& pills, int smaller = 0, bool keep_joined = false,
                       const Area* status_line = nullptr);

// When the boxes do not fit, all without a pin get smaller by some steps.  After the last one
// the smallest text is not enough either, and joined parts get boxes of their own.  Never the
// other way around: a part that leaves its box must not become larger.
constexpr int kOverlaySteps = static_cast<int>(OverlaySize::kCount) + 1;
Placement place_overlay(const Canvas& canvas, OverlaySize size, const std::vector<Pill>& pills,
                        const Area* status_line, const Area* game, int step);
// The first step, from a given one on, at which they fit.
int fitting_step(const Canvas& canvas, OverlaySize size, const std::vector<Pill>& pills,
                 const Area* status_line, const Area* game, int from = 0);

// The step for all that these parts can show.  samples: something in each of them.  With it the
// boxes keep their size when a boss comes, and are as large in the menu as in the game.
int steady_step(const Canvas& canvas, OverlaySize size, std::vector<Pill> samples,
                const Area* status_line, const Area* game);

// How far each button of the controller has lit up, 0..1.
using ButtonLights = std::array<float, kButtonCount>;

// What covers the game's status line, under the boxes: black like the game around it.
void draw_status_panel(Canvas& canvas, const Area& area);
// While the overlay is changed: what is not the game, and what covers its status line.
void draw_edit_areas(Canvas& canvas, const Theme& theme, const Area& screen, const Area& game,
                     const Area* status_line);

// A message on its way in, at rest or on its way out.
struct Toast {
    float amount = 1.0f; // 0..1, how much of it is there
    bool leaving = false;
    MessageMotion motion = MessageMotion::kNone;
    float age = 0.0f;    // seconds
};

void draw_box(Canvas& canvas, const Theme& theme, const OverlayLook& look,
              const std::vector<Pill>& pills, const PlacedBox& box, float width, float glow,
              const std::vector<ButtonLights>& lights, float time = 0.0f);

// A box as it is on the screen, moved into the middle of another space.  If it does not fit
// there, only the pill with this id, or the first one, as large as in the box.
PlacedBox real_size_box(const Canvas& canvas, const Area& space, const std::vector<Pill>& pills,
                        const PlacedBox& box, int id);

// The next area to one of them in a direction, as a number, or -1.
int area_toward(const std::vector<Area>& areas, std::size_t number, int x, int y);

// Draws the pills, and lets them fade in, change width and glow over time.
class OverlayView {
public:
    // elapsed is in seconds since the last frame.  Pills are told apart by their index,
    // so use the same list of parts in every frame.
    // With game, the boxes stay out of that area if there is room beside it.  step: at least
    // so much smaller, see fitting_step().
    void draw(Canvas& canvas, const Theme& theme, OverlaySize size, const OverlayLook& look,
              const std::vector<Pill>& pills, float elapsed, bool motion,
              const Area* status_line, const Area* game = nullptr, const Toast& toast = {},
              int step = 0);
    // Only the message, over a menu.
    void draw_message(Canvas& canvas, const Theme& theme, OverlaySize size, const OverlayLook& look,
                      const std::vector<Pill>& pills, const Toast& toast);
    // The box that starts with this pill in the last frame, or nullptr.
    const PlacedBox* box_of(std::size_t pill) const;
    // By the id of a pill, also after the order of the parts has changed since then.
    const PlacedBox* box_of_id(int id) const;
    // The box that has this pill anywhere in it.
    const PlacedBox* box_with(int id) const;
    int id_of(std::size_t pill) const { return pill < ids_.size() ? ids_[pill] : -1; }
    const std::vector<PlacedBox>& boxes() const { return boxes_; }
    // The next box in a direction, as the number of its first pill, or -1.
    int toward(std::size_t pill, int x, int y) const;

private:
    struct State {
        std::string value;
        int marks = -1;
        float opacity = 0.0f;
        float width = 0.0f;
        float glow = 0.0f; // 1 right after a change, then down to 0
        float scroll = 0.0f; // seconds
    };
    std::vector<State> states_;
    std::vector<int> ids_; // of the pills that were drawn
    std::vector<PlacedBox> boxes_;
    std::vector<ButtonLights> lights_;
    float time_ = 0.0f; // for frames that move

    void keep_states(const std::vector<Pill>& pills);
    void draw_message_around(Canvas& canvas, const Theme& theme, OverlaySize size,
                             const OverlayLook& look, const std::vector<Pill>& pills,
                             const Toast& toast, const std::vector<Area>& taken);
};

// The parts that are shown keep the size that their text has now, as if it had been chosen.
void keep_sizes(OverlayLayout& layout, const OverlayView& view, OverlaySize usual);

// What is left of a boss.  The game counts in the boss's own hit points; while it hides or
// cannot be hit, the last known number stays.
class BossHealth {
public:
    void update(const Machine& machine); // once per frame
    bool fighting() const { return enemy_ >= 0; }
    const char* name() const;
    int points() const { return points_; }
    float level() const { return most_ > 0 ? static_cast<float>(points_) / static_cast<float>(most_) : 1.0f; }

private:
    int enemy_ = -1; // its number in the game
    int points_ = 0;
    int most_ = 0;
};

// The score as the status line shows it, or an empty string before the first game.
std::string score_text(const Machine& machine);
// The best score of the current mode, or this one once it is better.  In Time Attack
// the best time.  Empty where the status line has none.
std::string high_score_text(const Machine& machine);
// Ships left besides the current one.
int lives(const Machine& machine);
// What is left of the energy, 0 to kEnergyMax.
constexpr int kEnergyMax = 8;
int energy(const Machine& machine);
// The status line's clock, or an empty string.
std::string time_text(const Machine& machine);
// The speed that SELECT changes: the number of marks in the status line, 0 to 4.
int ship_speed(const Machine& machine);

} // namespace recca::platform

#endif // RECCA_PLATFORM_OVERLAY_HPP
