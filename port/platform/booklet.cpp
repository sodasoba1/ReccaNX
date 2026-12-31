#include "platform/booklet.hpp"

#include "platform/manual_pages.hpp"
#include "video/picture_file.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

namespace recca::platform {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kLarger = 2.0f; // with zoom

// Half the size, so that letters stay clean on a small screen.
recca::Image halved(const recca::Image& from) {
    recca::Image half(from.width / 2, from.height / 2);
    for (int y = 0; y < half.height; ++y) {
        for (int x = 0; x < half.width; ++x) {
            const std::uint8_t* const above = from.pixel(2 * x, 2 * y);
            const std::uint8_t* const below = from.pixel(2 * x, 2 * y + 1);
            for (int part = 0; part < 4; ++part) {
                half.pixel(x, y)[part] = static_cast<std::uint8_t>(
                    (above[part] + above[part + 4] + below[part] + below[part + 4] + 2) / 4);
            }
        }
    }
    return half;
}

float smooth(float value) {
    return value * value * (3.0f - 2.0f * value);
}

// How far the book is moved, in pages: closed, its cover or its back is in the middle.
float moved(int leaf) {
    return leaf == 0 ? -0.5f : leaf == Booklet::kLeaves ? 0.5f : 0.0f;
}

Color grey(float light, float opacity) {
    const auto value = static_cast<std::uint8_t>(std::clamp(light, 0.0f, 1.0f) * 255.0f);
    return {value, value, value, static_cast<std::uint8_t>(std::clamp(opacity, 0.0f, 1.0f) * 255.0f)};
}

using Vertex = Canvas::Vertex;

void add_quad(std::vector<Vertex>& to, const Vertex& a, const Vertex& b, const Vertex& c,
              const Vertex& d) {
    to.insert(to.end(), {a, b, c, a, c, d});
}

} // namespace

void Booklet::open() {
    open_ = true;
    target_ = 0;
    position_ = 0.0f;
    zoomed_ = false;
    zoom_ = look_x_ = look_y_ = at_x_ = at_y_ = 0.0f;
    load_near();
}

void Booklet::close() {
    open_ = false;
    for (std::shared_ptr<Page>& page : pages_) {
        page = nullptr;
    }
}

void Booklet::turn(int direction) {
    target_ = std::clamp(target_ + direction, 0, kLeaves);
    load_near();
}

void Booklet::toggle_zoom() {
    zoomed_ = !zoomed_;
    // At first the top of the page that is read first.
    look_x_ = target_ == 0 || target_ == kLeaves ? 0.0f : -1.0f;
    look_y_ = -1.0f;
    if (zoom_ == 0.0f) {
        at_x_ = look_x_;
        at_y_ = look_y_;
    }
}

void Booklet::move(int x, int y) {
    constexpr float kStep = 0.4f;
    look_x_ = std::clamp(look_x_ + kStep * static_cast<float>(x), -1.0f, 1.0f);
    look_y_ = std::clamp(look_y_ + kStep * static_cast<float>(y), -1.0f, 1.0f);
}

void Booklet::advance(float elapsed, bool motion) {
    if (!open_) {
        return;
    }
    const float target = static_cast<float>(target_);
    const float zoom = zoomed_ ? 1.0f : 0.0f;
    if (!motion) {
        position_ = target;
        zoom_ = zoom;
        at_x_ = look_x_;
        at_y_ = look_y_;
        return;
    }
    // One turn takes about half a second, and several go faster.
    const float distance = target - position_;
    const float step = elapsed * std::max(2.1f, 2.6f * std::fabs(distance));
    position_ = std::fabs(distance) <= step ? target : position_ + std::copysign(step, distance);
    zoom_ = zoom_ < zoom ? std::min(zoom_ + elapsed * 5.0f, 1.0f) : std::max(zoom_ - elapsed * 5.0f, zoom);
    const float follow = 1.0f - std::exp(-elapsed * 14.0f);
    at_x_ += (look_x_ - at_x_) * follow;
    at_y_ += (look_y_ - at_y_) * follow;
}

std::string Booklet::place() const {
    return target_ == 0 ? "COVER" : target_ == kLeaves ? "BACK"
        : std::to_string(target_) + " OF " + std::to_string(kLeaves - 1);
}

// The open pages, those that are being turned, and the next ones on both sides.
void Booklet::load_near() {
    const int now = static_cast<int>(position_);
    const int first = std::max(2 * std::min(now, target_) - 3, 0);
    const int last = std::min(2 * std::max(now, target_) + 2, kPages - 1);
    const auto load = [&](int number) {
        std::shared_ptr<Page>& page = pages_[static_cast<std::size_t>(number)];
        if (page != nullptr) {
            return;
        }
        page = std::make_shared<Page>();
        loader_.post([page, number] {
            if (page.use_count() < 2) {
                return; // nobody wants it any more
            }
            const ManualPage& file = manual_page(number);
            if (recca::load_picture(file.data, file.size, page->large)) {
                page->small = halved(page->large);
                page->ready = true;
            }
        });
    };
    for (int number = 0; number < kPages; ++number) {
        if (number < first || number > last) {
            pages_[static_cast<std::size_t>(number)] = nullptr;
        }
    }
    for (int number = 2 * target_ - 1; number <= 2 * target_; ++number) { // these first
        if (number >= 0 && number < kPages) {
            load(number);
        }
    }
    for (int number = first; number <= last; ++number) {
        load(number);
    }
}

std::vector<Booklet::Mesh> Booklet::draw(const Area& space, float opacity) {
    std::vector<Mesh> result;
    const int leaf = std::min(static_cast<int>(position_), kLeaves - 1);
    const float part = smooth(std::clamp(position_ - static_cast<float>(leaf), 0.0f, 1.0f));
    const float size = 1.0f + (kLarger - 1.0f) * smooth(zoom_);
    // Two pages fit, and what the turning one needs above and below.
    const float height = std::min(space.height, space.width / (2.0f * kPageShape)) * size;
    const float width = height * kPageShape;
    const float shift = moved(leaf) + (moved(leaf + 1) - moved(leaf)) * part;
    const float over_x = std::max(width - space.width / 2.0f, 0.0f);
    const float over_y = std::max((height - space.height) / 2.0f, 0.0f);
    const float spine = space.x + space.width / 2.0f + shift * width - at_x_ * over_x;
    const float top = space.y + (space.height - height) / 2.0f - at_y_ * over_y;
    const float middle = top + height / 2.0f;
    const bool small = height <= 740.0f;

    const auto start_page = [&](int number) -> Mesh& {
        Mesh mesh;
        mesh.page = number;
        mesh.small = small;
        const std::shared_ptr<Page>& page = pages_[static_cast<std::size_t>(number)];
        if (page != nullptr && page->ready) {
            mesh.picture = small ? &page->small : &page->large;
        }
        result.push_back(std::move(mesh));
        return result.back();
    };
    // side: -1 is the left one
    const auto flat = [&](int number, float side) {
        const float left = side < 0.0f ? spine - width : spine;
        const Color white = grey(1.0f, opacity);
        add_quad(start_page(number).triangles, {left, top, white, 0.0f, 0.0f},
                 {left + width, top, white, 1.0f, 0.0f},
                 {left + width, top + height, white, 1.0f, 1.0f},
                 {left, top + height, white, 0.0f, 1.0f});
    };
    // Darkest at the spine, and gone after some of the page.
    const auto shadow = [&](float side, float reach, float strength) {
        Mesh mesh;
        const Color dark = grey(0.0f, strength * opacity);
        const Color clear = grey(0.0f, 0.0f);
        const float end = spine + side * width * std::min(reach, 1.0f);
        add_quad(mesh.triangles, {spine, top, dark, 0.0f, 0.0f}, {end, top, clear, 0.0f, 0.0f},
                 {end, top + height, clear, 0.0f, 0.0f}, {spine, top + height, dark, 0.0f, 0.0f});
        result.push_back(std::move(mesh));
    };

    const bool turning = part > 0.0f && part < 1.0f;
    const int lying = part >= 1.0f ? leaf + 1 : leaf; // leaves at the left that do not move
    const int left_page = 2 * lying - 1;
    const int right_page = 2 * (turning ? leaf + 1 : lying);
    const float lift = std::sin(part * kPi);
    if (left_page >= 0) {
        flat(left_page, -1.0f);
        shadow(-1.0f, 0.10f, 0.28f);
        if (turning && part > 0.5f) {
            shadow(-1.0f, 0.3f + 0.9f * (part - 0.5f) * 2.0f, 0.45f * lift);
        }
    }
    if (right_page < kPages) {
        flat(right_page, 1.0f);
        if (right_page > 0) { // the cover has no fold
            shadow(1.0f, 0.10f, 0.28f);
        }
        if (turning) {
            shadow(1.0f, 0.3f + 0.9f * (1.0f - part), 0.45f * lift);
        }
    }
    if (!turning) {
        return result;
    }

    // The paper bends: its outer edge comes a little later than the part at the spine.
    constexpr int kStrips = 18;
    constexpr float kBend = 1.1f;
    constexpr float kNearer = 0.14f; // how much larger what stands up is
    float x = 0.0f;
    float up = 0.0f;
    struct Edge {
        float x, top, bottom, light;
    };
    std::array<Edge, kStrips + 1> edges{};
    for (int i = 0; i <= kStrips; ++i) {
        const float along = static_cast<float>(i) / kStrips;
        const float angle = std::clamp(part * kPi + kBend * lift * (0.45f - along), 0.0f, kPi);
        if (i > 0) {
            x += std::cos(angle) / kStrips;
            up += std::sin(angle) / kStrips;
        }
        const float near = 1.0f + kNearer * up;
        const float half = height / 2.0f * near;
        edges[static_cast<std::size_t>(i)] = {spine + x * width * near, middle - half, middle + half,
                                              1.0f - 0.30f * std::sin(angle)};
    }
    for (int i = 0; i < kStrips; ++i) {
        const Edge& a = edges[static_cast<std::size_t>(i)];
        const Edge& b = edges[static_cast<std::size_t>(i) + 1u];
        const bool front = b.x >= a.x;
        const int number = 2 * leaf + (front ? 0 : 1);
        const float from = static_cast<float>(i) / kStrips;
        const float to = static_cast<float>(i + 1) / kStrips;
        const float u0 = front ? from : 1.0f - from;
        const float u1 = front ? to : 1.0f - to;
        Mesh& mesh = !result.empty() && result.back().page == number ? result.back()
                                                                     : start_page(number);
        const Color first = grey(a.light, opacity);
        const Color second = grey(b.light, opacity);
        add_quad(mesh.triangles, {a.x, a.top, first, u0, 0.0f}, {b.x, b.top, second, u1, 0.0f},
                 {b.x, b.bottom, second, u1, 1.0f}, {a.x, a.bottom, first, u0, 1.0f});
    }
    return result;
}

} // namespace recca::platform
