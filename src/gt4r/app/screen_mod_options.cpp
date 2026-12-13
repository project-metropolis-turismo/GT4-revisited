// Ours: a mod events list's options page ([options_page], formats/db/mod_quick_events.h), opened by a home item `opens =
// options`: its picture (else the home page's), the tab, each option's label in the items' font with its values beside it
// (the one chosen bright, the others dimmed; a value not made yet dimmed further and never chosen), Back under them, and
// the help text of the item under the cursor, as the home page draws them. Up and Down move, Left and Right (or Cross)
// change the option under the cursor, Cross on Back or Triangle returns. The options are kept for the list in config.ini
// ([quickrace_mod_options] <list>#scenery = lists | all, <list>#hud = gt4 | own) and applied at once.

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
    ModOptionsScreen(App& app, std::string list, std::string music) : app_(app), list_(std::move(list)), music_(std::move(music)) {
        gt3r::Vfs* vfs = app.vfs();
        if (const std::optional<db::ModEventList> l = read_list(app, list_)) {
            if (l->home) home_ = *l->home;
            if (l->options_page) page_ = *l->options_page;
        }
        if (!vfs) return;
        const std::string pic = page_.picture.empty() ? home_.picture : page_.picture;
        if (!pic.empty()) picture_ = load_mod_png(app.renderer(), *vfs, pic, SDL_SCALEMODE_LINEAR);
        if (!home_.item_font.empty() && items_font_.load(app.renderer(), *vfs, home_.item_font) && home_.item_scale > 0)
            items_font_.set_scale(home_.item_scale);
        if (!home_.help_font.empty()) help_font_.load(app.renderer(), *vfs, home_.help_font);
        all_scenery_ = app.config().get(kOptionsSection, list_ + "#scenery").value_or("lists") == "all";
    }
    ~ModOptionsScreen() override {
        if (picture_) SDL_DestroyTexture(picture_);
    }

    bool follows_aspect() const override { return true; }

    void update(App& app, double dt) override {
        if (!music_.empty() && !app.audio().music_playing() && !app.audio().play_music_file(music_, true, audio::stream_request(kMusicLevel)))
            music_.clear();
        in_ = std::min(kFadeIn, in_ + float(dt));
        clock_ += float(dt), help_since_ += float(dt);
        const auto beep = [&](const char* s) {
            if (audio::AppSound* sound = app.sound()) sound->menu().play(s);
        };
        if (app.menu().pressed(PadButton::Triangle)) return beep("cancel"), app.pop();
        const int was = cursor_;
        if (app.menu().pressed(PadButton::Up)) cursor_ = (cursor_ + kItems - 1) % kItems, beep("cursor");
        if (app.menu().pressed(PadButton::Down)) cursor_ = (cursor_ + 1) % kItems, beep("cursor");
        if (cursor_ != was) help_since_ = 0;
        const bool change = app.menu().pressed(PadButton::Left) || app.menu().pressed(PadButton::Right) ||
                            (cursor_ != kBack && (app.menu().pressed(PadButton::Cross) || app.menu().pressed(PadButton::Start)));
        if (cursor_ == kBack && (app.menu().pressed(PadButton::Cross) || app.menu().pressed(PadButton::Start))) return beep("ok"), app.pop();
        if (!change) return;
        if (cursor_ == kScenery) {
            all_scenery_ = !all_scenery_;
            app.config().set(kOptionsSection, list_ + "#scenery", all_scenery_ ? "all" : "lists");
            app.save_config();
            apply_mod_options(app, list_);
            beep("cursor");
        }
        if (cursor_ == kHud) beep("disable"); // (only the game's own HUD so far: the list's own is not made yet)
    }

    void render(App&, Ui& ui) override {
        SDL_Renderer* r = app_.renderer();
        const float px = float(Ui::kHeight) / 480.0f, x0 = (ui.width() - 640 * px) / 2;
        const float level = std::clamp(in_ / kFadeIn, 0.0f, 1.0f);
        ui.fill(0, 0, ui.width(), Ui::kHeight, {0, 0, 0});
        if (picture_) {
            const float c = level * (1 - (page_.dim >= 0 ? page_.dim : home_.dim));
            SDL_SetTextureColorModFloat(picture_, c, c, c);
            const SDL_FRect dst{x0, 0, 640 * px, 480 * px};
            SDL_RenderTexture(r, picture_, nullptr, &dst);
        }
        mod_menu::draw_tab(ui, r, help_font_, page_.title, x0, px, level, clock_);
        const auto X = [&](int v) { return x0 + float(v) * px; };
        const auto Y = [&](int i) { return float(page_.item_y + i * page_.item_step) * px; };
        // An option: its label (shaken under the cursor), its values beside it, the chosen one bright.
        const auto option = [&](int i, const std::string& label, const std::string& a, const std::string& b, int chosen, bool b_made) {
            mod_menu::draw_item(r, items_font_, home_, label, X(page_.item_x), Y(i), px, level, cursor_ == i, clock_);
            mod_menu::draw_item(r, items_font_, home_, a, X(page_.value_x), Y(i), px, level, false, clock_, chosen != 0);
            mod_menu::draw_item(r, items_font_, home_, b, X(page_.value_x + page_.value_step), Y(i), px, b_made ? level : level * 0.45f, false, clock_,
                                chosen != 1);
        };
        option(kScenery, page_.scenery, page_.scenery_lists, page_.scenery_all, all_scenery_ ? 1 : 0, true);
        option(kHud, page_.hud, page_.hud_gt4, page_.hud_own, 0, false);
        mod_menu::draw_item(r, items_font_, home_, page_.back, X(page_.item_x), Y(kBack) + float(page_.item_step / 2) * px, px, level, cursor_ == kBack,
                            clock_);
        const std::string& help = cursor_ == kScenery ? page_.help_scenery : cursor_ == kHud ? page_.help_hud : page_.help_back;
        mod_menu::draw_help(r, help_font_, home_, page_.help_title, help, x0, px, level, help_since_);
    }

private:
    static constexpr int kScenery = 0, kHud = 1, kBack = 2, kItems = 3;
    App& app_;
    std::string list_, music_;
    db::ModEventList::Home home_;
    db::ModEventList::OptionsPage page_;
    SDL_Texture* picture_ = nullptr;
    PictureFont items_font_, help_font_;
    bool all_scenery_ = false;
    int cursor_ = 0;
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
