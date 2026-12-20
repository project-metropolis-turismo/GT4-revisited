#pragma once

// Ours: a mod list's own race display (db::ModRaceHud, the list's [race_hud]) drawn over a mod event's race in place of the
// game's: the lap's time, the target and the fastest lap under their labels at the top, the lap count at the bottom left,
// the dial at the bottom right (its needle the engine's revolutions, the car's red line where the dial's red begins), the
// car's odometer under the needle (its last figure rolling), the gear and the speed; the start's count and the race's
// messages in the middle.

#include "gt4r/base/types.h"
#include "gt4r/app/picture_font.h"
#include "gt4r/app/race_hud.h"
#include "gt4r/formats/course/runway.h"
#include "gt4r/formats/db/mod_quick_events.h"

#include <SDL3/SDL.h>

#include <memory>
#include <optional>
#include <string>

namespace gt4r {

class ModRaceHudDrawer {
public:
    ModRaceHudDrawer() = default;
    ModRaceHudDrawer(const ModRaceHudDrawer&) = delete;
    ModRaceHudDrawer& operator=(const ModRaceHudDrawer&) = delete;
    ~ModRaceHudDrawer();

    // Its pictures and fonts from the mod's files (those missing left out); `list` the race's mod list (its menus' look for
    // the pause).
    void load(SDL_Renderer* r, gt3r::Vfs& vfs, const db::ModRaceHud& hud, const db::ModEventList* list = nullptr);
    bool has_pause() const { return pause_font_.ok() && home_ != nullptr; }
    bool loaded() const { return loaded_; }

    // What the game's display does not carry.
    struct Extra {
        s64 target_ms = 0;     // the target shown (0: none)
        double odometer_m = 0; // the car's odometer before the race (meters)
        std::optional<float> kudos; // the race's Kudos so far (none: not shown)
        float kudos_lit = 0;        // how lit its value is, 1 as it changes down to 0
        // The last split point's or lap line's (SplitTiming): the lap's time shown then (none: the running time), the gap
        // to the fastest lap there while shown (ms; none: not now), the timing picture's opacity.
        std::optional<s64> lap_held_ms, split_gap_ms;
        float logo = 0;
        // The course's map: its road (its checkpoints' middles, distances from the start line) and split points' distances.
        const course::Runway* road = nullptr;
        const std::vector<float>* splits = nullptr;
        // A race against the clock: the time left (ms).
        std::optional<s64> countdown_ms;
        // A race with other cars: the race's fastest lap (any car's; 0 none yet); against them (not traffic), the player's
        // place (from 1; 0 none) and the split gaps as theirs.
        std::optional<s64> race_best_ms;
        int place = 0;
        bool rival = false;
        // A race alone or against the clock, past the line: 1 finished, 2 out of time; the seconds since.
        int finish = 0;
        float finish_t = 0;
        // An overtaking goal: the cars overtaken and the target (none: not counted).
        std::optional<int> overtaken;
        int overtake_target = 0;
    };
    // The splits of the own display (ModRaceHud split_*): the player's lap time at each split point this lap and the
    // fastest lap's, the seconds since the last split or lap line.
    struct SplitTiming {
        std::vector<s64> cur, best;
        s64 best_lap = -1, held = -1;
        std::optional<s64> gap;
        float since = -1, gap_since = -1;
        bool rival = false; // (the gaps to the other cars' (versus), not to the fastest lap's)
        void split(size_t k, s64 ms) {
            if (cur.size() <= k) cur.resize(k + 1, -1);
            cur[k] = ms, held = ms, since = 0;
            if (rival) return;
            gap.reset(), gap_since = 0;
            if (k < best.size() && best[k] >= 0) gap = ms - best[k];
        }
        // A gap to another car at a line: behind it above 0, ahead below.
        void versus(s64 ms) { gap = ms, gap_since = 0; }
        void lap(s64 ms) {
            held = ms, since = 0;
            if (!rival) gap.reset(), gap_since = 0;
            if (best_lap >= 0 && !rival) gap = ms - best_lap;
            if (best_lap < 0 || ms < best_lap) best_lap = ms, best = cur;
            cur.clear();
        }
    };
    // The Extra's lap_held_ms, split_gap_ms and logo from `t` (its seconds on by `dt`).
    void time_splits(SplitTiming& t, float dt, Extra& e) const;
    // Over the picture: `page` the 640 x 480 page's pixel in the renderer's units, `x0` its left.
    void draw(SDL_Renderer* r, float x0, float page, const HudState& s, const Extra& e) const;
    // The race's pause in the list's menus' look over the picture dimmed: its title, then OPTIONS (dimmed unless
    // `options`), the ghost's reset (dimmed, if it has words), QUIT RACE; `cursor` 0 on OPTIONS, 1 on QUIT RACE.
    void draw_pause(SDL_Renderer* r, float x0, float page, float width, float height, int cursor, bool options, float clock,
                    bool reset = false) const; // (cursor: 0 the options, 2 the reset (with `reset`), 1 the quit item)
    // A page of the pause in the same look: its title and items (each its words; dimmed unless `on`), `cursor` the item
    // under the cursor.
    struct ListItem {
        std::string words;
        bool on = true;
    };
    void draw_list(SDL_Renderer* r, float x0, float page, float width, float height, const std::string& title, const std::vector<ListItem>& items,
                   int cursor, float clock) const;
    const db::ModRaceHud& words() const { return hud_; }
    // The two red lines of a hit (`head`, then the penalty's word), at `a`.
    void draw_penalty(SDL_Renderer* r, float x0, float page, const std::string& head, float a) const;

private:
    void text(SDL_Renderer* r, const PictureFont& f, const std::string& t, float x, float y, float page, SDL_FColor c) const;
    void draw_map(SDL_Renderer* r, float x0, float page, const HudState& s, const Extra& e, float a) const;
    // The map's line and marks in page units, for the road they were made from.
    struct Map {
        const course::Runway* road = nullptr;
        size_t splits = 0;
        float min_x = 0, max_z = 0, left = 0;
        std::vector<SDL_FPoint> line, marks; // (marks: the start line's, then the split points')
    };
    mutable Map map_;
    void picture(SDL_Renderer* r, SDL_Texture* t, float cx, float cy, float page, float a) const;

    db::ModRaceHud hud_;
    PictureFont font_, figures_, odometer_, message_, pause_font_;
    std::shared_ptr<const db::ModEventList::Home> home_;
    SDL_Texture* dial_ = nullptr;
    SDL_Texture* count_[4] = {nullptr, nullptr, nullptr, nullptr}; // 3, 2, 1, go
    SDL_Texture* logo_ = nullptr;                                  // split_logo
    bool loaded_ = false;
};

} // namespace gt4r
