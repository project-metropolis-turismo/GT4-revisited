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

} // namespace gt4r::mod_menu
