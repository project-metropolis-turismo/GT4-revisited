// Ours: a mod events list's garage page ([garage_page], formats/db/mod_quick_events.h), opened from its home page
// (app/screen_mod_home.cpp) by an item that opens the garage. The home page's picture and look (its fonts, its cursor's
// layers, its help text's timing: app/mod_menu_draw.h), a tab with the page's title, a gold line over a panel of the
// garage's slots ([garage] slots), each with its car's name (in the help text's font: every letter and figure) or
// `empty`, and Back under them. The car of the slot under
// the cursor stands beside them in its paint (app/car_preview.h), coming in turned and nearer and settling over
// car_swing, then still or turning (car_spin). Cross on a car makes it the car the list's events are raced in (config.ini
// [quickrace_mod_garage] `<list file>#drive`, marked by a gold bar on its slot; opened to pick it, from an event's page,
// the page closes then); on an empty slot it opens the list's car
// challenges (make_mod_list_screen); on Back, or Triangle, the home page again. The list's music goes on.

#include "gt4r/app/app.h"
#include "gt4r/app/car_picker.h"
#include "gt4r/app/car_preview.h"
#include "gt4r/app/mod_menu_draw.h"
#include "gt4r/app/picture_font.h"

#include "audio/audio_engine.h"
#include "base/log.h"
#include "base/config.h"
#include "gt4r/audio/app_sound.h"
#include "gt4r/audio/sound_driver.h"
#include "gt4r/formats/db/mod_quick_events.h"
#include "vfs/vfs.h"

#include <SDL3/SDL_render.h>

#include <algorithm>
#include <map>
#include <cmath>

namespace gt4r {

namespace {

constexpr float kFadeIn = 0.35f;
constexpr float kMusicLevel = 115.0f / 128.0f;
constexpr const char* kGarageSection = "quickrace_mod_garage"; // (app/screen_quick_race.cpp's)

class ModGarageScreen : public Screen {
public:
    bool wipes_in() const override { return true; } // (the sideways wipe as the page comes up)
    ModGarageScreen(App& app, std::string list, std::string music, bool pick)
        : app_(app), list_(std::move(list)), music_(std::move(music)), pick_(pick), cars_(CarCatalog::of(app)), preview_(app) {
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
            if (l.file == list_) {
                if (l.home) home_ = *l.home;
                if (l.garage_page) page_ = *l.garage_page;
                slots_ = l.garage_slots;
            }
        if (!home_.picture.empty()) picture_ = load_mod_png(app.renderer(), *vfs, home_.picture, SDL_SCALEMODE_LINEAR);
        if (!home_.item_font.empty() && items_font_.load(app.renderer(), *vfs, home_.item_font) && home_.item_scale > 0)
            items_font_.set_scale(home_.item_scale);
        if (!home_.help_font.empty()) help_font_.load(app.renderer(), *vfs, home_.help_font);
        read_garage();
        for (const PickedCar& c : garage_) preview_.prepare(c.label, c.paint);
        LOG_INFO("Garage page of %s: %d slots, %zu cars", list_.c_str(), slots_, garage_.size());
    }
    ~ModGarageScreen() override {
        if (picture_) SDL_DestroyTexture(picture_);
        for (auto& [label, t] : badges_)
            if (t) SDL_DestroyTexture(t);
    }

    bool follows_aspect() const override { return true; }
    gt3r::TouchLayout touch_layout() const override { return gt3r::TouchLayout::Menu; } // (read by the pad, as the game's menus)

    void update(App& app, double dt) override {
        if (!music_.empty() && !app.audio().music_playing() && !app.audio().play_music_file(music_, true, audio::stream_request(kMusicLevel)))
            LOG_WARN("Garage page: the music %s did not play", music_.c_str()), music_.clear();
        in_ = std::min(kFadeIn, in_ + float(dt));
        clock_ += float(dt), help_since_ += float(dt), car_since_ += float(dt);
        // (a car won on the challenges' pages shows when they close)
        if ((refresh_ -= float(dt)) <= 0) read_garage(), refresh_ = 0.5f;
        if (slots_ <= 0 || app.menu().pressed(PadButton::Triangle)) return app.pop();
        const int n = slots_ + 1; // the slots, then Back
        const auto beep = [&](const char* s) {
            if (audio::AppSound* sound = app.sound()) sound->menu().play(s);
        };
        const int was = cursor_;
        if (app.menu().pressed(PadButton::Up)) cursor_ = (cursor_ + n - 1) % n, beep("cursor");
        if (app.menu().pressed(PadButton::Down)) cursor_ = (cursor_ + 1) % n, beep("cursor");
        if (cursor_ != was) {
            if (help_of(was) != help_of(cursor_)) help_since_ = 0;
            car_since_ = 0, car_seen_ = false;
        }
        if (app.menu().pressed(PadButton::Cross) || app.menu().pressed(PadButton::Start)) {
            if (cursor_ == slots_) return beep("ok"), app.pop();
            if (const PickedCar* c = car_at(cursor_)) {
                beep("ok");
                app.config().set(kGarageSection, list_ + "#drive", c->label + ":" + std::to_string(c->paint));
                app.save_config();
                drive_ = c->label;
                if (pick_) return app.pop(); // (opened to pick the car: back where it was opened)
            } else {
                beep("ok");
                app.push(make_mod_list_screen(app, list_, music_, true));
            }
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
        // The car of the slot under the cursor, coming in turned and nearer, then settled (or turning).
        if (const PickedCar* c = car_at(cursor_)) {
            const db::ModEventList::GaragePage& g = page_;
            const float t = car_seen_ ? car_since_ : 0;
            const float k = g.car_swing > 0 ? std::clamp(t / g.car_swing, 0.0f, 1.0f) : 1, e = 1 - (1 - k) * (1 - k) * (1 - k);
            CarPreview::Pose pose;
            pose.yaw = g.car_yaw + g.car_swing_yaw * (1 - e) + g.car_spin * t;
            pose.distance = g.car_distance * (g.car_swing_near + (1 - g.car_swing_near) * e);
            pose.eye = g.car_eye, pose.fov = g.car_fov, pose.opacity = level, pose.light_time = clock_;
            const SDL_FRect at{x0 + float(g.car_x) * px, float(g.car_y) * px, float(g.car_width) * px, float(g.car_height) * px};
            if (preview_.draw(r, c->label, c->paint, at, pose) && !car_seen_) car_seen_ = true, car_since_ = 0; // (its swing from its first picture)
        }
        mod_menu::draw_tab(ui, r, help_font_, page_.title, x0, px, level, clock_);
        // The gold line over the panel, the panel, its slots' lines.
        const db::ModEventList::GaragePage& g = page_;
        const float left = x0 + float(g.slots_x) * px, top = float(g.slots_y) * px, w = float(g.slots_width) * px, step = float(g.slot_step) * px;
        if (help_font_.ok() && !g.slots_title.empty())
            help_font_.draw(r, g.slots_title, left + 5 * px, top - (help_font_.height() + 2) * px, px, {0.75f, 0.56f, 0.0f, level});
        const float h = step * float(slots_);
        ui.fill(left, top, w, h, Color{25, 34, 41, u8(255 * level)});
        ui.fill(left + 3 * px, top + 3 * px, w - 6 * px, h - 6 * px, Color{17, 30, 33, u8(240 * level)});
        for (int i = 0; i < slots_; ++i) {
            const float y = top + step * float(i);
            if (i > 0) ui.fill(left + 2 * px, y, w - 4 * px, 2 * px, Color{32, 47, 56, u8(255 * level)});
            ui.fill(left + 2 * px, y + 2 * px, w - 4 * px, 1 * px, Color{25, 38, 45, u8(255 * level)});
        }
        // The slots' labels, the driven car's slot marked; Back under them.
        for (int i = 0; i < slots_; ++i) {
            const PickedCar* c = car_at(i);
            const std::string label = c ? cars_->name(c->label) : g.empty;
            const float y = top + step * float(i) + float(g.label_dy) * px;
            const float lx = x0 + float(g.label_x) * px;
            if (c && c->label == drive_) ui.fill(left + 4 * px, top + step * float(i) + 6 * px, 3 * px, step - 10 * px, Color{192, 144, 0, u8(255 * level)});
            // A car's badge (centred on its slot's height), else its name.
            if (SDL_Texture* b = c ? badge(c->label) : nullptr) {
                const float bh = float(g.badge_height) * px, by = top + step * float(i) + (step - bh) / 2;
                const float grey = home_.item_color ? 1.0f : i == cursor_ ? 1.0f : 0.78f;
                const SDL_FColor col = home_.item_color ? SDL_FColor{home_.item_color->r, home_.item_color->g, home_.item_color->b, level}
                                                        : SDL_FColor{grey, grey, grey, level};
                mod_menu::draw_picture_item(r, b, home_, lx, by, float(g.badge_width) * px, bh, px, col, i == cursor_, clock_);
                continue;
            }
            // (a car's name in the help text's font, which has every letter and figure; `empty` in the items')
            const PictureFont& font = c && help_font_.ok() ? help_font_ : items_font_;
            const float dy = c ? (items_font_.height() - help_font_.height()) * px / 2 : 0;
            mod_menu::draw_item(r, font, home_, label, lx, y + dy, px, level, i == cursor_, clock_, false, left + w - lx - 8 * px);
        }
        mod_menu::draw_item(r, items_font_, home_, g.back, x0 + float(g.label_x) * px, float(g.back_y) * px, px, level, cursor_ == slots_, clock_);
        // The help text of the slot (or Back) under the cursor.
        const auto [title, text] = help_of(cursor_);
        mod_menu::draw_help(r, help_font_, home_, title, text, x0, px, level, help_since_);
    }

private:
    // config.ini's garage of the list (cars the catalog no longer has left out), and the car its events are raced in.
    void read_garage() {
        garage_.clear();
        const std::string v = app_.config().get(kGarageSection, list_).value_or("");
        for (std::string_view item : gt3r::split(v, ',')) {
            const std::string t(gt3r::trim(item));
            const size_t colon = t.find(':');
            PickedCar c{t.substr(0, colon), colon == std::string::npos ? 0 : std::atoi(t.c_str() + colon + 1)};
            if (!c.label.empty() && cars_ && cars_->find(c.label)) garage_.push_back(c);
        }
        const std::string d = app_.config().get(kGarageSection, list_ + "#drive").value_or("");
        drive_ = d.substr(0, d.find(':'));
        if (std::none_of(garage_.begin(), garage_.end(), [&](const PickedCar& c) { return c.label == drive_; }))
            drive_ = garage_.empty() ? std::string() : garage_.front().label;
    }
    SDL_Texture* badge(const std::string& label) {
        auto [it, fresh] = badges_.try_emplace(label, nullptr);
        if (fresh && app_.vfs()) it->second = mod_menu::load_car_badge(app_.renderer(), *app_.vfs(), home_, label);
        return it->second;
    }
    const PickedCar* car_at(int i) const { return i >= 0 && i < slots_ && size_t(i) < garage_.size() ? &garage_[size_t(i)] : nullptr; }
    std::pair<std::string, std::string> help_of(int i) const {
        if (i == slots_) return {page_.help_back_title, page_.help_back};
        if (car_at(i)) return {page_.help_car_title, page_.help_car};
        return {page_.help_empty_title, page_.help_empty};
    }

    App& app_;
    std::string list_, music_;
    bool pick_ = false; // opened to pick the car to race in (an event's page): leaves once one is picked
    std::shared_ptr<CarCatalog> cars_;
    CarPreview preview_;
    db::ModEventList::Home home_;
    db::ModEventList::GaragePage page_;
    int slots_ = 0;
    std::vector<PickedCar> garage_;
    std::string drive_; // the label of the car the events are raced in
    SDL_Texture* picture_ = nullptr;
    std::map<std::string, SDL_Texture*> badges_; // (by car label; nullptr: none)
    PictureFont items_font_, help_font_;
    int cursor_ = 0;
    float in_ = 0, clock_ = 0, help_since_ = 0, car_since_ = 0, refresh_ = 0.5f;
    bool car_seen_ = false; // the car under the cursor drawn (its swing runs from then)
};

} // namespace

std::unique_ptr<Screen> make_mod_garage_screen(App& app, const std::string& list, const std::string& music, bool pick) {
    return std::make_unique<ModGarageScreen>(app, list, music, pick);
}

} // namespace gt4r
