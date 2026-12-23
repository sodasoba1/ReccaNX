#ifndef RECCA_PLATFORM_HITBOXES_HPP
#define RECCA_PLATFORM_HITBOXES_HPP

#include "platform/canvas.hpp"
#include "runtime/machine.hpp"

#include <vector>

namespace recca::platform {

// What the game compares when it looks for hits.  An enemy, a bullet or an item touches the
// ship when their boxes overlap.
struct HitBox {
    enum class Kind { kShip, kOption, kEnemy, kHarmless, kBullet, kItem, kShot };
    Kind kind = Kind::kEnemy;
    float x = 0.0f; // the middle, in pixels of the game
    float y = 0.0f;
    float half_width = 0.0f;
    float half_height = 0.0f;
};
std::vector<HitBox> find_hitboxes(const Machine& machine);

// view is where the game's lines first_line and the count ones after it are on the canvas.
void draw_hitboxes(Canvas& canvas, const std::vector<HitBox>& boxes, const Area& view,
                   int first_line, int count);

} // namespace recca::platform

#endif // RECCA_PLATFORM_HITBOXES_HPP
