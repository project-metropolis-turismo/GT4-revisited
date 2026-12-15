#include "gt4r/app/mod_race_hud.h"

#include "base/config.h"
#include "vfs/vfs.h"

#include <algorithm>
#include <array>
#include <cmath>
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
    for (SDL_Texture* t : count_)
        if (t) SDL_DestroyTexture(t);
}

void ModRaceHudDrawer::load(SDL_Renderer* r, gt3r::Vfs& vfs, const db::ModRaceHud& hud) {
    hud_ = hud;
    const auto png = [&](const std::string& path) -> SDL_Texture* {
        return !path.empty() && vfs.exists(path) ? load_mod_png(r, vfs, path, SDL_SCALEMODE_LINEAR) : nullptr;
    };
    dial_ = png(hud.dial);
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
        text(r, font_, hud_.this_lap, X(hud_.label_x), Y(hud_.this_lap_y), page, grey);
        text(r, figures_, s.lap_ms >= 0 ? clock_text(s.lap_ms) : hud_.none, X(hud_.label_x), Y(hud_.lap_time_y), page, pale);
        if (e.target_ms > 0) {
            right(font_, hud_.target, hud_.right_x, hud_.target_y, grey);
            right(figures_, clock_text(e.target_ms), hud_.right_x, hud_.target_value_y, grey);
        }
        if (s.best_ms > 0) {
            right(font_, hud_.fastest, hud_.right_x, hud_.fastest_y, grey);
            right(figures_, clock_text(s.best_ms), hud_.right_x, hud_.fastest_value_y, grey);
        }
    }
    // The lap count, once the line is crossed.
    if (s.show_lap && !s.no_lap && s.laps > 0 && s.lap >= 1 && s.lap_ms >= 0)
        text(r, font_, two_numbers(hud_.lap, std::min(s.lap, s.laps), s.laps), X(hud_.lap_x), Y(hud_.lap_y), page, grey);

    if (s.show_meter) {
        // The dial, its needle: the revolutions with the car's red line at red_value of the dial's figures.
        if (dial_) {
            float w = 0, h = 0;
            SDL_GetTextureSize(dial_, &w, &h);
            SDL_SetTextureColorModFloat(dial_, 1, 1, 1), SDL_SetTextureAlphaModFloat(dial_, a);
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
        // The gear and the speed.
        std::vector<std::string> gears;
        for (std::string_view t : gt3r::split(hud_.gears, ',')) gears.emplace_back(gt3r::trim(t));
        const std::string gear = s.gear < 0 ? hud_.reverse : s.gear == 0 ? hud_.neutral
                                 : size_t(s.gear) <= gears.size() ? gears[size_t(s.gear - 1)] : std::to_string(s.gear);
        text(r, figures_, gear, X(hud_.gear_x), Y(hud_.gear_y), page, grey);
        char sp[32];
        std::snprintf(sp, sizeof sp, "%d ", int(std::lround(std::fabs(s.speed) * hud_.speed_k)));
        right(figures_, sp + hud_.unit, hud_.speed_right, hud_.speed_y, grey);
    }

    // The middle: the start's count as its pictures, any other message in the display's font.
    if (!s.message.empty() && s.message_opacity > 0) {
        const float ma = std::clamp(s.message_opacity, 0.0f, 1.0f) * a;
        const int k = s.message == "3" ? 0 : s.message == "2" ? 1 : s.message == "1" ? 2 : s.message == "START" || s.message == "GO" ? 3 : -1;
        if (k >= 0 && count_[k]) picture(r, count_[k], X(hud_.count_x), Y(hud_.count_y), page, ma);
        else if (message_.ok()) text(r, message_, s.message, X(hud_.message_x) - message_.width(s.message, page) / 2, Y(hud_.count_y), page, {g, g, g, ma});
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
