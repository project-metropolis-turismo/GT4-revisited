#pragma once

// Ours: how long the page drawn now has been on the screen since its page change's black (App::draw_wipe), for its items'
// arrival (app/mod_menu_draw.h: mod_menu::draw_item). App sets it before the top screen draws and puts it back after; a
// page drawn outside a page change (a race's pause menu) sees kArrived.

namespace gt4r::mod_menu {

constexpr float kArrived = 1e9f;

struct Arrival {
    float age = kArrived; // seconds since the page came up
    int drawn = 0;        // the items drawn so far this frame (each one arrives a little after the one before)
};

inline Arrival& arrival() {
    static Arrival a;
    return a;
}

// A page come up from a page change's black: its words and pictures brighten in over kContentIn from the first, its
// backdrop only from kBackdropAfter, over kBackdropIn (its items arrive on black first). `fade`: the page's own fade,
// for one not under a page change.
constexpr float kContentIn = 0.25f, kBackdropAfter = 0.27f, kBackdropIn = 0.3f;
inline float content_level(float fade) {
    const float age = arrival().age;
    return age >= kArrived ? fade : age <= 0 ? 0.0f : age >= kContentIn ? 1.0f : age / kContentIn;
}
inline float backdrop_level(float fade) {
    const float t = (arrival().age - kBackdropAfter) / kBackdropIn;
    return arrival().age >= kArrived ? fade : t <= 0 ? 0.0f : t >= 1 ? 1.0f : t;
}

} // namespace gt4r::mod_menu
