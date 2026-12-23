#pragma once

// A car standing still where a menu draws it: the race's car state of a body placed by a model frame (menu cars, the
// mod garage's car).

#include "gt4r/race/car_spec.h"
#include "gt4r/race/simulation.h"
#include "render/math3d.h"

#include <array>

namespace gt4r::car_rest {

inline course::Vec3 cv(const gt3r::render::Vec3& v) { return {v.x, v.y, v.z}; }
inline gt3r::render::Vec3 apply(const gt3r::render::Mat4& m, const gt3r::render::Vec3& v, float w) {
    return {m.at(0, 0) * v.x + m.at(0, 1) * v.y + m.at(0, 2) * v.z + m.at(0, 3) * w, m.at(1, 0) * v.x + m.at(1, 1) * v.y + m.at(1, 2) * v.z + m.at(1, 3) * w,
            m.at(2, 0) * v.x + m.at(2, 1) * v.y + m.at(2, 2) * v.z + m.at(2, 3) * w};
}

// The car standing in the model's frame `model`: its axes and its wheels at rest, so that the
// body is drawn with its origin (the middle of the wheelbase on its underside) at the frame's.
// `hang`: how far each axle's wheels hang below the body (the jack's lift).
inline race::CarState rest_state(const gt3r::render::Mat4& model, const race::CarSpec& spec, const std::array<float, 2>& hang = {0, 0}) {
    race::CarState s;
    s.position = cv(apply(model, {0, 0, 0}, 1));
    s.right = cv(gt3r::render::normalize(apply(model, {1, 0, 0}, 0)));
    s.up = cv(gt3r::render::normalize(apply(model, {0, 1, 0}, 0)));
    s.forward = cv(gt3r::render::normalize(apply(model, {0, 0, -1}, 0))); // the front is at -z
    for (int w = 0; w < 4; ++w) {
        const int axle = w / 2;
        const float x = (w & 1) ? spec.half_track[axle] : -spec.half_track[axle];
        const float z = axle == 0 ? -spec.wheelbase / 2 : spec.wheelbase / 2;
        s.wheels[w].center = cv(apply(model, {x, spec.tire_radius[axle] - spec.ride_height[axle] - hang[size_t(axle)], z}, 1));
    }
    return s;
}

} // namespace gt4r::car_rest
