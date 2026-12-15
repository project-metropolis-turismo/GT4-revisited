#pragma once

// Ours: a mod list's own race display (db::ModRaceHud, the list's [race_hud]) drawn over a mod event's race in place of the
// game's: the lap's time, the target and the fastest lap under their labels at the top, the lap count at the bottom left,
// the dial at the bottom right (its needle the engine's revolutions, the car's red line where the dial's red begins), the
// car's odometer under the needle (its last figure rolling), the gear and the speed; the start's count and the race's
// messages in the middle.

#include "gt4r/base/types.h"
#include "gt4r/app/picture_font.h"
#include "gt4r/app/race_hud.h"
#include "gt4r/formats/db/mod_quick_events.h"

#include <SDL3/SDL.h>

#include <string>

namespace gt4r {

class ModRaceHudDrawer {
public:
    ModRaceHudDrawer() = default;
    ModRaceHudDrawer(const ModRaceHudDrawer&) = delete;
    ModRaceHudDrawer& operator=(const ModRaceHudDrawer&) = delete;
    ~ModRaceHudDrawer();

    // Its pictures and fonts from the mod's files (those missing left out).
    void load(SDL_Renderer* r, gt3r::Vfs& vfs, const db::ModRaceHud& hud);
    bool loaded() const { return loaded_; }

    // What the game's display does not carry.
    struct Extra {
        s64 target_ms = 0;     // the target shown (0: none)
        double odometer_m = 0; // the car's odometer before the race (meters)
    };
    // Over the picture: `page` the 640 x 480 page's pixel in the renderer's units, `x0` its left.
    void draw(SDL_Renderer* r, float x0, float page, const HudState& s, const Extra& e) const;
    // The two red lines of a hit (`head`, then the penalty's word), at `a`.
    void draw_penalty(SDL_Renderer* r, float x0, float page, const std::string& head, float a) const;

private:
    void text(SDL_Renderer* r, const PictureFont& f, const std::string& t, float x, float y, float page, SDL_FColor c) const;
    void picture(SDL_Renderer* r, SDL_Texture* t, float cx, float cy, float page, float a) const;

    db::ModRaceHud hud_;
    PictureFont font_, figures_, odometer_, message_;
    SDL_Texture* dial_ = nullptr;
    SDL_Texture* count_[4] = {nullptr, nullptr, nullptr, nullptr}; // 3, 2, 1, go
    bool loaded_ = false;
};

} // namespace gt4r
