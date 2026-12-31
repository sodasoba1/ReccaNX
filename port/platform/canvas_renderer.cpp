#include "platform/canvas_renderer.hpp"

#include <algorithm>

namespace recca::platform {

void CanvasRenderer::forget() {
    if (texture_ != nullptr) {
        SDL_DestroyTexture(texture_);
        texture_ = nullptr;
    }
    version_ = -1;
}

void CanvasRenderer::draw(SDL_Renderer* renderer, const Canvas& canvas, std::size_t from,
                          std::size_t to) {
    const UiAtlas& atlas = canvas.atlas();
    const std::vector<Canvas::Vertex>& vertices = canvas.vertices();
    if (from >= to) {
        return;
    }
    if (texture_ == nullptr || width_ != atlas.width() || height_ != atlas.height()) {
        forget();
        texture_ = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC,
                                     atlas.width(), atlas.height());
        if (texture_ == nullptr) {
            return;
        }
        width_ = atlas.width();
        height_ = atlas.height();
        SDL_SetTextureBlendMode(texture_, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(texture_, SDL_ScaleModeLinear);
    }
    const UiAtlas::Lines fresh = atlas.take_new_lines();
    if (version_ != atlas.version()) {
        version_ = atlas.version();
        SDL_UpdateTexture(texture_, nullptr, atlas.rgba().data(), width_ * 4);
    } else if (fresh.first < fresh.end) {
        const int end = std::min(fresh.end, height_);
        const SDL_Rect lines{0, fresh.first, width_, end - fresh.first};
        SDL_UpdateTexture(texture_, &lines,
                          atlas.rgba().data() + static_cast<std::size_t>(fresh.first)
                              * static_cast<std::size_t>(width_) * 4u,
                          width_ * 4);
    }
    static_assert(sizeof(Color) == sizeof(SDL_Color), "drawn without a copy");
    const Canvas::Vertex& first = vertices[from];
    constexpr int kStride = static_cast<int>(sizeof(Canvas::Vertex));
    SDL_RenderGeometryRaw(renderer, texture_, &first.x, kStride,
                          reinterpret_cast<const SDL_Color*>(&first.color), kStride, &first.u,
                          kStride, static_cast<int>(to - from), nullptr, 0, 0);
}

} // namespace recca::platform
