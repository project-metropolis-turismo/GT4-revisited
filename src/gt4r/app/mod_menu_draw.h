#pragma once

// Ours: what a mod events list's home and garage pages draw alike ([home], formats/db/mod_quick_events.h): the tab at the top
// left, an item in the items' picture font (the one under the cursor stretched, backed and layered, drawn anew
// cursor_rate times a second), and the help text by the cursor (a gold first line, then the text wrapped and centred),
// brightened in help_delay after the cursor brought it.

#include "gt4r/app/picture_font.h"
#include "gt4r/app/app.h"
#include "gt4r/formats/db/mod_quick_events.h"
#include "vfs/vfs.h"

#include <SDL3/SDL_render.h>

#include <algorithm>
#include <cctype>
#include <string>

namespace gt4r::mod_menu {

// A car's badge of the mod's files (home.car_badges/<label>.png); nullptr, not logged, for a car without one.
inline SDL_Texture* load_car_badge(SDL_Renderer* r, gt3r::Vfs& vfs, const db::ModEventList::Home& home, const std::string& label) {
    if (home.car_badges.empty() || label.empty()) return nullptr;
    const std::string path = home.car_badges + "/" + label + ".png";
    return vfs.exists(path) ? load_mod_png(r, vfs, path, SDL_SCALEMODE_LINEAR) : nullptr;
}

// A car's name without its maker in front, its year ('98) at the end and its notes in brackets: what a badge would say
// ("Peugeot 206 RC '03" -> "206 RC").
inline std::string short_car_name(std::string name, const std::string& maker) {
    const auto lower = [](std::string t) {
        for (char& c : t) c = char(std::tolower(static_cast<unsigned char>(c)));
        return t;
    };
    if (!maker.empty() && name.size() > maker.size() && lower(name.substr(0, maker.size())) == lower(maker) && name[maker.size()] == ' ')
        name.erase(0, maker.size() + 1);
    for (size_t open; (open = name.find(" (")) != std::string::npos;) {
        const size_t close = name.find(')', open);
        if (close == std::string::npos) break;
        name.erase(open, close + 1 - open);
    }
    if (const size_t q = name.rfind(" '"); q != std::string::npos && name.size() - q == 4 && std::isdigit(static_cast<unsigned char>(name[q + 2])))
        name.erase(q);
    return name.empty() ? std::string("?") : name;
}

// 0 .. 1, the same for the same tick and stream.
inline float noise(u32 tick, u32 stream) {
    u32 v = tick * 0x9E3779B1u ^ stream * 0x85EBCA77u;
    v ^= v >> 15, v *= 0x2C1B3C6Du, v ^= v >> 12, v *= 0x297A2D39u, v ^= v >> 15;
    return float(v & 0xFFFFFF) / float(0xFFFFFF);
}

// The copies a greeting is drawn as (the game's welcome, its pages' titles), back to front, redrawn each 1/60 s: 16 faint ones
// stretched about its centre by their own random sizes (-25 .. 24 px wider, -15 .. 14 px taller; four of each opacity 0, 6,
// 12 and 18 %), one at 25 % only taller or shorter (-25 .. 24 px), then itself at 90 % (-5 .. 4 px taller), opened from
// nothing as `fade` goes 0 .. 1. `copy(dw, dh, alpha, open, last)` draws it dw wider and dh taller (page pixels), its height
// times `open`, about its centre; `last` the greeting itself. `seed`: its own randomness (each greeting shakes its own way).
template <class Copy>
void greeting_copies(float clock, u32 seed, float fade, const Copy& copy) {
    if (fade <= 0) return;
    const u32 tick = u32(clock * 60);
    u32 stream = seed * 64;
    const auto pick = [&](int lo, int hi) { return float(lo + std::min(hi - lo, int(noise(tick, ++stream) * float(hi - lo + 1)))); };
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            const float dw = pick(-25, 24), dh = pick(-15, 14);
            copy(dw, dh, float(i) / 5 * 0.3f * fade, 1.0f, false);
        }
    const float w1 = pick(-1, 0), h1 = pick(-25, 24);
    copy(w1, h1, 0.25f * fade, 1.0f, false);
    const float w2 = pick(-1, 0), h2 = pick(-5, 4);
    copy(w2, h2, 0.9f * fade, fade, true);
}

// A line of words as a greeting, centred on cx, its top at y (screen pixels), in colour c (its alpha times the copies'),
// its shadow (page pixels right and down, opacity) under the line itself.
inline void draw_greeting(SDL_Renderer* r, const PictureFont& font, const std::string& text, float cx, float y, float px, SDL_FColor c,
                          float fade, float clock, u32 seed, float shadow_x = 0, float shadow_y = 0, float shadow_a = 0) {
    const float w = font.width(text, px), h = font.height() * px;
    if (!font.ok() || w <= 0 || h <= 0) return;
    const float cy = y + h / 2;
    greeting_copies(clock, seed, fade, [&](float dw, float dh, float a, float open, bool last) {
        const float cw = w + dw * px, ch = (h + dh * px) * open;
        if (cw <= 0 || ch <= 0 || a <= 0) return;
        const float kx = cw / w, ky = ch / h, left = cx - cw / 2, top = cy - ch / 2;
        if (last && shadow_a > 0) font.draw(r, text, left + shadow_x * px, top + shadow_y * px, px, {0, 0, 0, shadow_a * a * c.a}, kx, ky);
        font.draw(r, text, left, top, px, {c.r, c.g, c.b, a * c.a}, kx, ky);
    });
}

// A picture as a greeting over the box (x, y, w, h) (screen pixels), tinted c.
inline void draw_greeting_picture(SDL_Renderer* r, SDL_Texture* t, float x, float y, float w, float h, float px, SDL_FColor c, float fade,
                                  float clock, u32 seed) {
    if (!t || w <= 0 || h <= 0) return;
    const float cx = x + w / 2, cy = y + h / 2;
    greeting_copies(clock, seed, fade, [&](float dw, float dh, float a, float open, bool) {
        const float cw = w + dw * px, ch = (h + dh * px) * open;
        if (cw <= 0 || ch <= 0 || a <= 0) return;
        SDL_SetTextureColorModFloat(t, c.r, c.g, c.b), SDL_SetTextureAlphaModFloat(t, a * c.a);
        const SDL_FRect d{cx - cw / 2, cy - ch / 2, cw, ch};
        SDL_RenderTexture(r, t, nullptr, &d);
    });
}

// The tab with `title` at the page's top left; `x0` the page's left on the screen, `px` its pixels to the screen's. Its
// words shaken as a greeting at the page's `clock` (seconds; below 0: still).
inline void draw_tab(Ui& ui, SDL_Renderer* r, const PictureFont& font, const std::string& title, float x0, float px, float level,
                     float clock = -1) {
    if (title.empty() || !font.ok()) return;
    const float w = font.width(title, px) + 28 * px, h = font.height() * px + 6 * px;
    ui.fill(x0 + 14 * px, 46 * px, w, h, Color{40, 40, 44, u8(200 * level)});
    ui.fill(x0 + 14 * px, 46 * px + h - 2 * px, w, 2 * px, Color{110, 110, 118, u8(220 * level)});
    if (clock < 0) font.draw(r, title, x0 + 28 * px, 49 * px, px, {0.92f, 0.92f, 0.92f, level});
    else draw_greeting(r, font, title, x0 + 28 * px + font.width(title, px) / 2, 49 * px, px, {0.92f, 0.92f, 0.92f, 1}, level, clock, 9);
}

// The copies the item under the cursor is drawn as, back to front: `copy(dw, dh, colour, shadow)` draws it wider by dw and
// taller by dh (page pixels) about its centre in that colour, with its shadow or not; `item` its own colour.
template <class Copy>
void cursor_copies(const db::ModEventList::Home& home, float clock, SDL_FColor item, float level, const Copy& copy, bool coloured = true) {
    // Sizes picked anew each 1/cursor_rate s, each from its own stream.
    const u32 tick = u32(clock * home.cursor_rate);
    u32 stream = 0;
    const auto pick = [&](int lo, int hi) { return float(lo + std::min(hi - lo, int(noise(tick, ++stream) * float(hi - lo + 1)))); };
    const db::ModEventList::HomeLayer& st = home.stretch;
    const float sw = pick(st.w_lo, st.w_hi), sh = pick(st.h_lo, st.h_hi);
    if (home.backing) {
        const db::ModEventList::HomeLayer& b = *home.backing;
        copy(sw, sh, SDL_FColor{b.r, b.g, b.b, b.a * level}, true);
    }
    for (const db::ModEventList::HomeLayer& l : home.layers) {
        const float dw = pick(l.w_lo, l.w_hi), dh = pick(l.h_lo, l.h_hi);
        if (!coloured && !l.item_color) continue; // (`coloured` false: the layers of the items' own colour alone)
        copy(dw, dh, l.item_color ? SDL_FColor{item.r, item.g, item.b, l.a * level} : SDL_FColor{l.r, l.g, l.b, l.a * level}, false);
    }
    copy(sw, sh, item, true);
}

// A picture (an icon) in a w x h box from (x, y) on the screen, as an item: under the cursor drawn as its copies.
inline void draw_picture_item(SDL_Renderer* r, SDL_Texture* t, const db::ModEventList::Home& home, float x, float y, float w, float h, float px,
                              SDL_FColor color, bool under, float clock) {
    if (!t) return;
    const auto copy = [&](float dw, float dh, SDL_FColor c, bool shadow) {
        const SDL_FRect d{x - dw * px / 2, y - dh * px / 2, w + dw * px, h + dh * px};
        if (d.w <= 0 || d.h <= 0) return;
        if (shadow && home.shadow_a > 0) {
            SDL_SetTextureColorModFloat(t, 0, 0, 0), SDL_SetTextureAlphaModFloat(t, home.shadow_a * color.a);
            const SDL_FRect s{d.x + home.shadow_x * px, d.y + home.shadow_y * px, d.w, d.h};
            SDL_RenderTexture(r, t, nullptr, &s);
        }
        SDL_SetTextureColorModFloat(t, c.r, c.g, c.b), SDL_SetTextureAlphaModFloat(t, c.a);
        SDL_RenderTexture(r, t, nullptr, &d);
    };
    if (!under) return copy(0, 0, color, true);
    cursor_copies(home, clock, color, color.a, copy);
}

// An item's label from (x, y) on the screen; `under` the cursor's, `clock` the page's seconds (its layers' draws), `dim`
// one that cannot be chosen, `fit` the widest it may be (screen pixels, 0: any): a longer label made smaller, down to
// kFitSmallest of its size (centred on its line), then narrowed.
constexpr float kFitSmallest = 0.6f;
inline void draw_item(SDL_Renderer* r, const PictureFont& font, const db::ModEventList::Home& home, const std::string& label, float x, float y, float px,
                      float level, bool under, float clock, bool dim = false, float fit = 0) {
    if (!font.ok()) return;
    const float w0 = font.width(label, px), h0 = font.height() * px;
    const float small = fit > 0 && w0 > fit ? std::max(kFitSmallest, fit / w0) : 1;
    const float narrow = fit > 0 && w0 * small > fit ? fit / (w0 * small) : 1; // (its width alone)
    const float w = w0 * small * narrow, h = h0 * small;
    y += (h0 - h) / 2;
    const float g = under ? 1.0f : 0.78f;
    const db::ModEventList::HomeLayer* ic = home.item_color ? &*home.item_color : nullptr;
    const float k = dim ? 0.45f : 1.0f;
    const SDL_FColor item{(ic ? ic->r : g) * k, (ic ? ic->g : g) * k, (ic ? ic->b : g) * k, level};
    // A copy wider by dw and taller by dh (page pixels) about the label's centre, with the shadow if asked.
    const auto copy = [&](float dw, float dh, SDL_FColor c, bool shadow) {
        if (w <= 0 || h <= 0) return;
        const float kx = (w + dw * px) / w * small * narrow, ky = (h + dh * px) / h * small;
        if (kx <= 0 || ky <= 0) return;
        const float left = x - dw * px / 2, top = y - dh * px / 2;
        if (shadow && home.shadow_a > 0)
            font.draw(r, label, left + home.shadow_x * px, top + home.shadow_y * px, px, {0, 0, 0, home.shadow_a * level}, kx, ky);
        font.draw(r, label, left, top, px, c, kx, ky);
    };
    if (!under) return copy(0, 0, item, true);
    cursor_copies(home, clock, item, level, copy);
}

// The help text by the cursor, `since` seconds after the cursor brought it (help_delay, help_fade).
inline void draw_help(SDL_Renderer* r, const PictureFont& font, const db::ModEventList::Home& home, const std::string& title, const std::string& text,
                      float x0, float px, float level, float since) {
    const float shown = since - home.help_delay;
    const float a = level * (home.help_fade > 0 ? std::clamp(shown / home.help_fade, 0.0f, 1.0f) : shown >= 0 ? 1.0f : 0.0f);
    if (!font.ok() || a <= 0 || (title.empty() && text.empty())) return;
    // A line centred on cx, its shadow first.
    const auto line_at = [&](const std::string& l, float cx, float y, SDL_FColor c) {
        const float lx = cx - font.width(l, px) / 2;
        if (home.help_shadow_a > 0)
            font.draw(r, l, lx + home.help_shadow_x * px, y + home.help_shadow_y * px, px, {0, 0, 0, home.help_shadow_a * a});
        font.draw(r, l, lx, y, px, c);
    };
    const float cx = x0 + float(home.help_x) * px, line = (font.height() + 3) * px;
    float y = float(home.help_y) * px;
    if (!title.empty()) {
        line_at(title, cx, y, {1.0f, 0.86f, 0.1f, a});
        y += line;
    }
    for (const std::string& l : font.wrap(text, float(home.help_width) * px, px)) {
        line_at(l, cx, y, {0.9f, 0.9f, 0.9f, a});
        y += line;
    }
}

} // namespace gt4r::mod_menu
