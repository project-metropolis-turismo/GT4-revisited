#include "gt4r/app/mod_race_hud.h"

#include "base/config.h"
#include "gt4r/app/mod_menu_draw.h"
#include "vfs/vfs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <vector>

namespace gt4r {

namespace {

constexpr float kPi = 3.14159265f;

// A time as s.mmm, m:ss.mmm from a minute.
std::string clock_text(s64 ms) {
    char b[32];
    if (ms >= 60000) std::snprintf(b, sizeof b, "%lld:%02lld.%03lld", (long long)(ms / 60000), (long long)(ms / 1000 % 60), (long long)(ms % 1000));
    else std::snprintf(b, sizeof b, "%lld.%03lld", (long long)(ms / 1000), (long long)(ms % 1000));
    return b;
}

// `fmt` with its first two "%d" put as a and b (no other conversion read).
std::string two_numbers(std::string fmt, int a, int b) {
    for (int v : {a, b})
        if (const size_t at = fmt.find("%d"); at != std::string::npos) fmt.replace(at, 2, std::to_string(v));
    return fmt;
}

} // namespace

ModRaceHudDrawer::~ModRaceHudDrawer() {
    if (dial_) SDL_DestroyTexture(dial_);
    if (logo_) SDL_DestroyTexture(logo_);
    for (SDL_Texture* t : count_)
        if (t) SDL_DestroyTexture(t);
}

void ModRaceHudDrawer::load(SDL_Renderer* r, gt3r::Vfs& vfs, const db::ModRaceHud& hud, const db::ModEventList* list) {
    hud_ = hud;
    if (list && list->home && !list->home->item_font.empty() && pause_font_.load(r, vfs, list->home->item_font)) {
        home_ = std::make_shared<const db::ModEventList::Home>(*list->home);
        pause_font_.set_scale(hud.pause_scale);
    }
    const auto png = [&](const std::string& path) -> SDL_Texture* {
        return !path.empty() && vfs.exists(path) ? load_mod_png(r, vfs, path, SDL_SCALEMODE_LINEAR) : nullptr;
    };
    dial_ = png(hud.dial);
    logo_ = png(hud.split_logo);
    const std::string* counts[] = {&hud.count_3, &hud.count_2, &hud.count_1, &hud.count_go};
    for (int k = 0; k < 4; ++k) count_[k] = png(*counts[k]);
    if (!hud.font.empty()) font_.load(r, vfs, hud.font), message_.load(r, vfs, hud.font);
    message_.set_scale(message_.scale() * hud.message_scale);
    if (!hud.figures_font.empty()) figures_.load(r, vfs, hud.figures_font);
    if (!hud.odometer_font.empty()) odometer_.load(r, vfs, hud.odometer_font);
    loaded_ = font_.ok() || dial_;
}

void ModRaceHudDrawer::text(SDL_Renderer* r, const PictureFont& f, const std::string& t, float x, float y, float page, SDL_FColor c) const {
    if (!f.ok() || t.empty()) return;
    if (hud_.shadow != 0 && hud_.shadow_alpha > 0)
        f.draw(r, t, x + hud_.shadow * page, y + hud_.shadow * page, page, {0, 0, 0, hud_.shadow_alpha * c.a});
    f.draw(r, t, x, y, page, c);
}

void ModRaceHudDrawer::picture(SDL_Renderer* r, SDL_Texture* t, float cx, float cy, float page, float a) const {
    if (!t || a <= 0) return;
    float w = 0, h = 0;
    SDL_GetTextureSize(t, &w, &h);
    SDL_SetTextureColorModFloat(t, hud_.count_r, hud_.count_g, hud_.count_b), SDL_SetTextureAlphaModFloat(t, a); // (the count's tint)
    const SDL_FRect d{cx - w * page / 2, cy - h * page / 2, w * page, h * page};
    SDL_RenderTexture(r, t, nullptr, &d);
}

// The course's map (MSR's: measured on two routes of the user's captures, the marks' places fitting the routes' gates within half
// a pixel: 0.15 pixel a metre, the route's bounds' bottom left at the same place whatever the route).
void ModRaceHudDrawer::draw_map(SDL_Renderer* r, float x0, float page, const HudState& s, const Extra& e, float a) const {
    if (hud_.map <= 0 || !e.road || e.road->checkpoints.size() < 3) return;
    const std::vector<course::Runway::Checkpoint>& cp = e.road->checkpoints;
    const size_t n_splits = e.splits ? e.splits->size() : 0;
    const float k = hud_.map_scale, left = e.place > 0 && hud_.place > 0 ? hud_.map_x_place : hud_.map_x;
    if (map_.road != e.road || map_.left != left || map_.splits != n_splits) {
        map_ = {};
        map_.road = e.road, map_.splits = n_splits, map_.left = left;
        float min_x = cp[0].middle.x, max_z = cp[0].middle.z;
        for (const course::Runway::Checkpoint& c : cp) min_x = std::min(min_x, c.middle.x), max_z = std::max(max_z, c.middle.z);
        map_.min_x = min_x, map_.max_z = max_z;
        const auto at = [&](float x, float z) { return SDL_FPoint{left + (x - min_x) * k, hud_.map_bottom - (max_z - z) * k}; };
        for (const course::Runway::Checkpoint& c : cp) map_.line.push_back(at(c.middle.x, c.middle.z));
        // a distance's place: between the checkpoints either side of it (their distances rising from the start line)
        const auto place = [&](float v) {
            size_t i = 0;
            while (i + 1 < cp.size() && cp[i + 1].v <= v) ++i;
            const course::Runway::Checkpoint& p = cp[i];
            const course::Runway::Checkpoint& q = cp[(i + 1) % cp.size()];
            const float span = i + 1 < cp.size() ? q.v - p.v : e.road->length - p.v;
            const float t = span > 0 ? std::clamp((v - p.v) / span, 0.0f, 1.0f) : 0.0f;
            return at(p.middle.x + (q.middle.x - p.middle.x) * t, p.middle.z + (q.middle.z - p.middle.z) * t);
        };
        map_.marks.push_back(place(cp[0].v));
        for (size_t i = 0; i < n_splits; ++i) map_.marks.push_back(place((*e.splits)[i]));
    }
    const auto P = [&](SDL_FPoint p) { return SDL_FPoint{x0 + p.x * page, p.y * page}; };
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    // The line: one strip around the loop, its corners mitred (no overlaps darker than the rest).
    const size_t n = map_.line.size();
    const float g = hud_.grey, half = hud_.map_line * page / 2;
    const SDL_FColor lc{g, g, g, hud_.map_alpha * a};
    std::vector<SDL_Vertex> v;
    v.reserve((n + 1) * 2);
    for (size_t i = 0; i <= n; ++i) {
        const SDL_FPoint p = P(map_.line[i % n]), b = P(map_.line[(i + n - 1) % n]), f = P(map_.line[(i + 1) % n]);
        float ax = p.x - b.x, ay = p.y - b.y, bx = f.x - p.x, by = f.y - p.y;
        const float la = std::hypot(ax, ay), lb = std::hypot(bx, by);
        if (la > 0) ax /= la, ay /= la;
        if (lb > 0) bx /= lb, by /= lb;
        float nx = -(ay + by), ny = ax + bx;
        const float ln = std::hypot(nx, ny);
        if (ln < 1e-4f) nx = -ay, ny = ax;
        else nx /= ln, ny /= ln;
        const float cosine = std::max(0.35f, std::fabs(nx * -ay + ny * ax));
        const float d = half / cosine;
        v.push_back({{p.x + nx * d, p.y + ny * d}, lc, {0, 0}});
        v.push_back({{p.x - nx * d, p.y - ny * d}, lc, {0, 0}});
    }
    std::vector<int> idx;
    idx.reserve(n * 6);
    for (int i = 0; i < int(n); ++i) {
        const int o = i * 2;
        idx.insert(idx.end(), {o, o + 1, o + 2, o + 1, o + 3, o + 2});
    }
    SDL_RenderGeometry(r, nullptr, v.data(), int(v.size()), idx.data(), int(idx.size()));
    // The marks: the split points', the start line's over them.
    const float mw = hud_.map_mark_w * page, mh = hud_.map_mark_h * page;
    for (size_t i = map_.marks.size(); i-- > 0;) {
        const SDL_FPoint p = P(map_.marks[i]);
        if (i == 0) SDL_SetRenderDrawColorFloat(r, hud_.map_start_r, hud_.map_start_g, hud_.map_start_b, hud_.map_mark_alpha * a);
        else SDL_SetRenderDrawColorFloat(r, hud_.map_split_r, hud_.map_split_g, hud_.map_split_b, hud_.map_mark_alpha * a);
        const SDL_FRect m{p.x - mw / 2, p.y - mh / 2, mw, mh};
        SDL_RenderFillRect(r, &m);
    }
    // The cars: the others, then the player's (the first) on top.
    const float cw = hud_.map_car * page;
    for (size_t j = s.cars.size(); j-- > 0;) {
        const size_t i = (j + 1) % s.cars.size(); // (1, 2, .., the last, then 0)
        const HudState::Dot& c = s.cars[i];
        const SDL_FPoint p = P({left + (c.x - map_.min_x) * k, hud_.map_bottom - (map_.max_z - c.z) * k});
        const float ck = hud_.map_car_k / 255.0f;
        SDL_SetRenderDrawColorFloat(r, float(c.paint & 0xFF) * ck, float((c.paint >> 8) & 0xFF) * ck, float((c.paint >> 16) & 0xFF) * ck,
                                    hud_.map_car_alpha * a);
        const SDL_FRect m{p.x - cw / 2, p.y - cw / 2, cw, cw};
        SDL_RenderFillRect(r, &m);
    }
}

void ModRaceHudDrawer::time_splits(SplitTiming& t, float dt, Extra& e) const {
    e.rival = t.rival;
    const float period = std::max(0.05f, hud_.split_period);
    if (t.gap_since >= 0) {
        t.gap_since += dt;
        if (t.gap && t.gap_since < hud_.split_blinks * period && std::fmod(t.gap_since, period) < hud_.split_on) e.split_gap_ms = t.gap;
    }
    if (t.since < 0) return;
    t.since += dt;
    const float x = t.since;
    if (x < hud_.split_hold) e.lap_held_ms = t.held;
    const float l = x - hud_.logo_delay, in = std::max(0.01f, hud_.logo_in), out = std::max(0.01f, hud_.logo_out);
    e.logo = l < 0 ? 0 : l < in ? l / in : l < in + hud_.logo_full ? 1 : std::max(0.0f, 1 - (l - in - hud_.logo_full) / out);
}

void ModRaceHudDrawer::draw(SDL_Renderer* r, float x0, float page, const HudState& s, const Extra& e) const {
    const float a = std::clamp(s.opacity, 0.0f, 1.0f);
    if (a <= 0) return;
    const auto X = [&](float v) { return x0 + v * page; };
    const auto Y = [&](float v) { return v * page; };
    const float g = hud_.grey;
    const SDL_FColor grey{g, g, g, a}, pale{g, g, g * 0.83f, a};
    const auto right = [&](const PictureFont& f, const std::string& t, float rx, float y, SDL_FColor c) {
        if (f.ok()) text(r, f, t, X(rx) - f.width(t, page), Y(y), page, c);
    };

    // The top: this lap's time (its dashes before the line), the target, the fastest lap once there is one.
    if (s.show_time) {
        const s64 lap_ms = e.lap_held_ms ? *e.lap_held_ms : s.lap_ms; // (held a while at a split point or the line)
        if (!e.overtaken) {
            text(r, font_, hud_.this_lap, X(hud_.label_x), Y(hud_.this_lap_y), page, grey);
            text(r, figures_, lap_ms >= 0 ? clock_text(lap_ms) : hud_.none, X(hud_.label_x), Y(hud_.lap_time_y), page, pale);
        }
        if (e.overtaken) { // (the cars overtaken over the target)
            right(font_, hud_.overtaken, hud_.right_x, hud_.target_y, grey);
            right(figures_, std::to_string(*e.overtaken) + "/" + std::to_string(e.overtake_target), hud_.right_x, hud_.overtaken_value_y, grey);
        } else if (e.race_best_ms && (e.place > 0 || s.best_ms > 0)) { // (with other cars: the race's fastest lap, the player's best)
            right(font_, hud_.fastest_lap, hud_.right_x, hud_.target_y, grey);
            right(figures_, *e.race_best_ms > 0 ? clock_text(*e.race_best_ms) : hud_.none, hud_.right_x, hud_.target_value_y, grey);
            if (s.best_ms > 0) {
                right(font_, hud_.your_best, hud_.right_x, hud_.fastest_y, grey);
                right(figures_, clock_text(s.best_ms), hud_.right_x, hud_.fastest_value_y, grey);
            }
        } else if (e.target_ms > 0) {
            right(font_, hud_.target, hud_.right_x, hud_.target_y, grey);
            right(figures_, clock_text(e.target_ms), hud_.right_x, hud_.target_value_y, grey);
        }
        if (s.best_ms > 0 && !e.race_best_ms && !e.countdown_ms && !e.overtaken) {
            right(font_, hud_.fastest, hud_.right_x, hud_.fastest_y, grey);
            right(figures_, clock_text(s.best_ms), hud_.right_x, hud_.fastest_value_y, grey);
        }
        // The race's Kudos so far, under the lap's time (its value lit toward white as it changes).
        if (e.kudos && !hud_.kudos.empty()) {
            char k[32];
            std::snprintf(k, sizeof k, "%.1f", double(*e.kudos));
            const float lit = std::clamp(e.kudos_lit, 0.0f, 1.0f), v = g + (1 - g) * lit;
            text(r, font_, hud_.kudos, X(hud_.label_x), Y(hud_.kudos_y), page, grey);
            text(r, figures_, k, X(hud_.label_x), Y(hud_.kudos_value_y), page, SDL_FColor{v, v, v, a});
        }
        // The gap to the fastest lap at the last split point or line: slower in red, faster in blue.
        if (e.split_gap_ms && font_.ok()) {
            const s64 d = *e.split_gap_ms;
            char t[32];
            // (to the fastest lap: slower "+"; to other cars: behind "-", ahead "+", the colours the same)
            std::snprintf(t, sizeof t, "%c%lld.%03lld", (d > 0) != e.rival ? '+' : '-', (long long)(std::llabs(d) / 1000), (long long)(std::llabs(d) % 1000));
            const SDL_FColor c = d > 0 ? SDL_FColor{hud_.split_red_r, hud_.split_red_g, hud_.split_red_b, a}
                                       : SDL_FColor{hud_.split_blue_r, hud_.split_blue_g, hud_.split_blue_b, a};
            text(r, font_, t, X(hud_.split_x) - font_.width(t, page) / 2, Y(hud_.split_y), page, c);
        }
        if (logo_ && e.logo > 0) { // (the timing's picture, at its size, in the display's grey)
            float w = 0, h = 0;
            SDL_GetTextureSize(logo_, &w, &h);
            SDL_SetTextureColorModFloat(logo_, g, g, g), SDL_SetTextureAlphaModFloat(logo_, a * std::clamp(e.logo, 0.0f, 1.0f)); // (in the display's grey)
            const SDL_FRect d{X(hud_.logo_x), Y(hud_.logo_y), w * page, h * page};
            SDL_RenderTexture(r, logo_, nullptr, &d);
        }
    }
    // The place, in its box (the map then further right).
    if (e.place > 0 && hud_.place > 0 && font_.ok()) {
        std::vector<std::string> suffixes;
        for (std::string_view t : gt3r::split(hud_.place_suffixes, ',')) suffixes.emplace_back(gt3r::trim(t));
        const int n = e.place, tens = n % 100;
        const size_t k = tens >= 11 && tens <= 13 ? 3 : n % 10 == 1 ? 0 : n % 10 == 2 ? 1 : n % 10 == 3 ? 2 : 3;
        const std::string number = std::to_string(n), suffix = k < suffixes.size() ? suffixes[k] : std::string();
        const float sx = hud_.place_x + font_.width(number, 1) * hud_.place_kx + hud_.place_suffix_dx;
        const float right_edge = sx + font_.width(suffix, 1) + hud_.place_box_pad;
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColorFloat(r, 0, 0, 0, hud_.place_box_alpha * a);
        const SDL_FRect box{X(hud_.place_box_x), Y(hud_.place_box_y), (right_edge - hud_.place_box_x) * page, hud_.place_box_h * page};
        SDL_RenderFillRect(r, &box);
        font_.draw(r, number, X(hud_.place_x), Y(hud_.place_y), page, grey, hud_.place_kx, hud_.place_ky);
        text(r, font_, suffix, X(sx), Y(hud_.place_suffix_y), page, grey);
    }
    if (s.show_map) draw_map(r, x0, page, s, e, a);
    // The lap count, once the line is crossed.
    if (s.show_lap && !e.overtaken && !s.no_lap && s.laps > 0 && s.lap >= 1 && s.lap_ms >= 0)
        text(r, font_, two_numbers(hud_.lap, std::min(s.lap, s.laps), s.laps), X(hud_.lap_x), Y(hud_.lap_y), page, grey);

    if (s.show_meter) {
        // The dial, its needle: the revolutions with the car's red line at red_value of the dial's figures.
        if (dial_) {
            float w = 0, h = 0;
            SDL_GetTextureSize(dial_, &w, &h);
            SDL_SetTextureColorModFloat(dial_, g, g, g), SDL_SetTextureAlphaModFloat(dial_, a); // (the display's grey: its red too)
            const SDL_FRect d{X(hud_.dial_x), Y(hud_.dial_y), w * page, h * page};
            SDL_RenderTexture(r, dial_, nullptr, &d);
        }
        const float red = s.red_line > 0 ? s.red_line : 7000;
        const float v = std::clamp(s.rpm / red * hud_.red_value, 0.0f, hud_.needle_top * 1.04f);
        const float ang = (hud_.needle_from + v / hud_.needle_top * hud_.needle_sweep) * kPi / 180;
        const float cx = X(hud_.dial_x + hud_.pivot_x), cy = Y(hud_.dial_y + hud_.pivot_y);
        const float dx = std::cos(ang), dy = std::sin(ang), nx = -dy, ny = dx;
        const float tail = hud_.needle_tail * page, len = hud_.needle_length * page, hw = hud_.needle_width * page / 2, tip = 0.5f * page;
        const SDL_FColor redc{0.86f, 0.08f, 0.06f, a};
        const std::array<SDL_Vertex, 4> q{{
            {{cx - dx * tail + nx * hw, cy - dy * tail + ny * hw}, redc, {0, 0}},
            {{cx - dx * tail - nx * hw, cy - dy * tail - ny * hw}, redc, {0, 0}},
            {{cx + dx * len - nx * tip, cy + dy * len - ny * tip}, redc, {0, 0}},
            {{cx + dx * len + nx * tip, cy + dy * len + ny * tip}, redc, {0, 0}},
        }};
        const int idx[6] = {0, 1, 2, 0, 2, 3};
        SDL_RenderGeometry(r, nullptr, q.data(), 4, idx, 6);
        // The odometer: whole units in its dark boxes, the tenths in the light one, rolling as the car runs.
        if (odometer_.ok()) {
            const double units = std::max(0.0, (e.odometer_m + double(std::max(0.0f, s.trip_m))) / double(std::max(1.0f, hud_.mile_m)));
            const long long whole = (long long)std::floor(units);
            const double tenths = (units - double(whole)) * 10;
            char b[16];
            std::snprintf(b, sizeof b, "%05lld", whole % 100000);
            float x = X(hud_.odometer_x);
            const float step = hud_.odometer_step * page, y = Y(hud_.odometer_y);
            for (int k = 0; k < 5; ++k, x += step) odometer_.draw(r, std::string(1, b[k]), x, y, page, {1, 1, 1, a});
            const int d0 = int(tenths) % 10, d1 = (d0 + 1) % 10;
            const float roll = float(tenths - std::floor(tenths)), h = odometer_.height() * page;
            const SDL_Rect clip{int(std::floor(x)), int(std::floor(y)), int(std::ceil(step)) + 1, int(std::ceil(h))};
            SDL_Rect before{};
            const bool clipped = SDL_RenderClipEnabled(r);
            if (clipped) SDL_GetRenderClipRect(r, &before);
            SDL_SetRenderClipRect(r, &clip);
            odometer_.draw(r, std::string(1, char('a' + d0)), x, y - roll * h, page, {1, 1, 1, a});
            odometer_.draw(r, std::string(1, char('a' + d1)), x, y - roll * h + h, page, {1, 1, 1, a});
            SDL_SetRenderClipRect(r, clipped ? &before : nullptr);
        }
        // The time left, above the dial.
        if (e.countdown_ms && font_.ok()) {
            const s64 tenths = std::max<s64>(0, *e.countdown_ms) / 100;
            char t[32];
            if (tenths >= 600) std::snprintf(t, sizeof t, "%lld:%02lld.%lld", (long long)(tenths / 600), (long long)(tenths / 10 % 60), (long long)(tenths % 10));
            else std::snprintf(t, sizeof t, "%lld.%lld", (long long)(tenths / 10), (long long)(tenths % 10));
            float w = 0;
            for (const char* c = t; *c; ++c) w += *c >= '0' && *c <= '9' ? hud_.countdown_digit : hud_.countdown_mark;
            const bool red = tenths < s64(std::lround(hud_.countdown_red_below * 10));
            text(r, font_, t, X(hud_.countdown_x - w / 2), Y(hud_.countdown_y), page,
                 red ? SDL_FColor{hud_.countdown_red_r, hud_.countdown_red_g, hud_.countdown_red_b, a} : SDL_FColor{hud_.countdown_r, hud_.countdown_g, hud_.countdown_b, a});
        }
        // The gear and the speed.
        std::vector<std::string> gears;
        for (std::string_view t : gt3r::split(hud_.gears, ',')) gears.emplace_back(gt3r::trim(t));
        const std::string gear = s.gear < 0 ? hud_.reverse : s.gear == 0 ? hud_.neutral
                                 : size_t(s.gear) <= gears.size() ? gears[size_t(s.gear - 1)] : std::to_string(s.gear);
        // (no shadow under the dial's words: the meter's own figures)
        if (figures_.ok()) {
            figures_.draw(r, gear, X(hud_.gear_x), Y(hud_.gear_y), page, grey);
            char sp[32];
            std::snprintf(sp, sizeof sp, "%d ", int(std::lround(std::fabs(s.speed) * hud_.speed_k)));
            const std::string speed = sp + hud_.unit;
            figures_.draw(r, speed, X(hud_.speed_right) - figures_.width(speed, page), Y(hud_.speed_y), page, grey);
        }
    }

    // The finish (or the time up), a while after the line.
    if (e.finish > 0 && e.finish_t < hud_.finish_hold && font_.ok()) {
        const std::string& t = e.finish == 2 ? hud_.out_of_time : hud_.finish;
        text(r, font_, t, X(hud_.message_x) - font_.width(t, page) / 2, Y(hud_.finish_y), page, grey);
    }
    // The middle: the start's count as its pictures, any other message in the display's font.
    if (!s.message.empty() && s.message_opacity > 0) {
        const float ma = std::clamp(s.message_opacity, 0.0f, 1.0f) * a;
        const int k = s.message == "3" ? 0 : s.message == "2" ? 1 : s.message == "1" ? 2 : s.message == "START" || s.message == "GO" ? 3 : -1;
        if (k >= 0 && count_[k]) picture(r, count_[k], X(hud_.count_x), Y(hud_.count_y), page, ma);
        else if (message_.ok()) text(r, message_, s.message, X(hud_.message_x) - message_.width(s.message, page) / 2, Y(hud_.count_y), page, {g, g, g, ma});
    }
}

void ModRaceHudDrawer::draw_pause(SDL_Renderer* r, float x0, float page, float width, float height, int cursor, bool options,
                                  float clock, bool reset) const {
    if (!has_pause()) return;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColorFloat(r, 0, 0, 0, 0.7f);
    const SDL_FRect all{0, 0, width, height};
    SDL_RenderFillRect(r, &all);
    const float cx = x0 + hud_.message_x * page;
    const float g = 0.67f;
    pause_font_.draw(r, hud_.pause_title, cx - pause_font_.width(hud_.pause_title, page) / 2, hud_.pause_title_y * page, page, {g, g, g, 1});
    struct Item {
        const std::string* words;
        bool on;
        int index;
    };
    std::vector<Item> items{{&hud_.pause_options, options, 0}};
    if (!hud_.pause_reset.empty()) items.push_back({&hud_.pause_reset, reset, 2});
    items.push_back({&hud_.pause_quit, true, 1});
    float y = hud_.pause_y * page;
    for (const Item& it : items) {
        mod_menu::draw_item(r, pause_font_, *home_, *it.words, cx - pause_font_.width(*it.words, page) / 2, y, page, 1, it.on && cursor == it.index, clock,
                            !it.on);
        y += hud_.pause_step * page;
    }
}

void ModRaceHudDrawer::draw_list(SDL_Renderer* r, float x0, float page, float width, float height, const std::string& title,
                                 const std::vector<ListItem>& items, int cursor, float clock) const {
    if (!has_pause()) return;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColorFloat(r, 0, 0, 0, 0.7f);
    const SDL_FRect all{0, 0, width, height};
    SDL_RenderFillRect(r, &all);
    const float cx = x0 + hud_.message_x * page;
    const float g = 0.67f;
    pause_font_.draw(r, title, cx - pause_font_.width(title, page) / 2, hud_.pause_title_y * page, page, {g, g, g, 1});
    float y = hud_.pause_y * page;
    for (size_t i = 0; i < items.size(); ++i) {
        const ListItem& it = items[i];
        mod_menu::draw_item(r, pause_font_, *home_, it.words, cx - pause_font_.width(it.words, page) / 2, y, page, 1, it.on && cursor == int(i), clock, !it.on);
        y += hud_.pause_step * page;
    }
}

void ModRaceHudDrawer::draw_penalty(SDL_Renderer* r, float x0, float page, const std::string& head, float a) const {
    if (!message_.ok() || a <= 0) return;
    const SDL_FColor red{0.75f, 0.19f, 0.19f, a};
    float y = hud_.message_y * page;
    for (const std::string* t : {&head, &hud_.penalty}) {
        if (!t->empty()) text(r, message_, *t, x0 + hud_.message_x * page - message_.width(*t, page) / 2, y, page, red);
        y += hud_.message_step * page;
    }
}

} // namespace gt4r
