#include "platform/canvas.hpp"

#include <algorithm>
#include <cmath>

namespace recca::platform {
namespace {

std::uint8_t to_byte(float value) {
    return static_cast<std::uint8_t>(std::clamp(value, 0.0f, 255.0f) + 0.5f);
}

// Move a closed outline outward by distance pixels (inward if negative).
std::vector<Point> moved_outline(const std::vector<Point>& outline, float distance) {
    std::vector<Point> result;
    const std::size_t count = outline.size();
    result.reserve(count);
    const auto normal = [](Point from, Point to) {
        const float x = to.x - from.x;
        const float y = to.y - from.y;
        const float length = std::max(std::sqrt(x * x + y * y), 0.0001f);
        return Point{y / length, -x / length}; // outward for clockwise outlines
    };
    for (std::size_t i = 0; i < count; ++i) {
        const Point before = normal(outline[(i + count - 1u) % count], outline[i]);
        const Point after = normal(outline[i], outline[(i + 1u) % count]);
        const float x = before.x + after.x;
        const float y = before.y + after.y;
        // Longer at a corner, so that both edges move by the same distance.
        const float reach = distance * 2.0f / std::max(x * x + y * y, 0.5f);
        result.push_back({outline[i].x + x * reach, outline[i].y + y * reach});
    }
    return result;
}

} // namespace

Color with_opacity(Color color, float opacity) {
    color.a = to_byte(static_cast<float>(color.a) * opacity);
    return color;
}

Color mix(Color from, Color to, float amount) {
    const auto channel = [amount](std::uint8_t a, std::uint8_t b) {
        return to_byte(static_cast<float>(a)
                       + (static_cast<float>(b) - static_cast<float>(a)) * amount);
    };
    return {channel(from.r, to.r), channel(from.g, to.g), channel(from.b, to.b),
            channel(from.a, to.a)};
}

float approach(float value, float target, float seconds) {
    constexpr float kSpeed = 20.0f;
    const float next = target + (value - target) * std::exp(-kSpeed * seconds);
    return std::fabs(target - next) < 0.05f ? target : next;
}

void Canvas::begin(int screen_width, int screen_height) {
    const float w = static_cast<float>(std::max(screen_width, 1));
    const float h = static_cast<float>(std::max(screen_height, 1));
    const float scale = std::min(w / kLayoutWidth, h / kLayoutHeight);
    atlas_.begin_picture();
    atlas_.build(scale, overlay_face_);
    width_ = w / scale;
    height_ = h / scale;
    vertices_.clear();
    set_layer(0.0f, 0.0f, 1.0f);
}

void Canvas::set_layer(float x, float y, float opacity) {
    offset_x_ = x;
    offset_y_ = y;
    opacity_ = opacity;
}

void Canvas::set_centered_layer(float x, float y, float opacity) {
    set_layer(x + (width_ - kLayoutWidth) / 2.0f, y + (height_ - kLayoutHeight) / 2.0f, opacity);
}

Area Canvas::to_screen(const Area& area) const {
    const float scale = atlas_.scale();
    const float left = std::round((area.x + offset_x_) * scale);
    const float top = std::round((area.y + offset_y_) * scale);
    return {left, top, std::round(area.width * scale), std::round(area.height * scale)};
}

// The inside is solid, and a border one pixel wide fades out around it.
void Canvas::fill_outline(const std::vector<Point>& outline, const Paint& paint) {
    if (outline.size() < 3u) {
        return;
    }
    const auto along = [&](Point point) { return paint.downward ? point.y : point.x; };
    float low = along(outline.front());
    float high = low;
    for (const Point& point : outline) {
        low = std::min(low, along(point));
        high = std::max(high, along(point));
    }
    const Color from = faded(paint.from);
    const Color to = faded(paint.to);
    const TextureArea solid = atlas_.solid();
    const auto vertex = [&](Point point, bool edge) {
        const float amount =
            high > low ? std::clamp((along(point) - low) / (high - low), 0.0f, 1.0f) : 0.0f;
        Color color = mix(from, to, amount);
        color.a = edge ? std::uint8_t{0} : color.a;
        return Vertex{point.x, point.y, color, solid.u0, solid.v0};
    };
    const std::vector<Point> inner = moved_outline(outline, -0.5f);
    const std::vector<Point> outer = moved_outline(outline, 0.5f);
    for (std::size_t i = 2; i < inner.size(); ++i) {
        vertices_.push_back(vertex(inner[0], false));
        vertices_.push_back(vertex(inner[i - 1u], false));
        vertices_.push_back(vertex(inner[i], false));
    }
    for (std::size_t i = 0; i < inner.size(); ++i) {
        const std::size_t next = (i + 1u) % inner.size();
        const Vertex corners[] = {vertex(inner[i], false), vertex(outer[i], true),
                                  vertex(outer[next], true), vertex(inner[next], false)};
        for (const int corner : {0, 1, 2, 0, 2, 3}) {
            vertices_.push_back(corners[corner]);
        }
    }
}

void Canvas::polygon(const std::vector<Point>& points, const Paint& paint) {
    const float scale = atlas_.scale();
    std::vector<Point> outline;
    outline.reserve(points.size());
    float turn = 0.0f;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const Point& next = points[(i + 1u) % points.size()];
        turn += points[i].x * next.y - next.x * points[i].y;
        outline.push_back({(points[i].x + offset_x_) * scale, (points[i].y + offset_y_) * scale});
    }
    if (turn < 0.0f) {
        std::reverse(outline.begin(), outline.end());
    }
    fill_outline(outline, paint);
}

std::vector<Point> Canvas::rounded(const Area& area, float radius) const {
    const int steps = corner_steps_;
    constexpr float kQuarter = 1.57079633f;
    const Area pixels = to_screen(area);
    const float r = std::min({radius * atlas_.scale(), pixels.width / 2.0f, pixels.height / 2.0f});
    if (r < 1.0f) {
        return {{pixels.x, pixels.y}, {pixels.x + pixels.width, pixels.y},
                {pixels.x + pixels.width, pixels.y + pixels.height},
                {pixels.x, pixels.y + pixels.height}};
    }
    const Point centers[] = {{pixels.x + r, pixels.y + r},
                             {pixels.x + pixels.width - r, pixels.y + r},
                             {pixels.x + pixels.width - r, pixels.y + pixels.height - r},
                             {pixels.x + r, pixels.y + pixels.height - r}};
    std::vector<Point> outline;
    for (int corner = 0; corner < 4; ++corner) {
        for (int step = 0; step <= steps; ++step) {
            const float angle = kQuarter * (static_cast<float>(corner) + 2.0f
                                            + static_cast<float>(step) / static_cast<float>(steps));
            const Point point{centers[corner].x + r * std::cos(angle),
                              centers[corner].y + r * std::sin(angle)};
            // Two corners of a pill meet in one point.
            if (outline.empty() || std::fabs(outline.back().x - point.x)
                    + std::fabs(outline.back().y - point.y) > 0.01f) {
                outline.push_back(point);
            }
        }
    }
    const Point& first = outline.front();
    if (std::fabs(outline.back().x - first.x) + std::fabs(outline.back().y - first.y) < 0.01f) {
        outline.pop_back();
    }
    return outline;
}

void Canvas::box(const Area& area, float radius, const Paint& paint) {
    if (area.width > 0.0f && area.height > 0.0f) {
        fill_outline(rounded(area, radius), paint);
    }
}

void Canvas::frame(const Area& area, float radius, float thickness, const Paint& paint) {
    const std::vector<Point> outline = rounded(area, radius);
    const float width = std::max(thickness * atlas_.scale(), 1.0f);
    const TextureArea solid = atlas_.solid();
    const Area pixels = to_screen(area);
    const auto vertex = [&](Point point, bool edge) {
        const float amount = paint.downward ? (point.y - pixels.y) / std::max(pixels.height, 1.0f)
                                            : (point.x - pixels.x) / std::max(pixels.width, 1.0f);
        Color color = faded(mix(paint.from, paint.to, std::clamp(amount, 0.0f, 1.0f)));
        color.a = edge ? std::uint8_t{0} : color.a;
        return Vertex{point.x, point.y, color, solid.u0, solid.v0};
    };
    const std::vector<Point> rings[] = {
        moved_outline(outline, 0.5f), moved_outline(outline, -0.5f),
        moved_outline(outline, 0.5f - width), moved_outline(outline, -0.5f - width)};
    for (int ring = 0; ring < 3; ++ring) {
        const bool outer_edge = ring == 0;
        const bool inner_edge = ring == 2;
        for (std::size_t i = 0; i < outline.size(); ++i) {
            const std::size_t next = (i + 1u) % outline.size();
            const Vertex corners[] = {vertex(rings[ring][i], outer_edge),
                                      vertex(rings[ring][next], outer_edge),
                                      vertex(rings[ring + 1][next], inner_edge),
                                      vertex(rings[ring + 1][i], inner_edge)};
            for (const int corner : {0, 1, 2, 0, 2, 3}) {
                vertices_.push_back(corners[corner]);
            }
        }
    }
}

void Canvas::frame(const Area& area, float radius, float thickness, float step,
                   const FrameColor& color) {
    const float scale = atlas_.scale();
    const std::vector<Point> corners = rounded(area, radius);
    std::vector<Point> outline;
    std::vector<float> way; // from the start of the outline to each point
    std::vector<bool> between; // not at a corner
    float length = 0.0f;
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const Point from = corners[i];
        const Point to = corners[(i + 1u) % corners.size()];
        const float side = std::hypot(to.x - from.x, to.y - from.y);
        const int parts = std::max(static_cast<int>(std::ceil(side / (step * scale))), 1);
        for (int part = 0; part < parts; ++part) {
            const float amount = static_cast<float>(part) / static_cast<float>(parts);
            outline.push_back({from.x + (to.x - from.x) * amount, from.y + (to.y - from.y) * amount});
            way.push_back(length + side * amount);
            between.push_back(part > 0);
        }
        length += side;
    }
    const float width = std::max(thickness * scale, 1.0f);
    const TextureArea solid = atlas_.solid();
    const Area pixels = to_screen(area);
    std::vector<Color> colors;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        colors.push_back(faded(color(way[i] / std::max(length, 1.0f), (outline[i].x - pixels.x) / scale,
                                     (outline[i].y - pixels.y) / scale)));
    }
    // Points inside of a side that has only one color there are not needed.
    const auto same = [&](std::size_t one, std::size_t two) {
        const Color& a = colors[one];
        const Color& b = colors[two];
        return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
    };
    std::vector<Point> needed;
    std::vector<Color> needed_colors;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const std::size_t next = (i + 1u) % outline.size();
        if (!between[i] || !same(i, i - 1u) || !same(i, next)) {
            needed.push_back(outline[i]);
            needed_colors.push_back(colors[i]);
        }
    }
    outline = std::move(needed);
    colors = std::move(needed_colors);
    const std::vector<Point> rings[] = {
        moved_outline(outline, 0.5f), moved_outline(outline, -0.5f),
        moved_outline(outline, 0.5f - width), moved_outline(outline, -0.5f - width)};
    const auto vertex = [&](int ring, std::size_t i) {
        Color tint = colors[i];
        tint.a = ring == 0 || ring == 3 ? std::uint8_t{0} : tint.a;
        return Vertex{rings[ring][i].x, rings[ring][i].y, tint, solid.u0, solid.v0};
    };
    for (int ring = 0; ring < 3; ++ring) {
        for (std::size_t i = 0; i < outline.size(); ++i) {
            const std::size_t next = (i + 1u) % outline.size();
            if (colors[i].a == 0u && colors[next].a == 0u) {
                continue;
            }
            const Vertex quad[] = {vertex(ring, i), vertex(ring, next), vertex(ring + 1, next),
                                   vertex(ring + 1, i)};
            for (const int corner : {0, 1, 2, 0, 2, 3}) {
                vertices_.push_back(quad[corner]);
            }
        }
    }
}

void Canvas::stripes(const Area& area, float distance, float thickness, Color color) {
    for (float start = distance / 2.0f; start < area.width + area.height; start += distance) {
        // From the top or right edge down to the left or bottom edge
        const Point from{area.x + std::min(start, area.width), area.y + std::max(start - area.width, 0.0f)};
        const Point to{area.x + std::max(start - area.height, 0.0f), area.y + std::min(start, area.height)};
        line(from, to, thickness, color);
    }
}

void Canvas::begin_clip(float left, float right) {
    clips_ = true;
    clip_left_ = (left + offset_x_) * atlas_.scale();
    clip_right_ = (right + offset_x_) * atlas_.scale();
}

void Canvas::end_clip() {
    clips_ = false;
}

void Canvas::stretch(std::size_t since, Point center, float across, float down) {
    const float x = (center.x + offset_x_) * atlas_.scale();
    const float y = (center.y + offset_y_) * atlas_.scale();
    for (std::size_t i = since; i < vertices_.size(); ++i) {
        vertices_[i].x = x + (vertices_[i].x - x) * across;
        vertices_[i].y = y + (vertices_[i].y - y) * down;
    }
}

void Canvas::shrink(std::size_t since, const Area& into) {
    const float scale = atlas_.scale();
    const float size = into.width / width();
    for (std::size_t i = since; i < vertices_.size(); ++i) {
        vertices_[i].x = into.x * scale + vertices_[i].x * size;
        vertices_[i].y = into.y * scale + vertices_[i].y * size;
    }
}

void Canvas::line(Point from, Point to, float thickness, Color color) {
    const float x = to.x - from.x;
    const float y = to.y - from.y;
    const float reach = thickness / 2.0f / std::max(std::sqrt(x * x + y * y), 0.001f);
    const float side_x = -y * reach;
    const float side_y = x * reach;
    polygon({{from.x + side_x, from.y + side_y}, {to.x + side_x, to.y + side_y},
             {to.x - side_x, to.y - side_y}, {from.x - side_x, from.y - side_y}}, color);
}

void Canvas::picture(float x, float y, float w, float h, const TextureArea& whole, Color color) {
    TextureArea area = whole;
    if (clips_) {
        const float left = std::max(x, clip_left_);
        const float right = std::min(x + w, clip_right_);
        if (left >= right) {
            return;
        }
        const float per_pixel = (whole.u1 - whole.u0) / w;
        area.u0 = whole.u0 + (left - x) * per_pixel;
        area.u1 = whole.u0 + (right - x) * per_pixel;
        x = left;
        w = right - left;
    }
    const Vertex corners[] = {{x, y, color, area.u0, area.v0},
                              {x + w, y, color, area.u1, area.v0},
                              {x + w, y + h, color, area.u1, area.v1},
                              {x, y + h, color, area.u0, area.v1}};
    for (const int corner : {0, 1, 2, 0, 2, 3}) {
        vertices_.push_back(corners[corner]);
    }
}

float Canvas::text(float x, float middle_y, Font font, const std::string& value, Color color) {
    const float scale = atlas_.scale();
    const Color tint = faded(color);
    const float baseline =
        std::round((middle_y + offset_y_) * scale + atlas_.cap_height(font) / 2.0f);
    float pen = (x + offset_x_) * scale;
    for (std::size_t position = 0; position < value.size();) {
        const UiAtlas::Glyph& glyph = atlas_.glyph(font, next_character(value, position));
        if (glyph.width > 0.0f) {
            picture(std::round(pen) + glyph.x, baseline + glyph.y, glyph.width, glyph.height,
                    glyph.area, tint);
        }
        pen += glyph.advance;
    }
    return pen / scale - offset_x_;
}

float Canvas::text_width(Font font, const std::string& value) const {
    float width = 0.0f;
    for (std::size_t position = 0; position < value.size();) {
        width += atlas_.glyph(font, next_character(value, position)).advance;
    }
    return width / atlas_.scale();
}

void Canvas::text_right(float right, float middle_y, Font font, const std::string& value,
                        Color color) {
    (void)text(right - text_width(font, value), middle_y, font, value, color);
}

std::string Canvas::fit(Font font, const std::string& value, float max_width,
                        bool keep_end) const {
    if (text_width(font, value) <= max_width) {
        return value;
    }
    static const std::string kDots = "...";
    std::vector<std::size_t> starts; // of each character
    for (std::size_t position = 0; position < value.size();) {
        starts.push_back(position);
        (void)next_character(value, position);
    }
    for (std::size_t dropped = 1; dropped < starts.size(); ++dropped) {
        const std::string shorter = keep_end
            ? kDots + value.substr(starts[dropped])
            : value.substr(0, starts[starts.size() - dropped]) + kDots;
        if (text_width(font, shorter) <= max_width) {
            return shorter;
        }
    }
    return std::string();
}

float Canvas::logo_width(float height) const {
    return atlas_.logo_width() * height / UiAtlas::kLogoHeight;
}

void Canvas::logo(float x, float y, float height, Color shape, Color outline) {
    const Area pixels = to_screen({x, y, logo_width(height), height});
    picture(pixels.x, pixels.y, pixels.width, pixels.height, atlas_.logo_shape(), faded(shape));
    picture(pixels.x, pixels.y, pixels.width, pixels.height, atlas_.logo_outline(),
            faded(outline));
}

} // namespace recca::platform
