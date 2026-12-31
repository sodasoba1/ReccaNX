#include "platform/hitboxes.hpp"

#include "runtime/game_info.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace recca::platform {
namespace {

constexpr std::size_t kShips = 3u; // the player and two options
constexpr std::size_t kEnemies = 32u;
constexpr std::size_t kBullets = 32u;
constexpr std::size_t kShots = 16u;
constexpr std::uint8_t kActive = 0x80u;
constexpr unsigned kFirstItem = 0x78u;
constexpr unsigned kLastItem = 0x7Du;
constexpr float kFieldBottom = 208.0f; // the status line starts here

Color color_of(HitBox::Kind kind) {
    switch (kind) {
    case HitBox::Kind::kShip: return {60, 255, 90};
    case HitBox::Kind::kOption: return {150, 170, 255};
    case HitBox::Kind::kEnemy: return {255, 70, 60};
    case HitBox::Kind::kHarmless: return {150, 110, 110};
    case HitBox::Kind::kBullet: return {255, 220, 40};
    case HitBox::Kind::kItem: return {255, 150, 40};
    case HitBox::Kind::kShot: return {70, 190, 255};
    }
    return {};
}

} // namespace

std::vector<HitBox> find_hitboxes(const Machine& machine) {
    std::vector<HitBox> boxes;
    const auto& ram = machine.ram;
    const auto add = [&](HitBox::Kind kind, std::size_t x, std::size_t y, float width, float height) {
        boxes.push_back({kind, static_cast<float>(ram[x]), static_cast<float>(ram[y]), width, height});
    };
    const auto size = [&](std::size_t table, unsigned type) {
        return static_cast<float>(machine.prg[game_info().hitboxes[table] + type]);
    };
    for (std::size_t slot = 0; slot < kEnemies; ++slot) {
        const unsigned type = ram[game::kEnemyType + slot] & 0x7Fu;
        if ((ram[game::kEnemyFlags + slot] & kActive) == 0u) {
            continue;
        }
        const HitBox::Kind kind = type >= kFirstItem
            ? HitBox::Kind::kItem
            : ram[game::kEnemyHp + slot] == 0u ? HitBox::Kind::kHarmless : HitBox::Kind::kEnemy;
        if (type > kLastItem || (type >= kFirstItem && size(0, type) == 0.0f)) {
            continue; // text
        }
        // These sizes are in units of two pixels.
        add(kind, game::kEnemyX + slot, game::kEnemyY + slot, 2.0f * size(0, type), 2.0f * size(1, type));
    }
    for (std::size_t slot = 0; slot < kBullets; ++slot) {
        if ((ram[game::kBulletFlags + slot] & kActive) != 0u) {
            const unsigned type = ram[game::kBulletType + slot] & 0x1Fu;
            add(HitBox::Kind::kBullet, game::kBulletX + slot, game::kBulletY + slot, size(2, type),
                size(3, type));
        }
    }
    for (std::size_t slot = 0; slot < kShots; ++slot) {
        if ((ram[game::kShotFlags + slot] & kActive) != 0u && ram[game::kShotType + slot] != 0u) {
            add(HitBox::Kind::kShot, game::kShotX + slot, game::kShotY + slot, 8.0f, 8.0f);
        }
    }
    for (std::size_t slot = 0; slot < kShips; ++slot) {
        if ((ram[game::kShipFlags + slot] & kActive) != 0u) {
            // The ship's own box is the one for bullets; enemies count one pixel more.  Its size
            // is in front of the enemies' sizes.
            const float half = slot == 0u
                ? static_cast<float>(machine.prg[game_info().hitboxes[0] - 8u]) : 8.0f;
            add(slot == 0u ? HitBox::Kind::kShip : HitBox::Kind::kOption, game::kShipX + slot,
                game::kShipY + slot, half, half);
        }
    }
    return boxes;
}

void draw_hitboxes(Canvas& canvas, const std::vector<HitBox>& boxes, const Area& view,
                   int first_line, int count) {
    const float scale_x = view.width / static_cast<float>(recca::kScreenWidth);
    const float scale_y = view.height / static_cast<float>(count);
    const float top_line = static_cast<float>(first_line);
    const float bottom_line = std::min(static_cast<float>(first_line + count), kFieldBottom);
    for (const HitBox& box : boxes) {
        const float left = std::max(box.x - box.half_width, 0.0f);
        const float right = std::min(box.x + box.half_width, static_cast<float>(recca::kScreenWidth));
        const float top = std::max(box.y - box.half_height, top_line);
        const float bottom = std::min(box.y + box.half_height, bottom_line);
        if (left >= right || top >= bottom) {
            continue;
        }
        const Area area{view.x + left * scale_x, view.y + (top - top_line) * scale_y,
                        (right - left) * scale_x, (bottom - top) * scale_y};
        const Color color = color_of(box.kind);
        canvas.box(area, 0.0f, with_opacity(color, box.kind == HitBox::Kind::kShip ? 0.8f : 0.2f));
        canvas.frame(area, 0.0f, 0.8f, color);
    }
}

} // namespace recca::platform
