// Ours: a race's style and penalties (race/style_count.h).

#include "gt4r/race/style_count.h"

#include <algorithm>
#include <cmath>

namespace gt4r::race {

void StyleCount::end_slide() {
    if (level_ > 0) ++slides_, points_ += level_ * level_;
    sliding_ = false, sum_ = 0, level_ = 0;
}

void StyleCount::finish() {
    if (sliding_) end_slide();
}

void StyleCount::step(const CarState& car, float dt, bool counting) {
    if (!counting || dt <= 0) return;
    since_hit_ += dt;
    // A hit: its penalty points (once in a scrape), and the slide under way lost.
    int hit = 0;
    if (car.car_hit > 0 && car.car_hit >= rules_.car_hit) hit = std::max(hit, rules_.car_points);
    if (car.wall_hit > 0 && car.wall_hit >= rules_.wall_hit) hit = std::max(hit, car.wall_hit >= rules_.hard_wall ? rules_.hard_points : rules_.wall_points);
    if (hit > 0) {
        if (since_hit_ >= rules_.hit_gap) penalty_ += hit, ++hits_;
        since_hit_ = 0;
        sliding_ = false, sum_ = 0, level_ = 0;
        return;
    }
    // The travel on the ground (across `up`) against where the car points.
    const float vu = car.velocity.x * car.up.x + car.velocity.y * car.up.y + car.velocity.z * car.up.z;
    const float vx = car.velocity.x - vu * car.up.x, vy = car.velocity.y - vu * car.up.y, vz = car.velocity.z - vu * car.up.z;
    const float speed = std::sqrt(vx * vx + vy * vy + vz * vz);
    float angle = 0;
    if (speed >= rules_.slide_speed) {
        const float along = (vx * car.forward.x + vy * car.forward.y + vz * car.forward.z) / speed;
        angle = along > 0 ? std::acos(std::min(along, 1.0f)) : 0; // (backwards: none)
    }
    if (angle < rules_.slide_angle) {
        if (sliding_) end_slide();
        return;
    }
    sliding_ = true;
    sum_ += angle * std::min(speed / std::max(rules_.full_speed, 0.1f), 1.0f) * rules_.slide_rate * dt;
    while (size_t(level_) < rules_.levels.size() && sum_ > rules_.levels[size_t(level_)]) ++level_, ++level_ups_;
}

} // namespace gt4r::race
