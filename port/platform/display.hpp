#ifndef RECCA_PLATFORM_DISPLAY_HPP
#define RECCA_PLATFORM_DISPLAY_HPP

#include "platform/booklet.hpp"
#include "platform/canvas.hpp"
#include "platform/canvas_renderer.hpp"
#include "platform/logger.hpp"
#include "platform/options.hpp"
#include "platform/screen_look.hpp"
#include "video/image.hpp"

#include <SDL.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace recca::platform {

// SDL window, renderer and textures.  All calls belong on the main thread.
class Display {
public:
    Display() = default;
    ~Display();
    Display(const Display&) = delete;
    Display& operator=(const Display&) = delete;

    bool open(int width, int height, bool fullscreen, bool vsync, Logger& log);

    // A 256x240 RGBA picture on top of the canvas, area in screen pixels.
    struct Inset {
        const std::uint8_t* rgba;
        Area area;
        float opacity;
        // The part of the canvas that covers it starts here
        std::size_t under = static_cast<std::size_t>(-1);
        int first_line = 0;
        int lines = 240;
    };

    // Turn everything for a screen on its side.
    void set_turn(Turn turn) { turn_ = turn; }
    // As the player sees it: upright while the picture is turned.
    void output_size(int& width, int& height) const;

    // Runs at the start of each present().
    void set_before_drawing(std::function<void()> action) { before_drawing_ = std::move(action); }

    // The picture behind the game; an empty one leaves it black.
    void set_background(const recca::Image& image);

    // The lines of the game's 240 that are shown.
    struct Lines {
        int first;
        int count;
    };

    // Draw one RGBA game frame (a whole multiple of 256x240, nullptr for a
    // black screen) and, on top, an optional canvas with an optional inset.
    void present(const std::uint8_t* game, int game_w, int game_h, Lines lines,
                 const Settings& settings, const Canvas* overlay,
                 const Inset* inset = nullptr);
    // The pages of the manual for the next present(), between the canvas and what is on it from
    // a number of vertices on.  Their pictures have to stay until then.
    void set_booklet(std::vector<Booklet::Mesh> meshes, std::size_t under) {
        booklet_ = std::move(meshes);
        booklet_under_ = under;
    }

    // Copy the screen into image while it is being presented the next time.
    void capture_next(recca::Image& image) { capture_ = &image; }

    // True when present() itself blocks at about 60 Hz.
    bool paced_by_vsync() const { return paced_by_vsync_; }
    // How long the last present() waited for the screen to take the picture.
    double hand_over_ms() const { return hand_over_ms_; }

private:
    struct Texture {
        SDL_Texture* handle = nullptr;
        int width = 0;
        int height = 0;
    };

    // What mask_ was calculated for.
    struct MaskFor {
        ScreenLook look;
        int width = 0;
        int height = 0;
        int columns = 0;
        int lines = 0;
    };
    // A corner of the grid that bends the picture; u and v are 0..1.
    struct CurveVertex {
        float x;
        float y;
        SDL_Color color;
        float u;
        float v;
    };

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    Texture game_;
    Texture scaled_;
    CanvasRenderer canvases_;
    Texture blended_;          // the game with weaker flashes
    float shown_brightness_ = 0.0f; // of blended_
    Texture mask_;             // darkens the game like an old screen
    MaskFor mask_for_;
    float mask_gain_ = 1.0f;
    Texture half_;             // the game at a half and a quarter of its size, for glow
    Texture quarter_;
    std::vector<CurveVertex> curve_;
    std::vector<int> curve_order_;
    Texture inset_;
    // The manual: two sizes for each page
    std::array<Texture, 2u * static_cast<std::size_t>(Booklet::kPages)> pages_;
    std::vector<Booklet::Mesh> booklet_;
    std::size_t booklet_under_ = 0;
    Texture background_;
    Texture turned_; // the upright screen before it is turned
    Turn turn_ = Turn::kOff;
    SDL_Texture* target_ = nullptr; // what the frame is drawn to, nullptr for the screen
    bool paced_by_vsync_ = false;
    double hand_over_ms_ = 0.0;
    recca::Image* capture_ = nullptr;
    std::function<void()> before_drawing_;

    bool prepare(Texture& texture, int access, int width, int height);
    void draw_game(const std::uint8_t* game, int game_w, int game_h, Lines lines,
                   const Settings& settings, int out_w, int out_h);
    void draw_turned();
    void draw_inset(const Inset& inset);
    void draw_booklet();
    void forget_pages(bool all);
    void capture();
    void draw_background(int out_w, int out_h);
    void update_mask(const MaskFor& wanted);
    bool shrink(SDL_Texture* from, const SDL_Rect* source, Texture& to, int width, int height);
    void draw_layer(const Texture& texture, const SDL_Rect& source, const SDL_Rect& view,
                    bool curved, SDL_BlendMode mode, float strength);
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_DISPLAY_HPP
