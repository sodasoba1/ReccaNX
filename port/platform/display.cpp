#include "platform/display.hpp"

#include "platform/viewport.hpp"
#include "video/ppu.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace recca::platform {
namespace {

constexpr int kScreenW = static_cast<int>(recca::kScreenWidth);
constexpr int kScreenH = static_cast<int>(recca::kScreenHeight);

SDL_Rect to_rect(const Viewport& view) {
    return SDL_Rect{view.x, view.y, view.width, view.height};
}

// The mean brightness of a picture (0-255) from every 16th pixel.
float mean_brightness(const std::uint8_t* pixels, int width, int height) {
    constexpr int kStep = 4;
    std::uint64_t sum = 0;
    std::uint64_t count = 0;
    for (int y = 0; y < height; y += kStep) {
        const std::uint8_t* line = pixels + static_cast<std::size_t>(y) * width * 4;
        for (int x = 0; x < width; x += kStep) {
            sum += line[x * 4] + 2u * line[x * 4 + 1] + line[x * 4 + 2];
            ++count;
        }
    }
    return static_cast<float>(sum) / static_cast<float>(count * 4);
}

} // namespace

Display::~Display() {
    for (const Texture& texture : {game_, blended_, scaled_, mask_, half_, quarter_, inset_, background_,
                                   turned_}) {
        if (texture.handle != nullptr) {
            SDL_DestroyTexture(texture.handle);
        }
    }
    forget_pages(true);
    canvases_.forget();
    if (renderer_ != nullptr) {
        SDL_DestroyRenderer(renderer_);
    }
    if (window_ != nullptr) {
        SDL_DestroyWindow(window_);
    }
}

bool Display::open(int width, int height, bool fullscreen, bool vsync, Logger& log) {
    log.info("startup: window");
    Uint32 window_flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    if (fullscreen) {
        window_flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    }
    window_ = SDL_CreateWindow("Recca", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                               width, height, window_flags);
    if (window_ == nullptr) {
        log.error("SDL_CreateWindow failed: %s", SDL_GetError());
        return false;
    }

    log.info("startup: renderer");
    const Uint32 flags = vsync ? static_cast<Uint32>(SDL_RENDERER_PRESENTVSYNC) : 0u;
    renderer_ = SDL_CreateRenderer(window_, -1,
                                   static_cast<Uint32>(SDL_RENDERER_ACCELERATED) | flags);
    if (renderer_ == nullptr) {
        renderer_ = SDL_CreateRenderer(window_, -1, flags);
    }
    if (renderer_ == nullptr) {
        log.error("SDL_CreateRenderer failed: %s", SDL_GetError());
        return false;
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    SDL_RendererInfo info{};
    SDL_DisplayMode mode{};
    const bool has_info = SDL_GetRendererInfo(renderer_, &info) == 0;
    const bool has_mode = SDL_GetCurrentDisplayMode(0, &mode) == 0;
    paced_by_vsync_ = vsync && has_info && has_mode
        && (info.flags & static_cast<Uint32>(SDL_RENDERER_PRESENTVSYNC)) != 0u
        && mode.refresh_rate >= 59 && mode.refresh_rate <= 61;
    int out_w = 0;
    int out_h = 0;
    SDL_GetRendererOutputSize(renderer_, &out_w, &out_h);
    log.info("window: output=%dx%d refresh=%d fullscreen=%d renderer=%s vsync_paced=%d",
             out_w, out_h, mode.refresh_rate, fullscreen ? 1 : 0,
             has_info ? info.name : "unknown", paced_by_vsync_ ? 1 : 0);
    return true;
}

bool Display::prepare(Texture& texture, int access, int width, int height) {
    if (texture.handle != nullptr && texture.width == width && texture.height == height) {
        return true;
    }
    if (texture.handle != nullptr) {
        SDL_DestroyTexture(texture.handle);
    }
    texture.handle = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, access,
                                       width, height);
    texture.width = width;
    texture.height = height;
    return texture.handle != nullptr;
}

void Display::output_size(int& width, int& height) const {
    SDL_GetRendererOutputSize(renderer_, &width, &height);
    if (turn_ != Turn::kOff) {
        std::swap(width, height);
    }
}

void Display::set_background(const recca::Image& image) {
    if (background_.handle != nullptr) {
        SDL_DestroyTexture(background_.handle);
        background_ = {};
    }
    if (!image.empty()
        && prepare(background_, SDL_TEXTUREACCESS_STATIC, image.width, image.height)) {
        SDL_SetTextureScaleMode(background_.handle, SDL_ScaleModeLinear);
        SDL_UpdateTexture(background_.handle, nullptr, image.rgba.data(), image.width * 4);
    }
}

// Fill the screen without changing the picture's shape: what does not fit is cut off
// evenly at both sides.
void Display::draw_background(int out_w, int out_h) {
    const double scale = std::max(static_cast<double>(out_w) / background_.width,
                                  static_cast<double>(out_h) / background_.height);
    const int width = std::min(background_.width, static_cast<int>(out_w / scale + 0.5));
    const int height = std::min(background_.height, static_cast<int>(out_h / scale + 0.5));
    const SDL_Rect source{(background_.width - width) / 2, (background_.height - height) / 2,
                          std::max(width, 1), std::max(height, 1)};
    SDL_RenderCopy(renderer_, background_.handle, &source, nullptr);
}

// Calculated again when a setting or the size of the picture changes, as it does when
// the console is docked.
void Display::update_mask(const MaskFor& wanted) {
    if (wanted.look == mask_for_.look && wanted.width == mask_for_.width
        && wanted.height == mask_for_.height && wanted.columns == mask_for_.columns
        && wanted.lines == mask_for_.lines) {
        return;
    }
    mask_for_ = wanted;
    const recca::Image mask = make_screen_mask(wanted.look, wanted.width, wanted.height,
                                               wanted.columns, wanted.lines);
    mask_gain_ = mask_gain(mask);
    if (mask.empty()) {
        if (mask_.handle != nullptr) {
            SDL_DestroyTexture(mask_.handle);
        }
        mask_ = {};
    } else if (prepare(mask_, SDL_TEXTUREACCESS_STATIC, mask.width, mask.height)) {
        SDL_UpdateTexture(mask_.handle, nullptr, mask.rgba.data(), mask.width * 4);
        SDL_SetTextureScaleMode(mask_.handle, SDL_ScaleModeNearest);
        SDL_SetTextureBlendMode(mask_.handle, SDL_BLENDMODE_MOD);
    }
}

bool Display::shrink(SDL_Texture* from, const SDL_Rect* source, Texture& to, int width,
                     int height) {
    if (!prepare(to, SDL_TEXTUREACCESS_TARGET, width, height)
        || SDL_SetRenderTarget(renderer_, to.handle) != 0) {
        return false;
    }
    SDL_SetTextureScaleMode(from, SDL_ScaleModeLinear);
    SDL_SetTextureBlendMode(from, SDL_BLENDMODE_NONE);
    SDL_RenderCopy(renderer_, from, source, nullptr);
    SDL_SetRenderTarget(renderer_, target_);
    SDL_SetTextureScaleMode(to.handle, SDL_ScaleModeLinear);
    return true;
}

// Draw a part of a texture over the whole view.
void Display::draw_layer(const Texture& texture, const SDL_Rect& source, const SDL_Rect& view,
                         bool curved, SDL_BlendMode mode, float strength) {
    const Uint8 alpha = static_cast<Uint8>(std::clamp(strength, 0.0f, 1.0f) * 255.0f + 0.5f);
    SDL_SetTextureBlendMode(texture.handle, mode);
    if (!curved) {
        SDL_SetTextureAlphaMod(texture.handle, alpha);
        SDL_RenderCopy(renderer_, texture.handle, &source, &view);
        SDL_SetTextureAlphaMod(texture.handle, 255);
        return;
    }
    constexpr int kAcross = 32;
    constexpr int kDown = 24;
    curve_.clear();
    for (int row = 0; row <= kDown; ++row) {
        for (int column = 0; column <= kAcross; ++column) {
            const float x = static_cast<float>(column) / kAcross;
            const float y = static_cast<float>(row) / kDown;
            const CurvePoint from = curve_source(x * 2.0f - 1.0f, y * 2.0f - 1.0f);
            const float across = std::clamp((from.x + 1.0f) / 2.0f, 0.0f, 1.0f);
            const float down = std::clamp((from.y + 1.0f) / 2.0f, 0.0f, 1.0f);
            curve_.push_back({
                static_cast<float>(view.x) + x * static_cast<float>(view.w),
                static_cast<float>(view.y) + y * static_cast<float>(view.h),
                SDL_Color{255, 255, 255, alpha},
                (static_cast<float>(source.x) + across * static_cast<float>(source.w))
                    / static_cast<float>(texture.width),
                (static_cast<float>(source.y) + down * static_cast<float>(source.h))
                    / static_cast<float>(texture.height)});
        }
    }
    if (curve_order_.empty()) {
        for (int row = 0; row < kDown; ++row) {
            for (int column = 0; column < kAcross; ++column) {
                const int corner = row * (kAcross + 1) + column;
                const int below = corner + kAcross + 1;
                curve_order_.insert(curve_order_.end(), {corner, corner + 1, below,
                                                         corner + 1, below + 1, below});
            }
        }
    }
    SDL_RenderGeometry(renderer_, texture.handle,
                       reinterpret_cast<const SDL_Vertex*>(curve_.data()),
                       static_cast<int>(curve_.size()), curve_order_.data(),
                       static_cast<int>(curve_order_.size()));
}

void Display::draw_game(const std::uint8_t* game, int game_w, int game_h, Lines lines,
                        const Settings& settings, int out_w, int out_h) {
    if (!prepare(game_, SDL_TEXTUREACCESS_STREAMING, game_w, game_h)) {
        return;
    }
    SDL_UpdateTexture(game_.handle, nullptr, game, game_w * 4);
    const Texture* fresh = &game_;
    if (settings.reduce_flashing) {
        const bool first = blended_.width != game_w || blended_.height != game_h;
        if (prepare(blended_, SDL_TEXTUREACCESS_TARGET, game_w, game_h)
            && SDL_SetRenderTarget(renderer_, blended_.handle) == 0) {
            // Only a jump in brightness is softened, so that movement stays sharp.
            constexpr float kJump = 10.0f;
            constexpr Uint8 kShare = 64; // a quarter
            const float brightness = mean_brightness(game, game_w, game_h);
            const bool flash = !first && std::fabs(brightness - shown_brightness_) > kJump;
            shown_brightness_ = flash
                ? shown_brightness_ + (brightness - shown_brightness_) * kShare / 255.0f
                : brightness;
            SDL_SetTextureScaleMode(game_.handle, SDL_ScaleModeNearest);
            SDL_SetTextureBlendMode(game_.handle, SDL_BLENDMODE_BLEND);
            SDL_SetTextureAlphaMod(game_.handle, flash ? kShare : Uint8{255});
            SDL_RenderCopy(renderer_, game_.handle, nullptr, nullptr);
            SDL_SetTextureAlphaMod(game_.handle, 255);
            SDL_SetRenderTarget(renderer_, target_);
            fresh = &blended_;
        }
    }
    const int detail = std::max(1, game_h / kScreenH); // above 1 with more detailed graphics
    const SDL_Rect source{0, lines.first * detail, game_w, lines.count * detail};
    const SDL_Rect view = to_rect(compute_viewport(out_w, out_h, kScreenW, lines.count,
                                                   settings.scaling, settings.aspect,
                                                   settings.picture_side, settings.picture_size));
    const ScreenLook& look = settings.look;
    update_mask({look, view.w, view.h, kScreenW, lines.count});
    const bool curved = look.curved && mask_.handle != nullptr;

    // SHARP: enlarge by a whole number first, so that the smooth step to the
    // final size only touches the pixel borders.  Pixels of different sizes would show
    // in a curved picture and in smoothed tiles, so these never use NEAREST.
    const bool even = view.w % source.w == 0 && view.h % source.h == 0;
    const bool sharp = settings.filter == Filter::kSharp
        || (settings.filter == Filter::kNearest
            && (curved || (settings.smoothed_tiles && !even)));
    const int enlarge = std::max(1, view.h / source.h);
    const Texture* picture = fresh;
    SDL_Rect part = source;
    if (sharp && enlarge > 1
        && prepare(scaled_, SDL_TEXTUREACCESS_TARGET, source.w * enlarge,
                   source.h * enlarge)
        && SDL_SetRenderTarget(renderer_, scaled_.handle) == 0) {
        SDL_SetTextureScaleMode(fresh->handle, SDL_ScaleModeNearest);
        SDL_SetTextureBlendMode(fresh->handle, SDL_BLENDMODE_NONE);
        SDL_RenderCopy(renderer_, fresh->handle, &source, nullptr);
        SDL_SetRenderTarget(renderer_, target_);
        SDL_SetTextureScaleMode(scaled_.handle, SDL_ScaleModeLinear);
        picture = &scaled_;
        part = SDL_Rect{0, 0, scaled_.width, scaled_.height};
    } else {
        SDL_SetTextureScaleMode(fresh->handle,
                                settings.filter == Filter::kNearest && !sharp
                                    ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
    }
    draw_layer(*picture, part, view, curved, SDL_BLENDMODE_NONE, 1.0f);
    if (mask_.handle != nullptr && mask_gain_ > 1.0f) {
        draw_layer(*picture, part, view, curved, SDL_BLENDMODE_ADD, mask_gain_ - 1.0f);
    }
    if (look.glow > 0 && shrink(fresh->handle, &source, half_, kScreenW / 2, lines.count / 2)
        && shrink(half_.handle, nullptr, quarter_, kScreenW / 4, lines.count / 4)) {
        constexpr float kGlowStep = 0.07f;
        const float strength = kGlowStep * static_cast<float>(look.glow);
        for (const Texture& blurred : {half_, quarter_}) {
            draw_layer(blurred, {0, 0, blurred.width, blurred.height}, view, curved,
                       SDL_BLENDMODE_ADD, strength);
        }
    }
    if (mask_.handle != nullptr) {
        SDL_RenderCopy(renderer_, mask_.handle, nullptr, &view);
    }
}

void Display::draw_turned() {
    target_ = nullptr;
    SDL_SetRenderTarget(renderer_, nullptr);
    // A quarter turn around the middle of the screen.
    const SDL_Rect area{(turned_.height - turned_.width) / 2,
                        (turned_.width - turned_.height) / 2, turned_.width, turned_.height};
    SDL_SetTextureBlendMode(turned_.handle, SDL_BLENDMODE_NONE);
    SDL_SetTextureScaleMode(turned_.handle, SDL_ScaleModeNearest);
    SDL_RenderCopyEx(renderer_, turned_.handle, nullptr, &area,
                     turn_ == Turn::kLeft ? -90.0 : 90.0, nullptr, SDL_FLIP_NONE);
}

void Display::draw_inset(const Inset& inset) {
    if (!prepare(inset_, SDL_TEXTUREACCESS_STREAMING, kScreenW, kScreenH)) {
        return;
    }
    const SDL_FRect target{inset.area.x, inset.area.y, inset.area.width, inset.area.height};
    SDL_SetTextureScaleMode(inset_.handle, SDL_ScaleModeLinear);
    SDL_SetTextureBlendMode(inset_.handle, SDL_BLENDMODE_BLEND);
    SDL_SetTextureAlphaMod(inset_.handle, static_cast<Uint8>(inset.opacity * 255.0f));
    SDL_UpdateTexture(inset_.handle, nullptr, inset.rgba, kScreenW * 4);
    const SDL_Rect source{0, inset.first_line, kScreenW, inset.lines};
    SDL_RenderCopyF(renderer_, inset_.handle, &source, &target);
}

// A page that is not seen any more makes room for the others.
void Display::forget_pages(bool all) {
    for (std::size_t i = 0; i < pages_.size(); ++i) {
        const bool used = !all && std::any_of(booklet_.begin(), booklet_.end(),
                                              [i](const Booklet::Mesh& mesh) {
            return mesh.page >= 0 && static_cast<std::size_t>(mesh.page) == i / 2u
                && mesh.small == (i % 2u != 0u);
        });
        if (!used && pages_[i].handle != nullptr) {
            SDL_DestroyTexture(pages_[i].handle);
            pages_[i] = {};
        }
    }
}

void Display::draw_booklet() {
    forget_pages(false);
    for (const Booklet::Mesh& mesh : booklet_) {
        SDL_Texture* texture = nullptr;
        if (mesh.picture != nullptr) {
            Texture& page = pages_[static_cast<std::size_t>(mesh.page) * 2u + (mesh.small ? 1u : 0u)];
            const recca::Image& picture = *mesh.picture;
            const bool is_new = page.handle == nullptr;
            if (prepare(page, SDL_TEXTUREACCESS_STATIC, picture.width, picture.height) && is_new) {
                SDL_UpdateTexture(page.handle, nullptr, picture.rgba.data(), picture.width * 4);
                SDL_SetTextureScaleMode(page.handle, SDL_ScaleModeLinear);
                SDL_SetTextureBlendMode(page.handle, SDL_BLENDMODE_BLEND);
            }
            texture = page.handle;
        }
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        const Canvas::Vertex& first = mesh.triangles.front();
        constexpr int kStride = static_cast<int>(sizeof(Canvas::Vertex));
        SDL_RenderGeometryRaw(renderer_, texture, &first.x, kStride,
                              reinterpret_cast<const SDL_Color*>(&first.color), kStride, &first.u,
                              kStride, static_cast<int>(mesh.triangles.size()), nullptr, 0, 0);
    }
}

void Display::capture() {
    int out_w = 0;
    int out_h = 0;
    SDL_GetRendererOutputSize(renderer_, &out_w, &out_h);
    capture_->width = out_w;
    capture_->height = out_h;
    capture_->rgba.assign(static_cast<std::size_t>(out_w) * static_cast<std::size_t>(out_h) * 4u,
                          0u);
    if (SDL_RenderReadPixels(renderer_, nullptr, SDL_PIXELFORMAT_RGBA32, capture_->rgba.data(),
                             out_w * 4) != 0) {
        *capture_ = {};
    }
    capture_ = nullptr;
}

void Display::present(const std::uint8_t* game, int game_w, int game_h, Lines lines,
                      const Settings& settings, const Canvas* overlay,
                      const Inset* inset) {
    if (before_drawing_) {
        before_drawing_();
    }
    int out_w = 0;
    int out_h = 0;
    output_size(out_w, out_h);
    target_ = nullptr;
    if (turn_ != Turn::kOff && prepare(turned_, SDL_TEXTUREACCESS_TARGET, out_w, out_h)
        && SDL_SetRenderTarget(renderer_, turned_.handle) == 0) {
        target_ = turned_.handle;
    }
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    if (game != nullptr) {
        if (background_.handle != nullptr) {
            draw_background(out_w, out_h);
        }
        draw_game(game, game_w, game_h, lines, settings, out_w, out_h);
    }
    if (overlay != nullptr) {
        const std::size_t end = overlay->vertices().size();
        const std::size_t under = !booklet_.empty() ? std::min(booklet_under_, end)
            : inset == nullptr ? end : std::min(inset->under, end);
        canvases_.draw(renderer_, *overlay, 0u, under);
        if (!booklet_.empty()) {
            draw_booklet();
        } else if (inset != nullptr) {
            draw_inset(*inset);
        }
        canvases_.draw(renderer_, *overlay, under, end);
    }
    if (booklet_.empty()) {
        forget_pages(true);
    }
    booklet_.clear(); // its pictures can go away now
    if (target_ != nullptr) {
        draw_turned();
    }
    if (capture_ != nullptr) {
        capture();
    }
    const Uint64 start = SDL_GetPerformanceCounter();
    SDL_RenderPresent(renderer_);
    hand_over_ms_ = static_cast<double>(SDL_GetPerformanceCounter() - start) * 1000.0
        / static_cast<double>(SDL_GetPerformanceFrequency());
}

} // namespace recca::platform
