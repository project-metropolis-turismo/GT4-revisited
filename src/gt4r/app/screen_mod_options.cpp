// Ours: a mod events list's options page ([options_page], formats/db/mod_quick_events.h), opened by a home item `opens =
// options`: its picture (else the home page's), the tab, a table of dark see-through rows framed in a lighter line, each an
// option's words, " - " and its value in the items' font (a value not made yet dimmed), Back its last row, and the help
// text of the row under the cursor. Up and Down move; Cross on an option picks it: its value shaken instead of its words,
// the arrows then go through its values, Cross keeps the one shown (a value not made yet: refused) and Triangle puts the
// one before back. Cross on Back or Triangle returns. The options are kept for the list in config.ini
// ([quickrace_mod_options] <list>#scenery = lists | all, <list>#hud = gt4 | own | gt4_grey) and applied once kept.

#include "gt4r/app/app.h"
#include "gt4r/app/mod_menu_draw.h"
#include "gt4r/app/picture_font.h"

#include "audio/audio_engine.h"
#include "base/config.h"
#include "base/log.h"
#include "gt4r/audio/app_sound.h"
#include "gt4r/formats/db/mod_quick_events.h"
#include "gt4r/race/scenery_lists.h"
#include "vfs/vfs.h"

#include <SDL3/SDL_render.h>

#include <algorithm>

namespace gt4r {

namespace {

constexpr const char* kOptionsSection = "quickrace_mod_options";
constexpr float kFadeIn = 0.35f;
constexpr float kMusicLevel = 115.0f / 128.0f;

std::optional<db::ModEventList> read_list(App& app, const std::string& list) {
    gt3r::Vfs* vfs = app.vfs();
    if (!vfs) return std::nullopt;
    for (db::ModEventList& l : db::read_mod_events(
             [vfs](const std::string& dir) { return vfs->list_dir(dir); },
             [vfs](const std::string& path) -> std::optional<std::string> {
                 const std::optional<Bytes> b = vfs->read(path);
                 if (!b) return std::nullopt;
                 return std::string(b->begin(), b->end());
             }))
        if (l.file == list) return std::move(l);
    return std::nullopt;
}

class ModOptionsScreen : public Screen {
public:
    bool wipes_in() const override { return true; } // (the sideways wipe as the page comes up)
    ModOptionsScreen(App& app, std::string list, std::string music) : app_(app), list_(std::move(list)), music_(std::move(music)) {
        gt3r::Vfs* vfs = app.vfs();
        if (const std::optional<db::ModEventList> l = read_list(app, list_)) {
            if (l->home) home_ = *l->home;
            if (l->options_page) page_ = *l->options_page;
            own_hud_ = l->race_hud.has_value();
        }
        if (!vfs) return;
        const std::string pic = page_.picture.empty() ? home_.picture : page_.picture;
        if (!pic.empty()) picture_ = load_mod_png(app.renderer(), *vfs, pic, SDL_SCALEMODE_LINEAR);
        if (!home_.item_font.empty() && items_font_.load(app.renderer(), *vfs, home_.item_font) && home_.item_scale > 0)
            items_font_.set_scale(home_.item_scale);
        if (!home_.help_font.empty()) help_font_.load(app.renderer(), *vfs, home_.help_font);
        scenery_ = app.config().get(kOptionsSection, list_ + "#scenery").value_or("lists") == "all" ? 1 : 0;
        const std::string hud = app.config().get(kOptionsSection, list_ + "#hud").value_or("own"); // (the list's own: by default)
        hud_ = hud == "gt4_grey" ? 2 : own_hud_ && hud == "own" ? 1 : 0;
    }
    ~ModOptionsScreen() override {
        if (picture_) SDL_DestroyTexture(picture_);
    }

    bool follows_aspect() const override { return true; }
    gt3r::TouchLayout touch_layout() const override { return gt3r::TouchLayout::Menu; } // (read by the pad, as the game's menus)

    void update(App& app, double dt) override {
        if (!music_.empty() && !app.audio().music_playing() && !app.audio().play_music_file(music_, true, audio::stream_request(kMusicLevel)))
            music_.clear();
        in_ = std::min(kFadeIn, in_ + float(dt));
        clock_ += float(dt), help_since_ += float(dt);
        const auto beep = [&](const char* s) {
            if (audio::AppSound* sound = app.sound()) sound->menu().play(s);
        };
        const auto pressed = [&](PadButton b) { return app.menu().pressed(b); };
        const bool ok = pressed(PadButton::Cross) || pressed(PadButton::Start);
        if (editing_) {
            // The value: the arrows go through it, Cross keeps it, Triangle puts the one before back.
            if (pressed(PadButton::Triangle)) return value(cursor_) = before_, editing_ = false, beep("cancel");
            if (ok) {
                if (!made(cursor_, value(cursor_))) return beep("disable");
                editing_ = false;
                keep(app);
                return beep("ok");
            }
            const int step = (pressed(PadButton::Right) || pressed(PadButton::Down)) - (pressed(PadButton::Left) || pressed(PadButton::Up));
            const int n = cursor_ == kHud ? 3 : 2;
            if (step) value(cursor_) = (value(cursor_) + step + n) % n, beep("cursor");
            return;
        }
        if (pressed(PadButton::Triangle)) return beep("cancel"), app.pop();
        const int was = cursor_;
        if (pressed(PadButton::Up)) cursor_ = (cursor_ + kItems - 1) % kItems, beep("cursor");
        if (pressed(PadButton::Down)) cursor_ = (cursor_ + 1) % kItems, beep("cursor");
        if (cursor_ != was) help_since_ = 0;
        if (!ok) return;
        if (cursor_ == kBack) return beep("ok"), app.pop();
        before_ = value(cursor_), editing_ = true;
        beep("ok");
    }

    void render(App&, Ui& ui) override {
        SDL_Renderer* r = app_.renderer();
        const float px = float(Ui::kHeight) / 480.0f, x0 = (ui.width() - 640 * px) / 2;
        const float fade = std::clamp(in_ / kFadeIn, 0.0f, 1.0f);
        // (after a page change: its items first, on black)
        const float level = mod_menu::content_level(fade), back = mod_menu::backdrop_level(fade);
        ui.fill(0, 0, ui.width(), Ui::kHeight, {0, 0, 0});
        if (picture_) {
            const float c = back * (1 - (page_.dim >= 0 ? page_.dim : home_.dim));
            SDL_SetTextureColorModFloat(picture_, c, c, c);
            const SDL_FRect dst{x0, 0, 640 * px, 480 * px};
            SDL_RenderTexture(r, picture_, nullptr, &dst);
        }
        mod_menu::draw_tab(ui, r, help_font_, page_.title, x0, px, level, clock_);
        // The table: its rows see-through, a lighter line round it and between its rows, its corners cut.
        const float tx = x0 + float(page_.table_x) * px, ty = float(page_.table_y) * px, tw = float(page_.table_width) * px,
                    rh = float(page_.row_height) * px, th = rh * kItems;
        const Color fill{42, 75, 82, u8(102 * level)}, edge{82, 117, 142, u8(102 * level)};
        ui.fill(tx + px, ty + px, tw - 2 * px, th - 2 * px, fill);
        ui.fill(tx + 2 * px, ty, tw - 4 * px, px, edge);
        ui.fill(tx + 2 * px, ty + th - px, tw - 4 * px, px, edge);
        ui.fill(tx, ty + 2 * px, px, th - 4 * px, edge);
        ui.fill(tx + tw - px, ty + 2 * px, px, th - 4 * px, edge);
        for (const float cx : {tx + px, tx + tw - 2 * px})
            for (const float cy : {ty + px, ty + th - 2 * px}) ui.fill(cx, cy, px, px, edge);
        for (int i = 1; i < kItems; ++i) ui.fill(tx + px, ty + rh * float(i) - px / 2, tw - 2 * px, px, edge);
        // A row: its words (shaken under the cursor), then " - " and its value (shaken instead while it is being changed).
        const float fp = px * page_.row_scale, fh = items_font_.ok() ? items_font_.height() * fp : 0;
        const auto row = [&](int i, const std::string& words, const std::string* shown, bool shown_made) {
            // (text_y: the capitals' top that far down the row, the items' font's capitals 2 of its pixels down its line)
            const float x = x0 + float(page_.text_x) * px,
                        y = page_.text_y >= 0 ? ty + rh * float(i) + page_.text_y * px - 2 * items_font_.scale() * fp : ty + rh * float(i) + (rh - fh) / 2;
            const bool under = cursor_ == i;
            mod_menu::draw_item(r, items_font_, home_, words, x, y, fp, level, under && !editing_, clock_);
            if (!shown) return;
            const std::string dash = " - ";
            const float vx = x + items_font_.width(words, fp);
            // (the dash and the value dimmer than the words, as long as the value is not being changed)
            mod_menu::draw_item(r, items_font_, home_, dash, vx, y, fp, level, false, clock_, true);
            mod_menu::draw_item(r, items_font_, home_, *shown, vx + items_font_.width(dash, fp), y, fp, level, under && editing_, clock_,
                                !(under && editing_) || !shown_made);
        };
        const std::string* scenery[] = {&page_.scenery_lists, &page_.scenery_all};
        const std::string* hud[] = {&page_.hud_gt4, &page_.hud_own, &page_.hud_gt4_grey};
        row(kScenery, page_.scenery, scenery[scenery_], true);
        row(kHud, page_.hud, hud[hud_], made(kHud, hud_));
        row(kBack, page_.back, nullptr, true);
        db::ModEventList::Home help = home_;
        if (page_.help_x >= 0) help.help_x = page_.help_x;
        if (page_.help_y >= 0) help.help_y = page_.help_y;
        if (page_.help_width >= 0) help.help_width = page_.help_width;
        const std::string& text = cursor_ == kScenery ? page_.help_scenery : cursor_ == kHud ? page_.help_hud : page_.help_back;
        mod_menu::draw_help(r, help_font_, help, page_.help_title, text, x0, px, level, help_since_);
    }

private:
    static constexpr int kScenery = 0, kHud = 1, kBack = 2, kItems = 3;
    App& app_;
    std::string list_, music_;
    db::ModEventList::Home home_;
    db::ModEventList::OptionsPage page_;
    SDL_Texture* picture_ = nullptr;
    PictureFont items_font_, help_font_;
    int scenery_ = 0, hud_ = 0; // (scenery: 0 the lists, 1 all; hud: 0 GT4's, 1 the list's own, 2 GT4's in the list's grey)
    bool own_hud_ = false;      // (the list has its own: [race_hud])
    int cursor_ = 0, before_ = 0;
    bool editing_ = false;

    int& value(int item) { return item == kHud ? hud_ : scenery_; }
    bool made(int item, int v) const { return item != kHud || v != 1 || own_hud_; } // (the list's own HUD: with its [race_hud])
    // The value kept: saved for the list and applied.
    void keep(App& app) {
        app.config().set(kOptionsSection, list_ + "#scenery", scenery_ ? "all" : "lists");
        app.config().set(kOptionsSection, list_ + "#hud", hud_ == 2 ? "gt4_grey" : hud_ ? "own" : "gt4");
        app.save_config();
        apply_mod_options(app, list_);
    }
    float in_ = 0, clock_ = 0, help_since_ = 0;
};

} // namespace

void apply_mod_options(App& app, const std::string& list) {
    race::scenery_lists_on = app.config().get(kOptionsSection, list + "#scenery").value_or("lists") != "all";
}

std::unique_ptr<Screen> make_mod_options_screen(App& app, const std::string& list, const std::string& music) {
    return std::make_unique<ModOptionsScreen>(app, list, music);
}

} // namespace gt4r
