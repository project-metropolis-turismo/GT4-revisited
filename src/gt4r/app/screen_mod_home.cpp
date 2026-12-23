// Ours: a mod events list's home page ([home], formats/db/mod_quick_events.h), opened by Start on its front page
// (app/screen_mod_front.cpp). Its picture (darkened by `dim`) brightened in, a tab with its title at the top left, its
// items one under another in their picture font, and beside them the help text of the item the cursor is on (a yellow
// first line, then the text wrapped and centred). The items in item_color (else white under the cursor, grey else),
// each with its shadow (item_shadow). The one under the cursor drawn anew cursor_rate times a second: stretched about its
// centre by sizes picked at random each time (cursor_stretch), a backing just behind it as stretched (cursor_backing),
// and behind those its layers (cursor_layer), each stretched by its own random sizes. Up and Down move, Cross opens (the
// list's chapters (their pages, app/screen_mod_chapters.cpp, if it has them), its garage (its page,
// app/screen_mod_garage.cpp, if it has one), its options (app/screen_mod_options.cpp), or back); a new help text waits help_delay, then brightens in over help_fade, with its
// shadow (help_shadow).
// Triangle goes back to the front page. The list's music (menu_music) plays here and on the pages it opens.

#include "gt4r/app/app.h"
#include "gt4r/app/mod_menu_draw.h"
#include "gt4r/app/picture_font.h"

#include "audio/audio_engine.h"
#include "base/log.h"
#include "gt4r/audio/app_sound.h"
#include "gt4r/audio/sound_driver.h"
#include "gt4r/formats/db/mod_quick_events.h"
#include "gt4r/race/scenery_lists.h"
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
    bool wipes_in() const override { return true; } // (the sideways wipe as the page comes up)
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
            if (l.file == list_ && l.home)
                home_ = *l.home, garage_page_ = l.garage_page.has_value() && l.garage_slots > 0, chapters_page_ = l.chapters_page.has_value() && !l.chapters.empty(),
                options_page_ = l.options_page.has_value();
        // The list's options while its pages are open (F7's switch as it was once they are left).
        lists_before_ = race::scenery_lists_on.load();
        if (options_page_) apply_mod_options(app, list_);
        if (!home_.picture.empty()) picture_ = load_mod_png(app.renderer(), *vfs, home_.picture, SDL_SCALEMODE_LINEAR);
        if (!home_.item_font.empty() && items_font_.load(app.renderer(), *vfs, home_.item_font) && home_.item_scale > 0)
            items_font_.set_scale(home_.item_scale);
        if (!home_.help_font.empty()) help_font_.load(app.renderer(), *vfs, home_.help_font);
        LOG_INFO("Home page of %s: %zu items, picture %s", list_.c_str(), home_.items.size(), picture_ ? home_.picture.c_str() : "none");
    }
    ~ModHomeScreen() override {
        if (picture_) SDL_DestroyTexture(picture_);
        if (options_page_) race::scenery_lists_on = lists_before_;
    }

    bool follows_aspect() const override { return true; }
    gt3r::TouchLayout touch_layout() const override { return gt3r::TouchLayout::Menu; } // (read by the pad, as the game's menus)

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
            if (to == "garage" && garage_page_) return app.push(make_mod_garage_screen(app, list_, music_));
            if (to == "events" && chapters_page_) return app.push(make_mod_chapters_screen(app, list_, music_));
            if (to == "options") {
                if (options_page_) app.push(make_mod_options_screen(app, list_, music_));
                return;
            }
            app.push(make_mod_list_screen(app, list_, music_, to == "garage"));
        }
    }

    void render(App&, Ui& ui) override {
        SDL_Renderer* r = app_.renderer();
        const float px = float(Ui::kHeight) / 480.0f, x0 = (ui.width() - 640 * px) / 2;
        const float fade = std::clamp(in_ / kFadeIn, 0.0f, 1.0f);
        // (after a page change: its items first, on black)
        const float level = mod_menu::content_level(fade), back = mod_menu::backdrop_level(fade);
        ui.fill(0, 0, ui.width(), Ui::kHeight, {0, 0, 0});
        if (picture_) {
            const float c = back * (1 - home_.dim);
            SDL_SetTextureColorModFloat(picture_, c, c, c);
            const SDL_FRect dst{x0, 0, 640 * px, 480 * px};
            SDL_RenderTexture(r, picture_, nullptr, &dst);
        }
        mod_menu::draw_tab(ui, r, help_font_, home_.title, x0, px, level, clock_);
        // The items; the one under the cursor stretched, backed and layered.
        for (size_t i = 0; i < home_.items.size(); ++i)
            mod_menu::draw_item(r, items_font_, home_, home_.items[i].label, x0 + float(home_.item_x) * px, float(home_.item_y + int(i) * home_.item_step) * px,
                                px, level, int(i) == cursor_, clock_);
        // The help text of the item under the cursor.
        if (cursor_ < int(home_.items.size())) {
            const db::ModEventList::HomeItem& it = home_.items[size_t(cursor_)];
            mod_menu::draw_help(r, help_font_, home_, it.help_title, it.help, x0, px, level, help_since_);
        }
    }

private:
    App& app_;
    std::string list_, music_;
    db::ModEventList::Home home_;
    SDL_Texture* picture_ = nullptr;
    PictureFont items_font_, help_font_;
    bool garage_page_ = false;   // the list's garage has a page of its own ([garage_page])
    bool chapters_page_ = false; // its chapters have ([chapters_page])
    bool options_page_ = false;  // its options ([options_page])
    bool lists_before_ = true;   // F7's switch as the page opened
    int cursor_ = 0;
    float in_ = 0, clock_ = 0, help_since_ = 0;
};

} // namespace

std::unique_ptr<Screen> make_mod_home_screen(App& app, const std::string& list, const std::string& music) {
    return std::make_unique<ModHomeScreen>(app, list, music);
}

} // namespace gt4r
