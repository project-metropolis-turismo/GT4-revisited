// A race's style and penalties (race/style_count.*): slides climbing levels and worth their levels squared, hits as
// penalty points once a scrape, a hit losing the slide under way.

#include "test_framework.h"

#include "gt4r/race/style_count.h"

#include <cmath>

using namespace gt4r;

namespace {

// A car on flat ground pointing along +z, travelling at `speed` m/s `angle` radians off where it points.
race::CarState sliding(float speed, float angle) {
    race::CarState c;
    c.forward = {0, 0, 1}, c.up = {0, 1, 0}, c.right = {1, 0, 0};
    c.velocity = {speed * std::sin(angle), 0, speed * std::cos(angle)};
    return c;
}

void run(race::StyleCount& s, const race::CarState& c, float seconds) {
    for (int i = 0; i < int(seconds * 60 + 0.5f); ++i) s.step(c, 1.0f / 60);
}

} // namespace

TEST(style_count_slides) {
    race::StyleCount s;
    // 0.5 rad at 100 mph and over: 0.5 x 1 x 4 = 2 a second; 0.3 s: 0.6, past the first level (0.5).
    run(s, sliding(50, 0.5f), 0.3f);
    CHECK(s.level() == 1 && s.slides() == 0);
    run(s, sliding(50, 0), 0.1f); // (straight again: the slide ends, worth 1)
    CHECK(s.slides() == 1 && s.slide_points() == 1 && s.level() == 0);
    // 1.2 s: 2.4, past 0.5 and 2: level 2, worth 4.
    run(s, sliding(50, 0.5f), 1.2f);
    run(s, sliding(50, 0), 0.1f);
    CHECK(s.slides() == 2 && s.slide_points() == 5);
    // Too slow (under 20 mph): nothing.
    run(s, sliding(5, 0.8f), 3);
    run(s, sliding(5, 0), 0.1f);
    CHECK(s.slides() == 2);
    // Too short to reach a level: nothing either.
    run(s, sliding(50, 0.5f), 0.1f);
    run(s, sliding(50, 0), 0.1f);
    CHECK(s.slides() == 2 && s.slide_points() == 5);
    // A slide under way at the end of the race counts.
    run(s, sliding(50, 0.5f), 0.3f);
    s.finish();
    CHECK(s.slides() == 3 && s.slide_points() == 6);
}

TEST(style_count_hits) {
    race::StyleCount s;
    race::CarState c = sliding(30, 0);
    // A wall scraped for a second: one hit, 1 point.
    c.wall_hit = 2;
    run(s, c, 1);
    c.wall_hit = 0;
    run(s, c, 1);
    CHECK(s.penalty_points() == 1);
    // A hard one, then a car: 2, then 4.
    c.wall_hit = 9, s.step(c, 1.0f / 60), c.wall_hit = 0;
    run(s, c, 1);
    c.car_hit = 0.5f, s.step(c, 1.0f / 60), c.car_hit = 0;
    CHECK(s.penalty_points() == 7);
    // A light touch (under the limits): nothing.
    run(s, c, 1);
    c.wall_hit = 0.5f, c.car_hit = 0.05f, s.step(c, 1.0f / 60);
    CHECK(s.penalty_points() == 7);
    // A hit in a slide loses it.
    race::StyleCount t;
    run(t, sliding(50, 0.5f), 1.2f);
    race::CarState h = sliding(50, 0.5f);
    h.wall_hit = 3, t.step(h, 1.0f / 60);
    run(t, sliding(50, 0), 0.1f);
    CHECK(t.slides() == 0 && t.penalty_points() == 1);
    // Not counting (the countdown, past the line): nothing.
    race::StyleCount u;
    for (int i = 0; i < 120; ++i) u.step(sliding(50, 0.5f), 1.0f / 60, false);
    u.finish();
    CHECK(u.slides() == 0);
}
