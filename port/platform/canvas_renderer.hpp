#ifndef RECCA_PLATFORM_CANVAS_RENDERER_HPP
#define RECCA_PLATFORM_CANVAS_RENDERER_HPP

#include "platform/canvas.hpp"

#include <SDL.h>

#include <cstddef>

namespace recca::platform {

// Puts a canvas on the screen.  Keeps the atlas in a texture.
class CanvasRenderer {
public:
    CanvasRenderer() = default;
    ~CanvasRenderer() { forget(); }
    CanvasRenderer(const CanvasRenderer&) = delete;
    CanvasRenderer& operator=(const CanvasRenderer&) = delete;

    void draw(SDL_Renderer* renderer, const Canvas& canvas) {
        draw(renderer, canvas, 0u, canvas.vertices().size());
    }
    // Only the vertices from one to another.
    void draw(SDL_Renderer* renderer, const Canvas& canvas, std::size_t from, std::size_t to);
    // Call before the renderer goes away.
    void forget();

private:
    SDL_Texture* texture_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    int version_ = -1;
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_CANVAS_RENDERER_HPP
