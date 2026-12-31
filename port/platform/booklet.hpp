#ifndef RECCA_PLATFORM_BOOKLET_HPP
#define RECCA_PLATFORM_BOOKLET_HPP

#include "platform/background_writer.hpp"
#include "platform/canvas.hpp"
#include "video/image.hpp"

#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace recca::platform {

// The game's manual as a small book: two pages side by side, and a sheet of paper that turns.
class Booklet {
public:
    static constexpr int kPages = 12;                // with the cover and the back
    static constexpr int kLeaves = kPages / 2;       // a page on each side
    static constexpr float kPageShape = 922.0f / 1400.0f; // width / height

    // A page, or a shadow, as triangles on the screen.  u and v are 0..1 on the page.
    struct Mesh {
        static constexpr int kShadow = -1;
        int page = kShadow;
        const recca::Image* picture = nullptr; // nullptr: paper only, while it loads
        bool small = false; // the picture for small screens
        std::vector<Canvas::Vertex> triangles;
    };

    void open();  // at the cover
    void close(); // frees the pages
    bool is_open() const { return open_; }
    // To the next pages or the last ones.  Several at once are possible.
    void turn(int direction);
    void toggle_zoom();
    bool zoomed() const { return zoomed_; }
    void move(int x, int y); // while it is large
    void advance(float elapsed, bool motion);

    // Which leaves lie at the left: 0 is the closed book, kLeaves its back.
    int target() const { return target_; }
    float position() const { return position_; }
    std::string place() const; // for the footer

    // What is to be drawn, from the bottom to the top.  space is on the screen, in pixels.
    std::vector<Mesh> draw(const Area& space, float opacity);

private:
    struct Page {
        recca::Image large;
        recca::Image small;
        std::atomic<bool> ready{false};
    };

    bool open_ = false;
    int target_ = 0;
    float position_ = 0.0f;
    bool zoomed_ = false;
    float zoom_ = 0.0f; // 0..1
    float look_x_ = 0.0f, look_y_ = 0.0f; // -1..1, what is in the middle while it is large
    float at_x_ = 0.0f, at_y_ = 0.0f;     // on the way there
    std::array<std::shared_ptr<Page>, kPages> pages_;
    BackgroundWriter loader_; // last, so that it finishes before the rest goes

    void load_near();
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_BOOKLET_HPP
