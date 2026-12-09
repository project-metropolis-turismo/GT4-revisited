// Ours: a mod events list's home page ([home], formats/db/mod_events.h), opened by Start on its front page
// (app/screen_mod_front.cpp). Its picture (darkened by `dim`) brightened in, a tab with its title at the top left, its
// items one under another in their picture font, and beside them the help text of the item the cursor is on (a yellow
// first line, then the text wrapped and centred). The items in item_color (else white under the cursor, grey else),
// each with its shadow (item_shadow). The one under the cursor drawn anew cursor_rate times a second: stretched about its
// centre by sizes picked at random each time (cursor_stretch), a backing just behind it as stretched (cursor_backing),
// and behind those its layers (cursor_layer), each stretched by its own random sizes. Up and Down move, Cross opens (the
// list's chapters, its garage, or back); a new help text waits help_delay, then brightens in over help_fade, with its
// shadow (help_shadow).
// Triangle goes back to the front page. The list's music (menu_music) plays here and on the pages it opens.

#include "gt4r/app/app.h"
#include "gt4r/app/picture_font.h"

#include "audio/audio_engine.h"
#include "base/log.h"
#include "gt4r/audio/app_sound.h"
#include "gt4r/audio/sound_driver.h"
#include "gt4r/formats/db/mod_events.h"
#include "vfs/vfs.h"

#include <SDL3/SDL_render.h>

#include <algorithm>
#include <cmath>

namespace gt4r {

namespace {

constexpr float kFadeIn = 0.35f;
constexpr float kMusicLevel = 115.0f / 128.0f;

class ModHomeScreen : public Screen {
public:
    ModHomeScreen(App& app, std::string list, std::string music) : app_(app), list_(std::move(list)), music_(std::move(music)) {
        gt3r::Vfs* vfs = app.vfs();
        if (!vfs) return;
        const std::vector<db::ModEventList> lists = db::read_mod_events(
            [vfs](const std::string& dir) { return vfs->list_dir(dir); },
            [vfs](const std::string& path) -> std::optional<std::string> {
                const std::optional<Bytes> b = vfs->read(path);
                if (!b) return std::nullopt;
                return std::string(b->begin(), b->end());
            });
        for (const db::ModEventList& l : lists)
            if (l.file == list_ && l.home) home_ = *l.home;
        if (!home_.picture.empty()) picture_ = load_mod_png(app.renderer(), *vfs, home_.picture, SDL_SCALEMODE_LINEAR);
        if (!home_.item_font.empty() && items_font_.load(app.renderer(), *vfs, home_.item_font) && home_.item_scale > 0)
            items_font_.set_scale(home_.item_scale);
        if (!home_.help_font.empty()) help_font_.load(app.renderer(), *vfs, home_.help_font);
        LOG_INFO("Home page of %s: %zu items, picture %s", list_.c_str(), home_.items.size(), picture_ ? home_.picture.c_str() : "none");
    }
    ~ModHomeScreen() override {
        if (picture_) SDL_DestroyTexture(picture_);
    }

    bool follows_aspect() const override { return true; }

    void update(App& app, double dt) override {
        if (!music_.empty() && !app.audio().music_playing() && !app.audio().play_music_file(music_, true, audio::stream_request(kMusicLevel)))
            LOG_WARN("Home page: the music %s did not play", music_.c_str()), music_.clear();
        in_ = std::min(kFadeIn, in_ + float(dt));
        clock_ += float(dt);
        help_since_ += float(dt);
        const int n = int(home_.items.size());
        if (n == 0 || app.menu().pressed(PadButton::Triangle)) return app.pop();
        const auto beep = [&](const char* s) {
            if (audio::AppSound* sound = app.sound()) sound->menu().play(s);
        };
        const int was = cursor_;
        if (app.menu().pressed(PadButton::Up)) cursor_ = (cursor_ + n - 1) % n, beep("cursor");
        if (app.menu().pressed(PadButton::Down)) cursor_ = (cursor_ + 1) % n, beep("cursor");
        // A new help text starts over (hidden for help_delay, then brightened in).
        if (cursor_ != was) {
            const db::ModEventList::HomeItem &a = home_.items[size_t(was)], &b = home_.items[size_t(cursor_)];
            if (a.help_title != b.help_title || a.help != b.help) help_since_ = 0;
        }
        if (app.menu().pressed(PadButton::Cross) || app.menu().pressed(PadButton::Start)) {
            const std::string& to = home_.items[size_t(cursor_)].opens;
            beep("ok");
            if (to == "back") return app.pop();
            app.push(make_mod_list_screen(app, list_, music_, to == "garage"));
        }
    }

    void render(App&, Ui& ui) override {
        SDL_Renderer* r = app_.renderer();
        const float px = float(Ui::kHeight) / 480.0f, x0 = (ui.width() - 640 * px) / 2;
        const float level = std::clamp(in_ / kFadeIn, 0.0f, 1.0f);
        ui.fill(0, 0, ui.width(), Ui::kHeight, {0, 0, 0});
        if (picture_) {
            const float c = level * (1 - home_.dim);
            SDL_SetTextureColorModFloat(picture_, c, c, c);
            const SDL_FRect dst{x0, 0, 640 * px, 480 * px};
            SDL_RenderTexture(r, picture_, nullptr, &dst);
        }
        // The tab.
        if (!home_.title.empty() && help_font_.ok()) {
            const float w = help_font_.width(home_.title, px) + 28 * px, h = help_font_.height() * px + 6 * px;
            ui.fill(x0 + 14 * px, 46 * px, w, h, Color{40, 40, 44, u8(200 * level)});
            ui.fill(x0 + 14 * px, 46 * px + h - 2 * px, w, 2 * px, Color{110, 110, 118, u8(220 * level)});
            help_font_.draw(r, home_.title, x0 + 28 * px, 49 * px, px, {0.92f, 0.92f, 0.92f, level});
        }
        // The items; the one under the cursor stretched, backed and layered.
        if (items_font_.ok())
            for (size_t i = 0; i < home_.items.size(); ++i) {
                const std::string& label = home_.items[i].label;
                const float x = x0 + float(home_.item_x) * px, y = float(home_.item_y + int(i) * home_.item_step) * px;
                const float w = items_font_.width(label, px), h = items_font_.height() * px;
                const bool under = int(i) == cursor_;
                const float g = under ? 1.0f : 0.78f;
                const db::ModEventList::HomeLayer* ic = home_.item_color ? &*home_.item_color : nullptr;
                const SDL_FColor item{ic ? ic->r : g, ic ? ic->g : g, ic ? ic->b : g, level};
                // A copy wider by dw and taller by dh (page pixels) about the label's centre, with the shadow if asked.
                const auto copy = [&](float dw, float dh, SDL_FColor c, bool shadow) {
                    if (w <= 0 || h <= 0) return;
                    const float kx = (w + dw * px) / w, ky = (h + dh * px) / h;
                    if (kx <= 0 || ky <= 0) return;
                    const float left = x - dw * px / 2, top = y - dh * px / 2;
                    if (shadow && home_.shadow_a > 0)
                        items_font_.draw(r, label, left + home_.shadow_x * px, top + home_.shadow_y * px, px,
                                         {0, 0, 0, home_.shadow_a * level}, kx, ky);
                    items_font_.draw(r, label, left, top, px, c, kx, ky);
                };
                if (!under) {
                    copy(0, 0, item, true);
                    continue;
                }
                // Sizes picked anew each 1/cursor_rate s, each from its own stream.
                const u32 tick = u32(clock_ * home_.cursor_rate);
                u32 stream = 0;
                const auto pick = [&](int lo, int hi) {
                    return float(lo + std::min(hi - lo, int(noise(tick, ++stream) * float(hi - lo + 1))));
                };
                const db::ModEventList::HomeLayer& st = home_.stretch;
                const float sw = pick(st.w_lo, st.w_hi), sh = pick(st.h_lo, st.h_hi);
                if (home_.backing) {
                    const db::ModEventList::HomeLayer& b = *home_.backing;
                    copy(sw, sh, {b.r, b.g, b.b, b.a * level}, true);
                }
                for (const db::ModEventList::HomeLayer& l : home_.layers) {
                    const float dw = pick(l.w_lo, l.w_hi), dh = pick(l.h_lo, l.h_hi);
                    copy(dw, dh, l.item_color ? SDL_FColor{item.r, item.g, item.b, l.a * level} : SDL_FColor{l.r, l.g, l.b, l.a * level}, false);
                }
                copy(sw, sh, item, true);
            }
        // The help text of the item under the cursor.
        const float shown = help_since_ - home_.help_delay;
        const float help_level = level * (home_.help_fade > 0 ? std::clamp(shown / home_.help_fade, 0.0f, 1.0f) : shown >= 0 ? 1.0f : 0.0f);
        if (help_font_.ok() && cursor_ < int(home_.items.size()) && help_level > 0) {
            const db::ModEventList::HomeItem& it = home_.items[size_t(cursor_)];
            // A line centred on cx, its shadow first.
            const auto line_at = [&](const std::string& l, float cx, float y, SDL_FColor c) {
                const float lx = cx - help_font_.width(l, px) / 2;
                if (home_.help_shadow_a > 0)
                    help_font_.draw(r, l, lx + home_.help_shadow_x * px, y + home_.help_shadow_y * px, px,
                                    {0, 0, 0, home_.help_shadow_a * help_level});
                help_font_.draw(r, l, lx, y, px, c);
            };
            const float cx = x0 + float(home_.help_x) * px, line = (help_font_.height() + 3) * px;
            float y = float(home_.help_y) * px;
            if (!it.help_title.empty()) {
                line_at(it.help_title, cx, y, {1.0f, 0.86f, 0.1f, help_level});
                y += line;
            }
            for (const std::string& l : help_font_.wrap(it.help, float(home_.help_width) * px, px)) {
                line_at(l, cx, y, {0.9f, 0.9f, 0.9f, help_level});
                y += line;
            }
        }
    }

private:
    // 0 .. 1, the same for the same tick and stream.
    static float noise(u32 tick, u32 stream) {
        u32 v = tick * 0x9E3779B1u ^ stream * 0x85EBCA77u;
        v ^= v >> 15, v *= 0x2C1B3C6Du, v ^= v >> 12, v *= 0x297A2D39u, v ^= v >> 15;
        return float(v & 0xFFFFFF) / float(0xFFFFFF);
    }

    App& app_;
    std::string list_, music_;
    db::ModEventList::Home home_;
    SDL_Texture* picture_ = nullptr;
    PictureFont items_font_, help_font_;
    int cursor_ = 0;
    float in_ = 0, clock_ = 0, help_since_ = 0;
};

} // namespace

std::unique_ptr<Screen> make_mod_home_screen(App& app, const std::string& list, const std::string& music) {
    return std::make_unique<ModHomeScreen>(app, list, music);
}

} // namespace gt4r
