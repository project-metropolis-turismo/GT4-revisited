#pragma once

// Ours: a race's style and penalties, counted on the player's car step by step for a mod events list's Kudos
// (formats/db/mod_quick_events.h, [kudos]).
//
// A slide: the car going sideways, its travel at an angle to where it points, at `slide_speed` or faster. Each step adds
// the angle (radians, up to a quarter turn; travelling backwards counts nothing) times the speed's share of `full_speed`
// (1 at it and over), times `slide_rate` and the step's seconds; the slide climbs a level as that sum passes each of
// `levels` in turn. It ends when the angle falls under `slide_angle` or the car under `slide_speed`; one that reached a
// level is a slide, worth its levels squared in points. A hit during a slide cancels it.
//
// A hit: a wall's at or over `wall_hit` (the impulse over the car's mass, m/s), worth `wall_points` penalty points, or
// `hard_points` at or over `hard_wall`; another car's at or over `car_hit` (its strength), worth `car_points`. Hits less
// than `hit_gap` seconds after the last are one with it (the scrape of a wall counts once).

#include "gt4r/race/simulation.h"

#include <vector>

namespace gt4r::race {

struct StyleRules {
    float slide_speed = 8.94f, full_speed = 44.7f; // m/s (20 and 100 mph)
    float slide_angle = 0.05f;                     // radians
    float slide_rate = 4;
    std::vector<float> levels{0.5f, 2, 6, 11, 17};
    float wall_hit = 1, hard_wall = 8, car_hit = 0.1f, hit_gap = 0.5f;
    int wall_points = 1, hard_points = 2, car_points = 4;
};

class StyleCount {
public:
    explicit StyleCount(StyleRules rules = {}) : rules_(std::move(rules)) {}

    // One step of `dt` seconds of the player's car; `counting` false (the start's countdown, past the line, watched): the
    // step is skipped and a slide under way left as it is.
    void step(const CarState& car, float dt, bool counting = true);
    // The race over: a slide under way counted.
    void finish();

    int slides() const { return slides_; }
    int slide_points() const { return points_; }
    int penalty_points() const { return penalty_; }
    int level() const { return level_; } // the slide under way's level (0: none)
    // As if the slide under way ended now (for a count shown as the race goes; a hit can still cancel it).
    int live_slides() const { return slides_ + (level_ > 0 ? 1 : 0); }
    int live_slide_points() const { return points_ + level_ * level_; }
    // Counts that only grow, to show them as they happen: the levels climbed, the hits that counted.
    int level_ups() const { return level_ups_; }
    int hits() const { return hits_; }

private:
    void end_slide();

    StyleRules rules_;
    float sum_ = 0, since_hit_ = 1e9f;
    int level_ = 0, slides_ = 0, points_ = 0, penalty_ = 0, level_ups_ = 0, hits_ = 0;
    bool sliding_ = false;
};

} // namespace gt4r::race
