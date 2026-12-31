#ifndef RECCA_PLATFORM_CANVAS_HPP
#define RECCA_PLATFORM_CANVAS_HPP

#include "platform/ui_atlas.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace recca::platform {

struct Color {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    std::uint8_t a = 255;
};

Color with_opacity(Color color, float opacity); // 0..1 of what it has
Color mix(Color from, Color to, float amount);

// value on its way to target, most of it within a tenth of a second.
float approach(float value, float target, float seconds);

struct Area {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

struct Point {
    float x;
    float y;
};

// A color, or a change from one to another across the shape.
struct Paint {
    Color from;
    Color to;
    bool downward = false; // otherwise left to right

    Paint(Color color) : from(color), to(color) {} // NOLINT: a plain color is a paint
    Paint(Color start, Color end, bool down = false) : from(start), to(end), downward(down) {}
};

// Collects the triangles of the menus and the overlay for one frame.  Positions are in
// layout units: a 16:9 screen is 640x360 of them at any resolution.  The display draws
// all triangles at once, with the atlas as their texture.
class Canvas {
public:
    static constexpr float kLayoutWidth = 640.0f;
    static constexpr float kLayoutHeight = 360.0f;

    struct Vertex {
        float x, y; // screen pixels
        Color color;
        float u, v;
    };

    // The overlay's font, a number in kFaceNames, from the next begin().
    void set_overlay_face(int face) { overlay_face_ = face; }
    // See UiAtlas.
    void set_more_fonts(std::function<std::vector<FontFile>()> find) {
        atlas_.set_more_fonts(std::move(find));
    }
    // Start a frame for a screen of this many pixels.
    void begin(int screen_width, int screen_height);
    // The whole screen in layout units.
    float width() const { return width_; }
    float height() const { return height_; }

    // Move and fade everything that is drawn from now on.
    void set_layer(float x, float y, float opacity);
    // The same with the 640x360 layout in the middle of the screen.
    void set_centered_layer(float x, float y, float opacity);

    // Boxes and frames from now on: corners that are cut off instead of round.
    void set_cut_corners(bool cut) { corner_steps_ = cut ? 1 : kRoundSteps; }

    // Any convex outline, with smooth edges.
    void polygon(const std::vector<Point>& points, const Paint& paint);
    void box(const Area& area, float radius, const Paint& paint);
    void frame(const Area& area, float radius, float thickness, const Paint& paint);
    // A frame with a color for every place: along goes once around, 0..1, and x and y are the
    // distance from the left and the top.  step is the distance between two such places.
    using FrameColor = std::function<Color(float along, float x, float y)>;
    void frame(const Area& area, float radius, float thickness, float step, const FrameColor& color);
    void line(Point from, Point to, float thickness, Color color);
    // Slanted lines all over an area.
    void stripes(const Area& area, float distance, float thickness, Color color);
    // Text and logos from now on only between these two, until end_clip().
    void begin_clip(float left, float right);
    void end_clip();
    // Make all that was drawn since then larger or smaller around a point of the layer.  Take
    // mark() before.
    std::size_t mark() const { return vertices_.size(); }
    void stretch(std::size_t since, Point center, float across, float down);
    // The same for a picture of the whole layer: make it fit into an area.
    void shrink(std::size_t since, const Area& into);
    // Capital letters are centered on middle_y.  Returns the end of the text.
    float text(float x, float middle_y, Font font, const std::string& value, Color color);
    void text_right(float right, float middle_y, Font font, const std::string& value, Color color);
    float text_width(Font font, const std::string& value) const;
    // Shorten text to a width with an ellipsis at the start or the end.
    std::string fit(Font font, const std::string& value, float max_width, bool keep_end) const;
    void logo(float x, float y, float height, Color shape, Color outline);
    float logo_width(float height) const;

    // Where an area of the current layer is on the screen, in pixels.
    Area to_screen(const Area& area) const;
    float opacity() const { return opacity_; }

    const UiAtlas& atlas() const { return atlas_; }
    const std::vector<Vertex>& vertices() const { return vertices_; } // three for a triangle

private:
    UiAtlas atlas_;
    float width_ = kLayoutWidth;
    float height_ = kLayoutHeight;
    float offset_x_ = 0.0f;
    float offset_y_ = 0.0f;
    float opacity_ = 1.0f;
    int overlay_face_ = 0;
    static constexpr int kRoundSteps = 6; // for a quarter circle
    int corner_steps_ = kRoundSteps;
    std::vector<Vertex> vertices_;
    bool clips_ = false;
    float clip_left_ = 0.0f; // pixels
    float clip_right_ = 0.0f;

    // The points are in pixels, on the shape's edge.
    void fill_outline(const std::vector<Point>& outline, const Paint& paint);
    std::vector<Point> rounded(const Area& area, float radius) const;
    void picture(float x, float y, float w, float h, const TextureArea& area, Color color);
    Color faded(Color color) const { return with_opacity(color, opacity_); }
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_CANVAS_HPP
