// Ours: a mod events list's chapters as pages of their own ([chapters_page], [chapter_page], formats/db/mod_quick_events.h),
// opened from its home page (app/screen_mod_home.cpp) by an item that opens the events. The home page's picture and look
// (its fonts, its cursor's layers, its help text's timing: app/mod_menu_draw.h).
//
// The chapters page: each chapter's label (its `label`, else its name) with its `rank` in gold over it and the `mark`
// picture beside it; the one under the cursor at (x, y), the next ones `step` higher each, gliding into place as the
// cursor moves (Up: the next chapter, Down: the one before). A chapter opens once the one before it is won (each of its
// events won); one not open yet is dimmed and does not open. Cross opens the chapter's page.
//
// A chapter's page: its events as a strip of icons in boxes ([kind] icon by the event's `kind`, `done_mark` over a won
// one's), Left and Right move along it; the box over the strip shows the event under the cursor: its kind's logo, where
// it is raced (`where`, else its name) and its state. The chapter's label under the box, and a note on the right (the
// chapter open, or won). Cross opens the event's page ([event_page]; without one, make_mod_list_screen with that event
// alone), Triangle goes back.
//
// An event's page: the car it is raced in (the garage page's driven car, else the garage's first) standing in its paint,
// its name over it, the event's kind's logo, and its goal in words ({laps}, {time}, {points}, {races} put in) or, on
// Change car and Practice, their help. Change car opens the garage's page; Practice the event's first race alone, not
// counted; Continue the race (make_mod_list_screen with the event and ModListGo).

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
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <map>

namespace gt4r {

namespace {

constexpr float kFadeIn = 0.35f;
constexpr float kMusicLevel = 115.0f / 128.0f;
constexpr const char* kEventsSection = "quickrace_mod_events"; // (app/screen_quick_race.cpp's: "won" by event)
const SDL_FColor kGold{0.75f, 0.56f, 0.0f, 1};

// What both pages share: the list, its home page's look, its pictures, its music, the fade in.
class ModChapterBase : public Screen {
public:
    bool wipes_in() const override { return true; } // (the sideways wipe as the page comes up)
    ModChapterBase(App& app, std::string list, std::string music) : app_(app), list_(std::move(list)), music_(std::move(music)) {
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
            if (l.file == list_) data_ = l;
        if (data_.home) home_ = *data_.home;
        picture_ = picture(home_.picture);
        if (!home_.item_font.empty() && items_font_.load(app.renderer(), *vfs, home_.item_font) && home_.item_scale > 0)
            items_font_.set_scale(home_.item_scale);
        if (!home_.help_font.empty()) help_font_.load(app.renderer(), *vfs, home_.help_font);
        if (!home_.kudos_font.empty() && kudos_font_.load(app.renderer(), *vfs, home_.kudos_font) && home_.kudos_scale > 0)
            kudos_font_.set_scale(home_.kudos_scale);
    }
    ~ModChapterBase() override {
        for (auto& [path, t] : pictures_)
            if (t) SDL_DestroyTexture(t);
        for (auto& [label, t] : badges_)
            if (t) SDL_DestroyTexture(t);
    }
    bool follows_aspect() const override { return true; }
    gt3r::TouchLayout touch_layout() const override { return gt3r::TouchLayout::Menu; } // (read by the pad, as the game's menus)

protected:
    // A picture of the mod's files, loaded once ("": none).
    SDL_Texture* picture(const std::string& path) {
        if (path.empty() || !app_.vfs()) return nullptr;
        auto [it, fresh] = pictures_.try_emplace(path, nullptr);
        if (fresh) it->second = load_mod_png(app_.renderer(), *app_.vfs(), path, SDL_SCALEMODE_LINEAR);
        return it->second;
    }
    const db::ModEventList::Kind* kind_of(const db::ModEvent& e) const {
        for (const db::ModEventList::Kind& k : data_.kinds)
            if (!e.kind.empty() && k.id == e.kind) return &k;
        return nullptr;
    }
    bool won(const db::ModEvent& e) const { return app_.config().get(kEventsSection, list_ + "#" + e.id).value_or("") == "won"; }
    bool chapter_won(size_t c) const {
        const db::ModEventChapter& ch = data_.chapters[c];
        return !ch.events.empty() && std::all_of(ch.events.begin(), ch.events.end(), [&](const db::ModEvent& e) { return won(e); });
    }
    // Open: every chapter before it won (an event won out of turn, from the quick race list, opens nothing).
    bool chapter_open(size_t c) const {
        for (size_t k = 0; k < c && k < data_.chapters.size(); ++k)
            if (!chapter_won(k)) return false;
        return true;
    }
    // The jokers held ([kudos] jokers_*: [quickrace_mod_events] `<list>#jokers`; 0 without them).
    int jokers() const {
        if (!data_.kudos || !(data_.kudos->jokers_every > 0)) return 0;
        return db::parse_jokers(*data_.kudos, app_.config().get(kEventsSection, list_ + "#jokers").value_or("")).held;
    }
    // An event's Kudos (its last race's: [quickrace_mod_events] `<list>#kudos:<id>`; none: not raced for them), the
    // player's (every event's), a chapter's; an event opens once its chapter's reach its `kudos`.
    std::optional<float> event_kudos(const db::ModEvent& e) const {
        const std::optional<std::string> v = app_.config().get(kEventsSection, list_ + "#kudos:" + e.id);
        if (!v) return std::nullopt;
        return std::strtof(v->c_str(), nullptr);
    }
    // An event's special race won (<list>#special:<id>).
    bool special_won(const db::ModEvent& e) const { return app_.config().get(kEventsSection, list_ + "#special:" + e.id).has_value(); }
    float chapter_kudos(size_t c) const {
        float sum = 0;
        if (c < data_.chapters.size())
            for (const db::ModEvent& e : data_.chapters[c].events) sum += event_kudos(e).value_or(0.0f);
        return sum;
    }
    float kudos() const {
        float sum = 0;
        for (size_t c = 0; c < data_.chapters.size(); ++c) sum += chapter_kudos(c);
        return sum;
    }
    // (one needing no Kudos is open whatever the count, even below 0 after races lost; one raced stays open, so a count
    // that fell back under its Kudos never shuts the player out of the events that can win them back)
    bool event_open(size_t c, const db::ModEvent& e) const {
        if (!chapter_open(c)) return false;
        return e.kudos <= 0 || event_kudos(e) || app_.config().get(kEventsSection, list_ + "#" + e.id) || chapter_kudos(c) + 1e-3f >= e.kudos;
    }
    // The Kudos count at the page's top left ([home] kudos_mark, kudos_font): the mark, the count after it, one decimal.
    void draw_kudos(float x0, float px, float level, std::optional<float> value = std::nullopt) {
        if (home_.kudos_mark.empty() && !kudos_font_.ok()) return;
        float x = x0 + float(home_.kudos_x) * px, mh = 0;
        if (SDL_Texture* m = picture(home_.kudos_mark)) {
            float w = 0, h = 0;
            SDL_GetTextureSize(m, &w, &h);
            draw_picture(m, x, float(home_.kudos_y) * px, px, {1, 1, 1, level});
            x += w * 0.92f * px, mh = h * px;
        }
        if (!kudos_font_.ok()) return;
        char b[32];
        std::snprintf(b, sizeof b, "%.1f", double(value ? *value : kudos()));
        // (its foot on the mark's lower third)
        const float y = float(home_.kudos_y) * px + (mh > 0 ? mh * 0.72f - kudos_font_.height() * px : 0);
        kudos_font_.draw(app_.renderer(), b, x, y, px, {0.78f, 0.78f, 0.78f, level});
    }
    // An amount of Kudos centred on x, its top at y: the mark and the figure after it, as the count at the top left.
    void draw_kudos_at(float x, float y, float px, float level, float value) {
        char b[32];
        std::snprintf(b, sizeof b, "%.1f", double(value));
        SDL_Texture* m = picture(home_.kudos_mark);
        float mw = 0, mh = 0;
        if (m) SDL_GetTextureSize(m, &mw, &mh), mw *= px, mh *= px;
        const float fw = kudos_font_.ok() ? kudos_font_.width(b, px) : 0;
        float left = x - (mw * 0.92f + fw) / 2;
        if (m) draw_picture(m, left, y, px, {1, 1, 1, level});
        if (kudos_font_.ok())
            kudos_font_.draw(app_.renderer(), b, left + mw * 0.92f, y + (mh > 0 ? mh * 0.72f - kudos_font_.height() * px : 0), px,
                             {0.78f, 0.78f, 0.78f, level});
    }
    // A car's CPF ([car_cpf]; 1 for one without).
    float cpf(const std::string& label) const {
        const auto it = data_.car_cpf.find(label);
        return it == data_.car_cpf.end() ? 1.0f : it->second;
    }
    // A car's badge ([home] car_badges), loaded once; nullptr for one without.
    SDL_Texture* badge(const std::string& label) {
        auto [it, fresh] = badges_.try_emplace(label, nullptr);
        if (fresh && app_.vfs()) it->second = mod_menu::load_car_badge(app_.renderer(), *app_.vfs(), home_, label);
        return it->second;
    }
    static std::string label_of(const db::ModEventChapter& c) { return c.label.empty() ? c.name : c.label; }
    // The car the list's events are raced in: its garage page's driven car (config.ini [quickrace_mod_garage]
    // `<list>#drive`), else its garage's first; none without a garage.
    // Cars the catalog no longer has (or never had) are left out, as the garage page and the race leave them out.
    std::optional<PickedCar> driven() const {
        std::shared_ptr<CarCatalog> cars;
        try {
            cars = CarCatalog::of(app_);
        } catch (const std::exception&) {
            return std::nullopt;
        }
        std::vector<PickedCar> g;
        const std::string v = app_.config().get("quickrace_mod_garage", list_).value_or(""); // (kept: split's pieces are views of it)
        for (std::string_view item : gt3r::split(v, ',')) {
            const std::string t(gt3r::trim(item));
            const size_t colon = t.find(':');
            PickedCar c{t.substr(0, colon), colon == std::string::npos ? 0 : std::atoi(t.c_str() + colon + 1)};
            if (!c.label.empty() && cars && cars->find(c.label)) g.push_back(c);
        }
        if (g.empty()) return std::nullopt;
        const std::string d = app_.config().get("quickrace_mod_garage", list_ + "#drive").value_or("");
        for (const PickedCar& c : g)
            if (c.label == d.substr(0, d.find(':'))) return c;
        return g.front();
    }

    void step(App& app, double dt) {
        if (!music_.empty() && !app.audio().music_playing() && !app.audio().play_music_file(music_, true, audio::stream_request(kMusicLevel)))
            LOG_WARN("Chapters: the music %s did not play", music_.c_str()), music_.clear();
        in_ = std::min(kFadeIn, in_ + float(dt));
        clock_ += float(dt), help_since_ += float(dt);
    }
    void beep(const char* s) {
        if (audio::AppSound* sound = app_.sound()) sound->menu().play(s);
    }
    // The page: black, the home page's picture dimmed; returns its pixels to the screen's, its left and its fade.
    // The page's picture: `own` (an event's backdrop, darkened by own_dim) when it is read, else [home]'s.
    void backdrop(Ui& ui, float& px, float& x0, float& level, const std::string& own = {}, float own_dim = 0) {
        px = float(Ui::kHeight) / 480.0f, x0 = (ui.width() - 640 * px) / 2, level = std::clamp(in_ / kFadeIn, 0.0f, 1.0f);
        const float back = mod_menu::backdrop_level(level); // (after a page change: its items first, on black)
        level = mod_menu::content_level(level);
        ui.fill(0, 0, ui.width(), Ui::kHeight, {0, 0, 0});
        SDL_Texture* t = own.empty() ? nullptr : picture(own);
        const float dim = t ? own_dim : home_.dim;
        if (!t) t = picture_;
        if (t) {
            const float c = back * (1 - dim);
            SDL_SetTextureColorModFloat(t, c, c, c), SDL_SetTextureAlphaModFloat(t, 1);
            const SDL_FRect dst{x0, 0, 640 * px, 480 * px};
            SDL_RenderTexture(app_.renderer(), t, nullptr, &dst);
        }
    }
    // The shape of an event's (first) course ([event_page] route_pictures), fitted and centred in the page's route box.
    void draw_route(const db::ModEvent& e, float x0, float px, float level) {
        if (!data_.event_page || data_.event_page->route_pictures.empty() || !app_.vfs()) return;
        const db::ModEventList::EventPage& p = *data_.event_page;
        const std::string path = p.route_pictures + "/" + e.course + ".png";
        if (!pictures_.count(path) && !app_.vfs()->exists(path)) pictures_[path] = nullptr; // (none: not looked for again, not logged)
        SDL_Texture* t = picture(path);
        float w = 0, h = 0;
        if (!t || !SDL_GetTextureSize(t, &w, &h) || w <= 0 || h <= 0) return;
        const float k = std::min(float(p.route_width) / w, float(p.route_height) / h);
        const SDL_FRect d{x0 + (float(p.route_x) + (float(p.route_width) - w * k) / 2) * px, (float(p.route_y) + (float(p.route_height) - h * k) / 2) * px,
                          w * k * px, h * k * px};
        SDL_SetTextureColorModFloat(t, 1, 1, 1), SDL_SetTextureAlphaModFloat(t, level);
        SDL_RenderTexture(app_.renderer(), t, nullptr, &d);
    }
    // A picture at its own size (page pixels) from (x, y), tinted.
    void draw_picture(SDL_Texture* t, float x, float y, float px, SDL_FColor c, float k = 1) {
        if (!t) return;
        float w = 0, h = 0;
        SDL_GetTextureSize(t, &w, &h);
        SDL_SetTextureColorModFloat(t, c.r, c.g, c.b), SDL_SetTextureAlphaModFloat(t, c.a);
        const SDL_FRect d{x, y, w * px * k, h * px * k};
        SDL_RenderTexture(app_.renderer(), t, nullptr, &d);
    }

    App& app_;
    std::string list_, music_;
    db::ModEventList data_;
    db::ModEventList::Home home_;
    SDL_Texture* picture_ = nullptr;
    PictureFont items_font_, help_font_, kudos_font_;
    std::map<std::string, SDL_Texture*> pictures_;
    std::map<std::string, SDL_Texture*> badges_; // (by car label; nullptr: none)
    float in_ = 0, clock_ = 0, help_since_ = 0;
};

// "0'47.30": minutes, seconds and hundredths.
std::string goal_time_text(long long ms) {
    char b[32];
    std::snprintf(b, sizeof b, "%lld'%02lld.%02lld", ms / 60000, ms / 1000 % 60, ms / 10 % 100);
    return b;
}

// `text` with {laps}, {time}, {points}, {races} and {cars} put in.
std::string fill(std::string text, const db::ModEvent& e) {
    const std::pair<const char*, std::string> keys[] = {{"{laps}", std::to_string(e.laps)}, {"{time}", goal_time_text(e.time_ms)},
                                                        {"{points}", std::to_string(e.points)}, {"{races}", std::to_string(1 + e.more.size())},
                                                        {"{cars}", std::to_string(e.target_cars > 0 ? e.target_cars : e.cars)}};
    for (const auto& [k, v] : keys)
        for (size_t at = text.find(k); at != std::string::npos; at = text.find(k, at + v.size())) text.replace(at, std::strlen(k), v);
    return text;
}

// A text's lines with their colour: split at [CR]; red from [RED] to [NORM] (a line red if it starts so); a leading '*' and
// any other [..] markup left out.
struct MarkedLine {
    std::string text;
    bool red = false;
};
std::vector<MarkedLine> marked_lines(const std::string& t) {
    std::vector<MarkedLine> out(1);
    bool red = false;
    for (size_t i = t.size() && t[0] == '*' ? 1 : 0; i < t.size(); ++i) {
        if (t[i] == '[') {
            const size_t end = t.find(']', i);
            if (end != std::string::npos) {
                const std::string tag = t.substr(i + 1, end - i - 1);
                if (tag == "CR") out.push_back({}), out.back().red = red;
                else if (tag == "RED") red = true;
                else if (tag == "NORM") red = false;
                if (out.back().text.empty()) out.back().red = red;
                i = end;
                continue;
            }
        }
        if (out.back().text.empty()) out.back().red = red;
        out.back().text += t[i];
    }
    return out;
}

// The goal in words: the page's text for it, else ours.
std::string goal_words(const db::ModEventList::EventPage& p, const db::ModEvent& e) {
    const bool series = !e.more.empty();
    const auto pick = [](const std::string& theirs, const char* ours) { return theirs.empty() ? std::string(ours) : theirs; };
    switch (e.goal) {
    case db::ModEvent::Goal::Lap: return fill(pick(p.goal_lap, "Set a lap under {time}. Your best of {laps} laps counts."), e);
    case db::ModEvent::Goal::Average: return fill(pick(p.goal_average, "Average under {time} a lap over {laps} laps."), e);
    case db::ModEvent::Goal::Time:
        return fill(pick(p.goal_time, series ? "Finish the {races} races within {time} in all." : "Finish {laps} laps within {time}."), e);
    case db::ModEvent::Goal::Points: return fill(pick(p.goal_points, "Score {points} points over {races} races."), e);
    case db::ModEvent::Goal::Overtake: return fill(pick(p.goal_overtake, "Overtake {cars} cars within {time}. Slower traffic is on the road."), e);
    case db::ModEvent::Goal::Win: break;
    }
    return series ? fill(pick(p.goal_series, "Win the series: {races} races, the most points."), e) : fill(pick(p.goal_win, "Win the race: {laps} laps."), e);
}

// The page before an event's race ([intro_page]): the kind's logo and the title under it, where the event is raced, its laps
// and the weather, the course's shape, and the start item; once the race is over, the event's page again.
// A list's words with figures: each "%d" in turn the next of `v` (any other '%' kept as it is).
static std::string with_figures(const std::string& f, std::initializer_list<int> v) {
    std::string out;
    auto it = v.begin();
    for (size_t i = 0; i < f.size(); ++i)
        if (f[i] == '%' && i + 1 < f.size() && f[i + 1] == 'd') out += it != v.end() ? std::to_string(*it++) : std::string(), ++i;
        else out += f[i];
    return out;
}

class ModIntroScreen : public ModChapterBase {
public:
    // `goal_ms` (above 0): the player's target time (the setup page's), the race's goal.
    // `joker`: one played on its race (the setup page's).
    // A championship's round past the first (`round`, from 2): its course's, its start calling `go`, its back `leave`.
    ModIntroScreen(App& app, std::string list, std::string music, size_t chapter, size_t event, long long goal_ms = 0, bool joker = false,
                   int head_start_s = 0, int round = 0, std::function<void()> go = {}, std::function<void()> leave = {})
        : ModChapterBase(app, std::move(list), std::move(music)), chapter_(chapter), event_(event), goal_ms_(goal_ms), joker_(joker),
          head_start_s_(head_start_s), round_(round), go_(std::move(go)), leave_(std::move(leave)) {
        if (data_.intro_page) page_ = *data_.intro_page;
        // (the round shown: the event's race of that round, the area from an event of its course)
        if (const db::ModEvent* e = this->event(); e && championship(*e)) {
            shown_ = *e;
            if (round_ < 1) round_ = 1;
            if (round_ > 1 && size_t(round_ - 2) < e->more.size()) {
                const db::ModEventRace& rc = e->more[size_t(round_ - 2)];
                shown_->course = rc.course, shown_->laps = rc.laps, shown_->area.clear(), shown_->where.clear();
                for (const db::ModEventChapter& c : data_.chapters)
                    for (const db::ModEvent& o : c.events)
                        if (o.course == rc.course && !o.area.empty() && shown_->area.empty()) shown_->area = o.area;
                if (shown_->area.empty()) shown_->area = rc.course;
            }
        }
    }

    static bool championship(const db::ModEvent& e) { return db::is_series(e) && e.goal == db::ModEvent::Goal::Points; }

    void update(App& app, double dt) override {
        step(app, dt);
        if (go_) { // (a championship's next round)
            if (app.menu().pressed(PadButton::Cross) || app.menu().pressed(PadButton::Start)) {
                beep("ok");
                app.pop();
                return go_();
            }
            if (app.menu().pressed(PadButton::Triangle)) {
                app.pop();
                if (leave_) leave_();
            }
            return;
        }
        const db::ModEvent* e = event();
        if (!e || went_ || app.menu().pressed(PadButton::Triangle)) return app.pop(); // (back from the race: the event's page)
        if (app.menu().pressed(PadButton::Cross) || app.menu().pressed(PadButton::Start)) {
            beep("ok");
            went_ = true;
            app.push(make_mod_list_screen(app, list_, music_, false, e->id, ModListGo::Race, goal_ms_, joker_, head_start_s_));
        }
    }

    void render(App&, Ui& ui) override {
        const db::ModEvent* e = shown_ ? &*shown_ : event();
        float px = 1, x0 = 0, level = 0;
        backdrop(ui, px, x0, level, e ? e->backdrop : std::string(), data_.event_page ? data_.event_page->backdrop_dim : 0.0f);
        if (!e) return;
        // (a championship: its round's words, "START ROUND")
        std::string title = page_.title;
        if (shown_)
            title = round_ >= db::series_races(*e) && round_ > 1 ? page_.final_round : with_figures(page_.round_of, {round_, db::series_races(*e)});
        SDL_Renderer* r = app_.renderer();
        const auto X = [&](int v) { return x0 + float(v) * px; };
        const auto Y = [&](int v) { return float(v) * px; };
        draw_route(*e, x0, px, level);
        // The kind's logo and the title under it, still (only the tabs' titles shake).
        if (const db::ModEventList::Kind* k = kind_of(*e))
            if (SDL_Texture* logo = picture(k->logo)) {
                float w = 0, h = 0;
                SDL_GetTextureSize(logo, &w, &h);
                SDL_SetTextureColorModFloat(logo, 1, 1, 1), SDL_SetTextureAlphaModFloat(logo, level);
                const SDL_FRect d{X(page_.logo_x), Y(page_.logo_y), w * px, h * px};
                SDL_RenderTexture(r, logo, nullptr, &d);
            }
        if (help_font_.ok()) {
            // A line with its shadow; a label then its value in gold.
            const auto line = [&](const std::string& t, float x, float y, SDL_FColor c) {
                if (home_.help_shadow_a > 0)
                    help_font_.draw(r, t, x + home_.help_shadow_x * px, y + home_.help_shadow_y * px, px, {0, 0, 0, home_.help_shadow_a * c.a});
                help_font_.draw(r, t, x, y, px, c);
            };
            const SDL_FColor white{0.9f, 0.9f, 0.9f, level}, gold{kGold.r, kGold.g, kGold.b, level};
            const auto pair = [&](const std::string& label, const std::string& value, int x, int y) {
                const std::string head = label.empty() ? std::string() : label + " ";
                line(head, X(x), Y(y), white);
                line(value, X(x) + help_font_.width(head, px), Y(y), gold);
            };
            line(title, X(page_.title_x), Y(page_.title_y), {0.9f, 0.9f, 0.9f, level});
            int y = page_.area_y;
            for (std::string_view l : gt3r::split(e->area.empty() ? (e->where.empty() ? e->name : e->where) : e->area, '|')) {
                line(std::string(gt3r::trim(l)), X(page_.area_x), Y(y), white);
                y += page_.area_step;
            }
            pair(page_.laps, e->goal == db::ModEvent::Goal::Overtake ? page_.unlimited : std::to_string(e->laps), page_.laps_x, page_.laps_y);
            pair(page_.weather, page_.weather_value, page_.weather_x, page_.weather_y);
        }
        mod_menu::draw_item(r, items_font_, home_, shown_ ? page_.start_round : page_.start, X(page_.start_x), Y(page_.start_y), px, level, true, clock_);
    }

private:
    const db::ModEvent* event() const {
        if (chapter_ >= data_.chapters.size() || event_ >= data_.chapters[chapter_].events.size()) return nullptr;
        return &data_.chapters[chapter_].events[event_];
    }

    db::ModEventList::IntroPage page_;
    size_t chapter_ = 0, event_ = 0;
    long long goal_ms_ = 0;
    bool joker_ = false;
    int head_start_s_ = 0; // (a one-on-one's: the setup page's)
    bool went_ = false; // (the race started: back on this page, it is over)
    int round_ = 0;
    std::function<void()> go_, leave_;
    std::optional<db::ModEvent> shown_; // (a championship's: its round's race)
};

// An event's page before its introduction ([setup_page]). A time goal's: its car (badge, CPF) against the watch of the
// time allowed (the event's own) and the car's par (its base time made shorter by its CPF), and the player's target time
// between them. A one-on-one's (one opponent, one race): its car against the opponent's, and the opponent's head start
// (seconds; below 0 the player's) set instead. Another race against cars': the joker and go items alone. Four places for the cursor, moved by the pad: the arrows above (Cross on the left one takes `step` off it,
// on the right one puts it back; held: on and on), the joker item and the go item below (the introduction, or the race,
// with the target as the goal; Start too). Square practises the event. The target is kept for the event
// ([quickrace_mod_events] <list>#target:<id>).
class ModSetupScreen : public ModChapterBase {
public:
    ModSetupScreen(App& app, std::string list, std::string music, size_t chapter, size_t ev)
        : ModChapterBase(app, std::move(list), std::move(music)), chapter_(chapter), event_(ev), preview_(app) {
        if (data_.setup_page) page_ = *data_.setup_page;
        if (data_.event_page) car_page_ = *data_.event_page;
        if (!page_.digits.empty() && app.vfs() && digits_.load(app.renderer(), *app.vfs(), page_.digits) && page_.digits_scale > 0)
            digits_.set_scale(page_.digits_scale);
        if (page_.unit_scale > 0 && !home_.item_font.empty() && app.vfs() && unit_font_.load(app.renderer(), *app.vfs(), home_.item_font))
            unit_font_.set_scale((home_.item_scale > 0 ? home_.item_scale : unit_font_.scale()) * page_.unit_scale); // (the items' size times it)
        try {
            cars_ = CarCatalog::of(app);
        } catch (const std::exception&) {
        }
        const db::ModEvent* e = event();
        if (!e) return;
        allowed_ = e->time_ms;
        mode_ = setup_mode(*e);
        if (mode_ == Mode::HeadStart) {
            if (const std::optional<std::string> v = app.config().get(kEventsSection, list_ + "#head_start:" + e->id)) head_ = std::atoi(v->c_str());
            head_ = std::clamp(head_, -page_.head_most, page_.head_most);
            preview_.prepare(e->opponents[0].label, e->opponents[0].paint);
        }
        if (mode_ == Mode::Joker) cursor_ = 3;
        if (mode_ == Mode::Points) { // (a championship's target points, kept: the event's at first)
            want_points_ = e->points;
            if (const std::optional<std::string> v = app.config().get(kEventsSection, list_ + "#points:" + e->id)) want_points_ = std::atoi(v->c_str());
            want_points_ = std::clamp(want_points_, e->points, most_points(*e));
        }
        if (mode_ == Mode::Place) { // (a race's target place, kept: the last but one at first)
            const int most = int(e->opponents.size());
            want_place_ = most;
            if (const std::optional<std::string> v = app.config().get(kEventsSection, list_ + "#place:" + e->id)) want_place_ = std::atoi(v->c_str());
            want_place_ = std::clamp(want_place_, 1, most);
        }
        if (mode_ == Mode::Cars) { // (an overtaking goal's target cars, kept)
            want_cars_ = e->cars;
            if (const std::optional<std::string> v = app.config().get(kEventsSection, list_ + "#cars:" + e->id)) want_cars_ = std::atoi(v->c_str());
            want_cars_ = std::clamp(want_cars_, e->cars, std::max(e->cars, e->max_cars));
        }
        const std::optional<PickedCar> car = driven();
        const float c = car ? cpf(car->label) : 1.0f;
        if (e->base_ms > 0) par_ = std::max(100LL, (long long)(double(e->base_ms) * (1 - double(page_.par_per_cpf) * double(c - 1))) / 100 * 100);
        target_ = allowed_;
        if (mode_ == Mode::Time) { // (a time goal's target, kept)
            if (const std::optional<std::string> v = app.config().get(kEventsSection, list_ + "#target:" + e->id)) target_ = std::atoll(v->c_str());
            target_ = std::clamp(target_, std::min(lowest(), allowed_), allowed_);
        }
        if (car) preview_.prepare(car->label, car->paint);
    }

    void update(App& app, double dt) override {
        step(app, dt);
        less_lit_ = std::max(0.0f, less_lit_ - float(dt)), more_lit_ = std::max(0.0f, more_lit_ - float(dt));
        const db::ModEvent* e = event();
        if (!e || went_ || app.menu().pressed(PadButton::Triangle)) return app.pop(); // (back from the introduction or the race)
        const long long step_ms = std::max(10LL, (long long)std::lround(page_.step * 1000));
        // The cursor: 0 the left arrow, 1 the right one, 2 the joker item, 3 the go item (Left and Right across, Up and Down
        // between the rows).
        const MenuInput& m = app.menu();
        if (m.pressed(PadButton::Left) || m.pressed(PadButton::Right)) cursor_ ^= 1, beep("cursor");
        if ((m.pressed(PadButton::Up) || m.pressed(PadButton::Down)) && mode_ != Mode::Joker) cursor_ ^= 2, beep("cursor"); // (no arrows: the items' row alone)
        // Cross on an arrow: a step; held, a step every 1/20 s after a third of a second.
        const auto stepped = [&]() {
            if (m.pressed(PadButton::Cross)) return held_ = 0, true;
            if (!m.held(PadButton::Cross)) return held_ = 0, false;
            const float before = held_;
            held_ += float(dt);
            return held_ > 0.33f && int((held_ - 0.33f) * 20) != int(std::max(0.0f, before - 0.33f) * 20);
        };
        if (cursor_ < 2) {
            if (stepped() && mode_ == Mode::Points) { // (the target points: one a step)
                if (cursor_ == 0 && want_points_ > e->points) --want_points_, less_lit_ = 0.15f, beep("cursor");
                else if (cursor_ == 1 && want_points_ < most_points(*e)) ++want_points_, more_lit_ = 0.15f, beep("cursor");
            } else if (stepped() && mode_ == Mode::Place) { // (the target place: one a step; a better one on the left)
                if (cursor_ == 0 && want_place_ > 1) --want_place_, less_lit_ = 0.15f, beep("cursor");
                else if (cursor_ == 1 && want_place_ < int(e->opponents.size())) ++want_place_, more_lit_ = 0.15f, beep("cursor");
            } else if (stepped() && mode_ == Mode::Cars) { // (the target cars: one a step)
                if (cursor_ == 0 && want_cars_ > e->cars) --want_cars_, less_lit_ = 0.15f, beep("cursor");
                else if (cursor_ == 1 && want_cars_ < std::max(e->cars, e->max_cars)) ++want_cars_, more_lit_ = 0.15f, beep("cursor");
            } else if (stepped() && mode_ == Mode::HeadStart) { // (the opponent's head start: a second a step; less on the left)
                if (cursor_ == 0 && head_ > -page_.head_most) --head_, less_lit_ = 0.15f, beep("cursor");
                else if (cursor_ == 1 && head_ < page_.head_most) ++head_, more_lit_ = 0.15f, beep("cursor");
            } else if (stepped()) {
                if (cursor_ == 0 && target_ > lowest()) target_ = std::max(lowest(), target_ - step_ms), less_lit_ = 0.15f, beep("cursor");
                else if (cursor_ == 1 && target_ < allowed_) target_ = std::min(allowed_, target_ + step_ms), more_lit_ = 0.15f, beep("cursor");
            }
            if (!m.pressed(PadButton::Start)) return;
        }
        if (cursor_ == 2 && m.pressed(PadButton::Cross)) { // (the joker: one played, with jokers held, none played yet)
            if (!joker_ && jokers() > 0) beep("ok"), joker_ = true;
            return;
        }
        const bool practice = m.pressed(PadButton::Square);
        if (m.pressed(PadButton::Cross) || m.pressed(PadButton::Start) || practice) {
            beep("ok");
            if (mode_ == Mode::Time) app.config().set(kEventsSection, list_ + "#target:" + e->id, std::to_string(target_));
            if (mode_ == Mode::HeadStart) app.config().set(kEventsSection, list_ + "#head_start:" + e->id, std::to_string(head_));
            if (mode_ == Mode::Cars) app.config().set(kEventsSection, list_ + "#cars:" + e->id, std::to_string(want_cars_));
            if (mode_ == Mode::Place) app.config().set(kEventsSection, list_ + "#place:" + e->id, std::to_string(want_place_));
            if (mode_ == Mode::Points) app.config().set(kEventsSection, list_ + "#points:" + e->id, std::to_string(want_points_));
            app.save_config();
            went_ = true;
            const long long goal = mode_ == Mode::Time ? target_ : mode_ == Mode::Cars ? want_cars_ : mode_ == Mode::Place ? want_place_ : mode_ == Mode::Points ? want_points_ : 0;
            const int head = mode_ == Mode::HeadStart ? head_ : 0;
            if (practice) app.push(make_mod_list_screen(app, list_, music_, false, e->id, ModListGo::Practice));
            else if (data_.intro_page) app.push(std::make_unique<ModIntroScreen>(app, list_, music_, chapter_, event_, goal, joker_, head));
            else app.push(make_mod_list_screen(app, list_, music_, false, e->id, ModListGo::Race, goal, joker_, head));
        }
    }

    void render(App&, Ui& ui) override {
        float px = 1, x0 = 0, level = 0;
        backdrop(ui, px, x0, level);
        const db::ModEvent* e = event();
        if (!e) return;
        SDL_Renderer* r = app_.renderer();
        const auto X = [&](int v) { return x0 + float(v) * px; };
        const auto Y = [&](int v) { return float(v) * px; };
        const SDL_FColor white{0.9f, 0.9f, 0.9f, level};
        // A line of the help font centred on x (this page's lines without the help's shadow).
        const auto centred = [&](const std::string& t, float x, float y, SDL_FColor c) {
            if (!help_font_.ok()) return;
            help_font_.draw(r, t, x - help_font_.width(t, px) / 2, y, px, c);
        };
        const auto secs = [](long long ms) {
            char b[32];
            std::snprintf(b, sizeof b, "%.1f", double(ms) / 1000);
            return std::string(b);
        };
        // The kind's logo and the title by it, still.
        if (const db::ModEventList::Kind* k = kind_of(*e))
            if (SDL_Texture* logo = picture(k->logo)) {
                float w = 0, h = 0;
                SDL_GetTextureSize(logo, &w, &h);
                SDL_SetTextureColorModFloat(logo, 1, 1, 1), SDL_SetTextureAlphaModFloat(logo, level);
                const SDL_FRect d{X(page_.logo_x), Y(page_.logo_y), w * px, h * px};
                SDL_RenderTexture(r, logo, nullptr, &d);
            }
        if (help_font_.ok()) help_font_.draw(r, page_.title, X(page_.title_x), Y(page_.title_y), px, {0.9f, 0.9f, 0.9f, level});
        // The jokers: as many cards as may be held, those held lit.
        if (SDL_Texture* card = data_.kudos && data_.kudos->jokers_max > 0 ? picture(page_.joker_picture) : nullptr) {
            const int held = jokers();
            for (int k = 0; k < data_.kudos->jokers_max; ++k) {
                const float g = k < held ? 1.0f : page_.joker_dim;
                draw_picture(card, X(page_.jokers_x + k * page_.jokers_step), Y(page_.jokers_y), px, {g, g, g, level});
            }
        }
        // The car: its picture, its badge (else its name), its CPF in its box.
        if (const std::optional<PickedCar> car = driven()) {
            CarPreview::Pose pose;
            pose.yaw = page_.car_yaw, pose.distance = car_page_.car_distance, pose.eye = car_page_.car_eye, pose.fov = car_page_.car_fov;
            pose.opacity = level, pose.light_time = clock_;
            preview_.draw(r, car->label, car->paint, SDL_FRect{X(page_.car_x), Y(page_.car_y), float(page_.car_width) * px, float(page_.car_height) * px}, pose);
            if (SDL_Texture* b = badge(car->label)) {
                SDL_SetTextureColorModFloat(b, 1, 1, 1), SDL_SetTextureAlphaModFloat(b, level);
                const SDL_FRect d{X(page_.badge_x), Y(page_.badge_y), float(car_page_.badge_width) * px, float(car_page_.badge_height) * px};
                SDL_RenderTexture(r, b, nullptr, &d);
            } else if (const CarCatalog::Car* c = cars_ ? cars_->find(car->label) : nullptr; c && help_font_.ok())
                help_font_.draw(r, mod_menu::short_car_name(c->name, c->maker), X(page_.badge_x), Y(page_.badge_y) + 20 * px, px, white);
            char b[16];
            std::snprintf(b, sizeof b, "%.1f", double(cpf(car->label)));
            if (SDL_Texture* box = picture(page_.cpf_box)) {
                float w = 0, h = 0;
                SDL_GetTextureSize(box, &w, &h);
                draw_picture(box, X(page_.cpf_x), Y(page_.cpf_y), px, {1, 1, 1, level});
                // (the figure in the box's right part, past its "CPF")
                if (help_font_.ok())
                    help_font_.draw(r, b, X(page_.cpf_x) + (w * 0.79f) * px - help_font_.width(b, px) / 2, Y(page_.cpf_y) + (h * px - help_font_.height() * px) / 2,
                                    px, white);
            } else
                centred(std::string("CPF ") + b, X(page_.cpf_x) + 60 * px, Y(page_.cpf_y) + 6 * px, white);
        }
        if (SDL_Texture* vs = mode_ != Mode::Cars ? picture(page_.vs) : nullptr) draw_picture(vs, X(page_.vs_x), Y(page_.vs_y), px, {0.9f, 0.9f, 0.9f, level});
        // A one-on-one: the opponent's car where the watch is; the opponent's head start as the target (its arrows: less,
        // more); the joker page: neither.
        if (mode_ == Mode::HeadStart) {
            const db::ModEventCar& o = e->opponents[0];
            CarPreview::Pose pose;
            pose.yaw = -page_.car_yaw, pose.distance = car_page_.car_distance, pose.eye = car_page_.car_eye, pose.fov = car_page_.car_fov;
            pose.opacity = level, pose.light_time = clock_;
            const float cw = float(page_.car_width) * px, ch = float(page_.car_height) * px;
            preview_.draw(r, o.label, o.paint, SDL_FRect{X(page_.watch_cx) - cw / 2, Y(page_.car_y), cw, ch}, pose);
            if (const CarCatalog::Car* c = cars_ ? cars_->find(o.label) : nullptr)
                centred(mod_menu::short_car_name(c->name, c->maker), X(page_.watch_cx), Y(page_.allowed_y), white);
            centred(page_.head_start, X(page_.centre_x), Y(page_.target_y), {page_.target_r, page_.target_g, page_.target_b, level});
            const std::string t = std::to_string(head_);
            if (digits_.ok()) digits_.draw(r, t, X(page_.centre_x) - digits_.width(t, px) / 2, Y(page_.digits_y), px, {0.95f, 0.8f, 0.1f, level});
            else centred(t, X(page_.centre_x), Y(page_.digits_y), {0.95f, 0.8f, 0.1f, level});
            const std::string& unit = std::abs(head_) == 1 ? page_.unit_one : page_.unit;
            if (unit_font_.ok()) unit_font_.draw(r, unit, X(page_.centre_x) - unit_font_.width(unit, px) / 2, Y(page_.unit_y), px, white);
            else centred(unit, X(page_.centre_x), Y(page_.unit_y), white);
        }
        // A race against several cars: the opponents (badge and CPF, row by row), the target place (its figure in gold, its
        // suffix after it).
        if (mode_ == Mode::Place || mode_ == Mode::Points) {
            const size_t n = e->opponents.size();
            SDL_Texture* box = picture(page_.cpf_box);
            for (size_t i = 0; i < n; ++i) {
                const db::ModEventCar& o = e->opponents[i];
                const float row = page_.opp_y - page_.opp_lift * float(std::max<int>(0, int(n) - 3)) + page_.opp_step_y * float(i);
                const float bx = page_.opp_cpf_x + page_.opp_step_x * float(i);
                float bw = 0, bh = 0;
                if (box) SDL_GetTextureSize(box, &bw, &bh);
                const float k = page_.opp_cpf_scale, h = page_.opp_badge_height;
                const float box_y = row + (h - bh * k) / 2;
                if (box) {
                    const SDL_FRect d{X(0) + bx * px, box_y * px, bw * k * px, bh * k * px};
                    SDL_SetTextureColorModFloat(box, 1, 1, 1), SDL_SetTextureAlphaModFloat(box, level);
                    SDL_RenderTexture(r, box, nullptr, &d);
                    char c[16];
                    std::snprintf(c, sizeof c, "%.1f", double(cpf(o.label)));
                    if (help_font_.ok())
                        help_font_.draw(r, c, d.x + bw * k * 0.79f * px - help_font_.width(c, px * k * 1.6f) / 2, d.y + (d.h - help_font_.height() * px * k * 1.6f) / 2,
                                        px * k * 1.6f, white);
                }
                if (SDL_Texture* b = badge(o.label)) {
                    float w = 0, hh = 0;
                    SDL_GetTextureSize(b, &w, &hh);
                    const float ww = hh > 0 ? w * h / hh : 0;
                    SDL_SetTextureColorModFloat(b, 1, 1, 1), SDL_SetTextureAlphaModFloat(b, level);
                    const SDL_FRect d{X(0) + (bx - page_.opp_gap) * px - ww * px, row * px, ww * px, h * px};
                    SDL_RenderTexture(r, b, nullptr, &d);
                } else if (const CarCatalog::Car* c = cars_ ? cars_->find(o.label) : nullptr; c && help_font_.ok()) {
                    const std::string name = mod_menu::short_car_name(c->name, c->maker);
                    help_font_.draw(r, name, X(0) + (bx - page_.opp_gap) * px - help_font_.width(name, px), row * px, px, white);
                }
            }
        }
        if (mode_ == Mode::Place) {
            centred(page_.target_place, X(page_.centre_x), Y(page_.target_y), {page_.target_r, page_.target_g, page_.target_b, level});
            std::vector<std::string> sfx;
            for (std::string_view t : gt3r::split(page_.place_suffixes, ',')) sfx.emplace_back(gt3r::trim(t));
            const int p = want_place_;
            const size_t si = p % 100 >= 11 && p % 100 <= 13 ? 3 : p % 10 == 1 ? 0 : p % 10 == 2 ? 1 : p % 10 == 3 ? 2 : 3;
            const std::string t = std::to_string(p), suffix = si < sfx.size() ? sfx[si] : std::string();
            const float w0 = digits_.ok() ? digits_.width(t, px) : 0, w1 = unit_font_.ok() ? unit_font_.width(suffix, px) : 0;
            const float x = X(page_.centre_x) - (w0 + 2 * px + w1) / 2;
            if (digits_.ok()) digits_.draw(r, t, x, Y(page_.digits_y), px, {0.95f, 0.8f, 0.1f, level});
            else centred(t, X(page_.centre_x), Y(page_.digits_y), {0.95f, 0.8f, 0.1f, level});
            if (unit_font_.ok()) unit_font_.draw(r, suffix, x + w0 + 2 * px, page_.place_suffix_y * px, px, white);
        }
        // An overtaking goal: the target cars (its figure in gold), their unit; a championship's target points the same way.
        if (mode_ == Mode::Cars || mode_ == Mode::Points) {
            const bool points = mode_ == Mode::Points;
            centred(points ? page_.target_points : page_.target_cars, X(page_.centre_x), Y(page_.target_y), {page_.target_r, page_.target_g, page_.target_b, level});
            const std::string t = std::to_string(points ? want_points_ : want_cars_);
            if (digits_.ok()) digits_.draw(r, t, X(page_.centre_x) - digits_.width(t, px) / 2, Y(page_.digits_y), px, {0.95f, 0.8f, 0.1f, level});
            else centred(t, X(page_.centre_x), Y(page_.digits_y), {0.95f, 0.8f, 0.1f, level});
            const std::string& unit = points ? page_.points_unit : page_.cars_unit;
            if (unit_font_.ok()) unit_font_.draw(r, unit, X(page_.centre_x) - unit_font_.width(unit, px) / 2, Y(page_.unit_y), px, white);
            else centred(unit, X(page_.centre_x), Y(page_.unit_y), white);
        }
        // The watch, the time allowed and the par in it.
        if (SDL_Texture* w = mode_ == Mode::Time ? picture(page_.watch) : nullptr) {
            SDL_SetTextureColorModFloat(w, page_.watch_grey, page_.watch_grey, page_.watch_grey), SDL_SetTextureAlphaModFloat(w, level);
            const SDL_FRect d{X(page_.watch_x), Y(page_.watch_y), float(page_.watch_width) * px, float(page_.watch_height) * px};
            SDL_RenderTexture(r, w, nullptr, &d);
        }
        if (mode_ == Mode::Time) {
        centred(page_.allowed, X(page_.watch_cx), Y(page_.allowed_y), white);
        centred(secs(allowed_) + "s", X(page_.watch_cx), Y(page_.allowed_y + 22), white);
        centred(page_.par, X(page_.watch_cx), Y(page_.par_y), white);
        centred(par_ > 0 ? secs(par_) + "s" : std::string("-"), X(page_.watch_cx), Y(page_.par_y + 22), white);
        // The target: its line, its figure in gold, its unit; the arrows either side, lit a moment as they are used.
        centred(page_.target, X(page_.centre_x), Y(page_.target_y), {page_.target_r, page_.target_g, page_.target_b, level});
        const std::string t = secs(target_);
        if (digits_.ok()) digits_.draw(r, t, X(page_.centre_x) - digits_.width(t, px) / 2, Y(page_.digits_y), px, {0.95f, 0.8f, 0.1f, level});
        else centred(t, X(page_.centre_x), Y(page_.digits_y), {0.95f, 0.8f, 0.1f, level});
        if (unit_font_.ok()) unit_font_.draw(r, page_.unit, X(page_.centre_x) - unit_font_.width(page_.unit, px) / 2, Y(page_.unit_y), px, white);
        else centred(page_.unit, X(page_.centre_x), Y(page_.unit_y), white);
        }
        // The arrows (under the cursor: as the items are), lit a moment as they are used.
        const auto arrow = [&](const std::string& path, int x, int y, float lit, bool under) {
            SDL_Texture* a = picture(path);
            if (!a) return;
            float w = 0, h = 0;
            SDL_GetTextureSize(a, &w, &h);
            const SDL_FColor c = lit > 0 ? SDL_FColor{1, 1, 1, level} : SDL_FColor{0.8f, 0.8f, 0.8f, level};
            mod_menu::draw_picture_item(r, a, home_, X(x), Y(y), w * px, h * px, px, c, under, clock_);
        };
        if (mode_ != Mode::Joker) {
            arrow(page_.less, page_.less_x, page_.less_y, less_lit_, cursor_ == 0);
            arrow(page_.more, page_.more_x, page_.more_y, more_lit_, cursor_ == 1);
        }
        // The joker item: dimmed with no jokers held, "play" with some, "played" once one is; the go item.
        const bool held = jokers() > 0;
        const std::string& jw = joker_ ? page_.joker_played : held ? page_.play_joker : page_.joker;
        mod_menu::draw_item(r, items_font_, home_, jw, X(page_.joker_x), Y(page_.joker_y), px, level, cursor_ == 2, clock_, !held && !joker_);
        mod_menu::draw_item(r, items_font_, home_, page_.go, X(page_.go_x), Y(page_.go_y), px, level, cursor_ == 3, clock_);
    }

private:
    const db::ModEvent* event() const {
        if (chapter_ >= data_.chapters.size() || event_ >= data_.chapters[chapter_].events.size()) return nullptr;
        return &data_.chapters[chapter_].events[event_];
    }
    long long lowest() const { return std::max(100LL, std::min(par_ > 0 ? par_ : 100LL, allowed_)); }

public:
    // What an event's setup page sets: a target time (a time goal), a one-on-one's head start (one opponent, one race, to
    // win), or nothing but the joker (another race against cars, with jokers in the list); None: no setup page.
    enum class Mode { None, Time, HeadStart, Joker, Cars, Place, Points };
    static int most_points(const db::ModEvent& e) { return std::max(e.points, db::series_races(e) * db::series_points(0)); }
    static Mode setup_mode(const db::ModEvent& e, bool jokers = true) {
        if (e.goal == db::ModEvent::Goal::Overtake) return Mode::Cars;
        if (e.goal == db::ModEvent::Goal::Lap || e.goal == db::ModEvent::Goal::Average || e.goal == db::ModEvent::Goal::Time) return Mode::Time;
        if (e.goal == db::ModEvent::Goal::Win && e.opponents.size() == 1 && e.more.empty()) return Mode::HeadStart;
        if (e.goal == db::ModEvent::Goal::Win && e.opponents.size() > 1 && e.more.empty()) return Mode::Place;
        if (e.goal == db::ModEvent::Goal::Points && e.points > 0) return Mode::Points;
        return jokers ? Mode::Joker : Mode::None;
    }

private:

    db::ModEventList::SetupPage page_;
    db::ModEventList::EventPage car_page_;
    PictureFont digits_, unit_font_;
    size_t chapter_ = 0, event_ = 0;
    std::shared_ptr<CarCatalog> cars_;
    CarPreview preview_;
    long long allowed_ = 0, par_ = 0, target_ = 0;
    float held_ = 0, less_lit_ = 0, more_lit_ = 0; // (held_: Cross held on an arrow)
    bool went_ = false;
    bool joker_ = false; // a joker played on the race (spent with its result)
    int cursor_ = 3;     // the left arrow, the right one, the joker item, the go item
    Mode mode_ = Mode::Time;
    int head_ = 0; // the opponent's head start (seconds; below 0 the player's)
    int want_cars_ = 0; // an overtaking goal's target cars
    int want_place_ = 1; // a race's target place (from 1)
    int want_points_ = 0; // a championship's target points
};

class ModEventScreen : public ModChapterBase {
public:
    ModEventScreen(App& app, std::string list, std::string music, size_t chapter, size_t event)
        : ModChapterBase(app, std::move(list), std::move(music)), chapter_(chapter), event_(event), cars_(CarCatalog::of(app)), preview_(app) {
        if (data_.event_page) page_ = *data_.event_page;
        garage_ = data_.garage_page.has_value() && data_.garage_slots > 0;
        cursor_ = 2; // (on Continue)
        // The car's name: the help text's font (every letter and figure), larger.
        if (!home_.help_font.empty() && app.vfs() && name_font_.load(app.renderer(), *app.vfs(), home_.help_font))
            name_font_.set_scale(name_font_.scale() * kNameSize);
        if (const std::optional<PickedCar> car = driven()) preview_.prepare(car->label, car->paint); // (built while the page opens)
    }

    void update(App& app, double dt) override {
        step(app, dt);
        car_since_ += float(dt);
        if (!event() || app.menu().pressed(PadButton::Triangle)) return app.pop();
        const int was = cursor_;
        const int first = garage_ ? 0 : 1; // (Change car only with a garage page)
        if (app.menu().pressed(PadButton::Up) && cursor_ > first) cursor_--, beep("cursor");
        if (app.menu().pressed(PadButton::Down) && cursor_ < 2) cursor_++, beep("cursor");
        if (cursor_ != was) help_since_ = 0;
        if (app.menu().pressed(PadButton::Cross) || app.menu().pressed(PadButton::Start)) {
            beep("ok");
            if (cursor_ == 0) return app.push(make_mod_garage_screen(app, list_, music_, true));
            const bool with_jokers = data_.kudos && data_.kudos->jokers_every > 0;
            if (cursor_ == 2 && data_.setup_page && ModSetupScreen::setup_mode(*event(), with_jokers) != ModSetupScreen::Mode::None)
                return app.push(std::make_unique<ModSetupScreen>(app, list_, music_, chapter_, event_));
            if (cursor_ == 2 && data_.intro_page) return app.push(std::make_unique<ModIntroScreen>(app, list_, music_, chapter_, event_));
            app.push(make_mod_list_screen(app, list_, music_, false, event()->id, cursor_ == 1 ? ModListGo::Practice : ModListGo::Race));
        }
    }

    void render(App&, Ui& ui) override {
        float px = 1, x0 = 0, level = 0;
        const db::ModEvent* e = event();
        backdrop(ui, px, x0, level, e ? e->backdrop : std::string(), page_.backdrop_dim);
        SDL_Renderer* r = app_.renderer();
        if (!e) return;
        const auto X = [&](int v) { return x0 + float(v) * px; };
        const auto Y = [&](int v) { return float(v) * px; };
        draw_route(*e, x0, px, level); // (under the car)
        mod_menu::draw_tab(ui, r, help_font_, page_.title, x0, px, level, clock_);
        // The car it is raced in, its name over it.
        if (const std::optional<PickedCar> car = driven()) {
            if (car->label != shown_) shown_ = car->label, car_since_ = 0;
            CarPreview::Pose pose;
            pose.yaw = page_.car_yaw, pose.distance = page_.car_distance, pose.eye = page_.car_eye, pose.fov = page_.car_fov, pose.opacity = level;
            pose.light_time = clock_; // (the Arcade car select's lights turning round it)
            const SDL_FRect at{X(page_.car_x), Y(page_.car_y), float(page_.car_width) * px, float(page_.car_height) * px};
            preview_.draw(r, car->label, car->paint, at, pose);
            // Its badge over it, else its name as a badge would say it.
            if (SDL_Texture* b = badge(car->label)) {
                SDL_SetTextureColorModFloat(b, 1, 1, 1), SDL_SetTextureAlphaModFloat(b, level);
                const SDL_FRect d{X(page_.name_x), Y(page_.name_y), float(page_.badge_width) * px, float(page_.badge_height) * px};
                SDL_RenderTexture(r, b, nullptr, &d);
            } else if (const CarCatalog::Car* c = cars_ ? cars_->find(car->label) : nullptr; c && name_font_.ok()) {
                mod_menu::draw_item(r, name_font_, home_, mod_menu::short_car_name(c->name, c->maker), X(page_.name_x), Y(page_.name_y), px, level,
                                    false, clock_, false, float(page_.car_width) * px);
            }
        }
        // The kind's logo, centred.
        if (SDL_Texture* logo = [&]() -> SDL_Texture* { const db::ModEventList::Kind* k = kind_of(*e); return k ? picture(k->logo) : nullptr; }()) {
            float w = 0, h = 0;
            SDL_GetTextureSize(logo, &w, &h);
            draw_picture(logo, X(page_.logo_x) - w * px / 2, Y(page_.logo_y), px, {1, 1, 1, level});
        }
        // The goal, or the help of the item under the cursor: wrapped and centred, brightened in as the help text is.
        const std::string text = cursor_ == 0 ? page_.help_change_car : cursor_ == 1 ? page_.help_practice : goal_words(page_, *e);
        const float shown = help_since_ - home_.help_delay;
        const float a = level * (home_.help_fade > 0 ? std::clamp(shown / home_.help_fade, 0.0f, 1.0f) : shown >= 0 ? 1.0f : 0.0f);
        if (help_font_.ok() && a > 0) {
            float y = Y(page_.text_y);
            for (const std::string& l : help_font_.wrap(text, float(page_.text_width) * px, px)) {
                const float lx = X(page_.text_x) - help_font_.width(l, px) / 2;
                if (home_.help_shadow_a > 0)
                    help_font_.draw(r, l, lx + home_.help_shadow_x * px, y + home_.help_shadow_y * px, px, {0, 0, 0, home_.help_shadow_a * a});
                help_font_.draw(r, l, lx, y, px, {0.9f, 0.9f, 0.9f, a});
                y += (help_font_.height() + 3) * px;
            }
        }
        // The items.
        const std::string labels[3] = {page_.change_car, page_.practice, page_.go};
        for (int i = garage_ ? 0 : 1; i < 3; ++i)
            mod_menu::draw_item(r, items_font_, home_, labels[i], X(page_.items_x), Y(page_.items_y + i * page_.item_step), px, level, i == cursor_, clock_);
    }

private:
    const db::ModEvent* event() const {
        if (chapter_ >= data_.chapters.size() || event_ >= data_.chapters[chapter_].events.size()) return nullptr;
        return &data_.chapters[chapter_].events[event_];
    }

    static constexpr float kNameSize = 2.0f; // the car's name (without a badge), to the help text
    db::ModEventList::EventPage page_;
    PictureFont name_font_;
    size_t chapter_ = 0, event_ = 0;
    std::shared_ptr<CarCatalog> cars_;
    CarPreview preview_;
    bool garage_ = false;
    int cursor_ = 2;
    float car_since_ = 0;
    std::string shown_;
};

// The page before an event's page for an event already raced for Kudos ([event_page] retry_warning): the Kudos count at
// the top left, the warning's lines centred (its [RED] line red), the event's Kudos under them; Cross on to the event's
// page, Triangle back to the chapter's.
class ModWarningScreen : public ModChapterBase {
public:
    ModWarningScreen(App& app, std::string list, std::string music, size_t chapter, size_t index)
        : ModChapterBase(app, std::move(list), std::move(music)), chapter_(chapter), event_(index) {
        if (data_.event_page) text_ = data_.event_page->retry_warning;
    }
    void update(App& app, double dt) override {
        step(app, dt);
        if (app.menu().pressed(PadButton::Triangle)) return beep("ok"), app.pop();
        if (!app.menu().pressed(PadButton::Cross) && !app.menu().pressed(PadButton::Start)) return;
        beep("ok");
        app.pop();
        app.push(std::make_unique<ModEventScreen>(app, list_, music_, chapter_, event_));
    }
    void render(App&, Ui& ui) override {
        float px = 1, x0 = 0, level = 0;
        backdrop(ui, px, x0, level);
        draw_kudos(x0, px, level);
        if (chapter_ >= data_.chapters.size() || event_ >= data_.chapters[chapter_].events.size() || !help_font_.ok()) return;
        SDL_Renderer* r = app_.renderer();
        constexpr float kSize = 1.1f, kCentre = 328, kTop = 163, kWidth = 390, kStep = 24.5f;
        const float cx = x0 + kCentre * px;
        float y = kTop * px;
        for (const MarkedLine& m : marked_lines(text_)) {
            const SDL_FColor c = m.red ? SDL_FColor{0.86f, 0.1f, 0.1f, level} : SDL_FColor{0.9f, 0.9f, 0.9f, level};
            for (const std::string& l : help_font_.wrap(m.text, kWidth * px / kSize, px)) {
                const float lx = cx - help_font_.width(l, px) * kSize / 2;
                help_font_.draw(r, l, lx + 2 * px, y + 2 * px, px, {0, 0, 0, 0.7f * level}, kSize);
                help_font_.draw(r, l, lx, y, px, c, kSize);
                y += kStep * px;
            }
        }
        draw_kudos_at(cx, y, px, level, event_kudos(data_.chapters[chapter_].events[event_]).value_or(0.0f));
    }

private:
    size_t chapter_ = 0, event_ = 0;
    std::string text_;
};

// An event's special race ([special_page]; its `special`). Before: the page before its event's page, what the special
// race asks (the car, the hours, the Kudos to win; not valid now: said), Cross on to the event's page, Triangle back.
// Result: after its race's Kudos (the race's verdict kept as <list>#special_race), the target and the Kudos won, passed
// or failed; Cross on, to the reward's page when passed (a car: it standing, its challenge open in the showroom), else back
// to the chapter's page.
class ModSpecialScreen : public ModChapterBase {
public:
    enum class Mode { Before, Result, Reward };
    ModSpecialScreen(App& app, std::string list, std::string music, size_t chapter, size_t index, Mode mode)
        : ModChapterBase(app, std::move(list), std::move(music)), chapter_(chapter), event_(index), mode_(mode), cars_(CarCatalog::of(app)), preview_(app) {
        if (data_.special_page) page_ = *data_.special_page;
        if (data_.results_page) figure_scale_ = data_.results_page->figure_scale, mark_scale_ = data_.results_page->mark_scale;
        const db::ModEvent* e = event();
        if (!e) return;
        // (a car reward: "car <label>")
        if (const std::string& w = e->special_reward; w.size() > 4 && (w.compare(0, 4, "car ") == 0 || w.compare(0, 4, "Car ") == 0))
            reward_car_ = std::string(gt3r::trim(std::string_view(w).substr(4)));
        if (mode == Mode::Result) {
            const std::string v = app.config().get(kEventsSection, list_ + "#special_race").value_or("");
            verdict_ = v.size() > e->id.size() + 1 && v.compare(0, e->id.size() + 1, e->id + ",") == 0 ? v.back() : '-';
            app.config().set(kEventsSection, list_ + "#special_race", ""); // (said once)
            app.save_config();
            gained_ = event_kudos(*e).value_or(0.0f);
        }
        if (mode == Mode::Reward && !reward_car_.empty()) preview_.prepare(reward_car_, 0);
    }

    void update(App& app, double dt) override {
        step(app, dt);
        const db::ModEvent* e = event();
        if (!e) return app.pop();
        const bool go = app.menu().pressed(PadButton::Cross) || app.menu().pressed(PadButton::Start);
        if (mode_ == Mode::Before) {
            if (app.menu().pressed(PadButton::Triangle)) return beep("ok"), app.pop();
            if (!go) return;
            beep("ok");
            app.pop();
            if (data_.event_page && !data_.event_page->retry_warning.empty() && event_kudos(*e))
                app.push(std::make_unique<ModWarningScreen>(app, list_, music_, chapter_, event_));
            else if (data_.event_page) app.push(std::make_unique<ModEventScreen>(app, list_, music_, chapter_, event_));
            else app.push(make_mod_list_screen(app, list_, music_, false, e->id));
            return;
        }
        if (!go && !app.menu().pressed(PadButton::Triangle)) return;
        beep("ok");
        if (mode_ == Mode::Result && verdict_ == '1' && !reward_car_.empty()) {
            app.pop();
            return app.push(std::make_unique<ModSpecialScreen>(app, list_, music_, chapter_, event_, Mode::Reward));
        }
        app.pop_back(); // (back to the chapter's page)
    }

    void render(App&, Ui& ui) override {
        float px = 1, x0 = 0, level = 0;
        backdrop(ui, px, x0, level, mode_ == Mode::Reward ? page_.reward_backdrop : page_.backdrop, home_.dim);
        SDL_Renderer* r = app_.renderer();
        mod_menu::draw_tab(ui, r, help_font_, mode_ == Mode::Reward ? page_.reward_title : page_.title, x0, px, level, clock_);
        const db::ModEvent* e = event();
        if (!e) return;
        const auto X = [&](int v) { return x0 + float(v) * px; };
        const auto Y = [&](int v) { return float(v) * px; };
        // A line centred on cx, its top at y, its shadow under it.
        const auto centred = [&](const PictureFont& f, const std::string& t, float cx, float y, SDL_FColor c, float mul = 1) {
            if (!f.ok() || t.empty()) return;
            const float x = cx - f.width(t, px) * mul / 2;
            f.draw(r, t, x + 2 * px, y + 2 * px, px, {0, 0, 0, 0.7f * c.a}, mul);
            f.draw(r, t, x, y, px, c, mul);
        };
        const SDL_FColor grey{0.85f, 0.85f, 0.85f, level}, white{0.95f, 0.95f, 0.95f, level};
        if (mode_ == Mode::Reward) {
            if (!reward_car_.empty()) {
                CarPreview::Pose pose;
                pose.yaw = page_.car_yaw + clock_ * 12, pose.opacity = level, pose.light_time = clock_;
                preview_.draw(r, reward_car_, 0, SDL_FRect{X(page_.car_x0), Y(page_.car_y0), float(page_.car_width) * px, float(page_.car_height) * px}, pose);
            }
            centred(help_font_, page_.new_car, X(page_.reward_text_x), Y(page_.reward_text_y), white, page_.words_scale);
            return;
        }
        centred(items_font_, page_.heading, X(page_.heading_x), Y(page_.heading_y), grey);
        if (mode_ == Mode::Before) {
            centred(help_font_, page_.car, X(page_.car_x), Y(page_.words_y), white, page_.words_scale);
            centred(help_font_, page_.time, X(page_.time_x), Y(page_.words_y), white, page_.words_scale);
            std::string car = page_.none, hours = page_.none;
            if (!e->special_car.empty()) {
                const CarCatalog::Car* c = cars_ ? cars_->find(e->special_car) : nullptr;
                car = c ? mod_menu::short_car_name(c->name, c->maker) : e->special_car;
                for (char& ch : car) ch = char(std::toupper(static_cast<unsigned char>(ch)));
            }
            if (e->special_from >= 0) hours = hours_text(e->special_from, e->special_to);
            centred(items_font_, car, X(page_.car_x), Y(page_.values_y), grey, page_.values_scale);
            centred(items_font_, hours, X(page_.time_x), Y(page_.values_y), grey, page_.values_scale);
            target_block(page_.race, page_.target, e->special, X(page_.target_x), Y(page_.target_y), px, level);
            if (!valid(*e)) centred(items_font_, page_.not_valid, X(page_.verdict_x), Y(page_.verdict_y), {0.85f, 0.12f, 0.1f, level}, page_.values_scale);
            return;
        }
        // The result: the target, the Kudos won, the verdict stamped over them and said under them.
        target_block(page_.race, page_.target, e->special, X(page_.result_target_x), Y(page_.result_y), px, level);
        target_block(page_.kudos, page_.gained, gained_, X(page_.result_gained_x), Y(page_.result_y), px, level);
        const bool passed = verdict_ == '1';
        centred(help_font_, passed ? page_.achieved : page_.not_achieved, X(page_.verdict_x), Y(page_.verdict_y), white, page_.words_scale);
        if (items_font_.ok()) {
            const std::string stamp = passed ? page_.passed : verdict_ == '-' ? page_.not_valid : page_.failed;
            const float a = level * std::clamp((clock_ - 0.6f) / 0.15f, 0.0f, 1.0f), grow = 1 + 0.6f * (1 - std::clamp((clock_ - 0.6f) / 0.15f, 0.0f, 1.0f));
            items_font_.draw_turned(r, stamp, X(page_.stamp_x), Y(page_.stamp_y), px, {0.8f, 0.06f, 0.06f, 0.85f * a}, page_.stamp_angle, page_.stamp_scale * grow);
        }
    }

private:
    const db::ModEvent* event() const {
        if (chapter_ >= data_.chapters.size() || event_ >= data_.chapters[chapter_].events.size()) return nullptr;
        return &data_.chapters[chapter_].events[event_];
    }
    // The special race's car and hours hold now (the car driven, the time there).
    bool valid(const db::ModEvent& e) const {
        if (!e.special_car.empty()) {
            const std::optional<PickedCar> car = driven();
            if (!car || car->label != e.special_car) return false;
        }
        return db::special_hours_hold(e, (long long)std::time(nullptr));
    }
    // The hours as the page's words: its two figures hh.mm (a `hours` not of two "%.2f": "hh.mm - hh.mm").
    std::string hours_text(int from, int to) const {
        const double a = from / 100 + (from % 100) / 100.0, b = to / 100 + (to % 100) / 100.0;
        const std::string& f = page_.hours;
        size_t n = 0, pct = 0;
        for (size_t at = f.find("%.2f"); at != std::string::npos; at = f.find("%.2f", at + 4)) ++n;
        for (const char c : f) pct += c == '%';
        char b2[64];
        if (n == 2 && pct == 2) std::snprintf(b2, sizeof b2, f.c_str(), a, b);
        else std::snprintf(b2, sizeof b2, "%.2f - %.2f", a, b);
        return b2;
    }
    // Two words right-aligned one over the other before x, the Kudos mark after them and the figure after it, the
    // figure's foot on the second word's (y: the first word's top).
    void target_block(const std::string& w1, const std::string& w2, float value, float x, float y, float px, float level) {
        SDL_Renderer* r = app_.renderer();
        const float line = items_font_.ok() ? items_font_.height() * px * 0.85f : 18 * px;
        const auto word = [&](const std::string& w, float wy) {
            if (!items_font_.ok() || w.empty()) return;
            const float wx = x - items_font_.width(w, px) * 0.85f;
            items_font_.draw(r, w, wx + 2 * px, wy + 2 * px, px, {0, 0, 0, 0.7f * level}, 0.85f);
            items_font_.draw(r, w, wx, wy, px, {0.9f, 0.9f, 0.9f, level}, 0.85f);
        };
        word(w1, y), word(w2, y + line);
        const float foot = y + 2 * line;
        SDL_Texture* mark = picture(home_.kudos_mark);
        float mw = 0, mh = 0;
        if (mark) SDL_GetTextureSize(mark, &mw, &mh);
        const float mx = x + 8 * px, my = foot - mh * mark_scale_ * px * 0.72f;
        if (mark) draw_picture(mark, mx, my, px, {1, 1, 1, level}, mark_scale_);
        if (kudos_font_.ok()) {
            char b[32];
            std::snprintf(b, sizeof b, "%.1f", double(value));
            const float fs = px * figure_scale_;
            kudos_font_.draw(r, b, mx + mw * mark_scale_ * 0.92f * px, foot - kudos_font_.height() * fs, fs, {0.85f, 0.85f, 0.85f, level});
        }
    }

    size_t chapter_ = 0, event_ = 0;
    Mode mode_;
    db::ModEventList::SpecialPage page_;
    std::shared_ptr<CarCatalog> cars_;
    CarPreview preview_;
    std::string reward_car_;
    char verdict_ = '-'; // (the race's: 1 passed, 0 failed, - not valid)
    float gained_ = 0, figure_scale_ = 1.5f, mark_scale_ = 0.8f;
};

class ModChapterScreen : public ModChapterBase {
public:
    bool back_stop() const override { return true; } // (the results page comes back here)
    ModChapterScreen(App& app, std::string list, std::string music, size_t chapter) : ModChapterBase(app, std::move(list), std::move(music)), chapter_(chapter) {
        if (data_.chapter_page) page_ = *data_.chapter_page;
    }

    void update(App& app, double dt) override {
        step(app, dt);
        if (chapter_ >= data_.chapters.size() || app.menu().pressed(PadButton::Triangle)) return app.pop();
        const std::vector<db::ModEvent>& events = data_.chapters[chapter_].events;
        const int n = int(events.size());
        if (n == 0) return;
        if (app.menu().pressed(PadButton::Left)) cursor_ = (cursor_ + n - 1) % n, beep("cursor");
        if (app.menu().pressed(PadButton::Right)) cursor_ = (cursor_ + 1) % n, beep("cursor");
        if (app.menu().pressed(PadButton::Cross) || app.menu().pressed(PadButton::Start)) {
            if (!event_open(chapter_, events[size_t(cursor_)])) return; // (not enough Kudos yet)
            beep("ok");
            // (a special race not won yet on it: its page first)
            if (const db::ModEvent& e = events[size_t(cursor_)]; e.special > 0 && !special_won(e))
                app.push(std::make_unique<ModSpecialScreen>(app, list_, music_, chapter_, size_t(cursor_), ModSpecialScreen::Mode::Before));
            // (already raced for Kudos: the warning's page first)
            else if (data_.event_page && !data_.event_page->retry_warning.empty() && event_kudos(events[size_t(cursor_)]))
                app.push(std::make_unique<ModWarningScreen>(app, list_, music_, chapter_, size_t(cursor_)));
            else if (data_.event_page) app.push(std::make_unique<ModEventScreen>(app, list_, music_, chapter_, size_t(cursor_)));
            else app.push(make_mod_list_screen(app, list_, music_, false, events[size_t(cursor_)].id));
        }
    }

    void render(App&, Ui& ui) override {
        float px = 1, x0 = 0, level = 0;
        backdrop(ui, px, x0, level);
        SDL_Renderer* r = app_.renderer();
        if (chapter_ >= data_.chapters.size()) return;
        const db::ModEventChapter& ch = data_.chapters[chapter_];
        const ModEventListPageCtx g{page_, x0, px};
        mod_menu::draw_tab(ui, r, help_font_, page_.title, x0, px, level, clock_);
        draw_kudos(x0, px, level);
        // The box: a light frame, a darker line in it, the dark inside.
        const float bx = g.x(page_.box_x), by = g.y(page_.box_y), bw = page_.box_width * px, bh = page_.box_height * px;
        ui.fill(bx, by, bw, bh, Color{115, 117, 117, u8(255 * level)});
        ui.fill(bx + 1 * px, by + 1 * px, bw - 2 * px, bh - 2 * px, Color{84, 84, 85, u8(255 * level)});
        ui.fill(bx + 2 * px, by + 2 * px, bw - 4 * px, bh - 4 * px, Color{2, 4, 6, u8(235 * level)});
        if (!ch.events.empty()) {
            const db::ModEvent& e = ch.events[size_t(std::clamp(cursor_, 0, int(ch.events.size()) - 1))];
            const db::ModEventList::Kind* k = kind_of(e);
            if (SDL_Texture* logo = k ? picture(k->logo) : nullptr) draw_picture(logo, bx + 16 * px, by + 9 * px, px, {1, 1, 1, level});
            else if (help_font_.ok()) help_font_.draw(r, e.kind.empty() ? e.name : e.kind, bx + 16 * px, by + 12 * px, px, {kGold.r, kGold.g, kGold.b, level});
            if (help_font_.ok()) {
                // Where it runs, made smaller (to three quarters) then narrower to stay in the box.
                const std::string where = e.where.empty() ? e.name : e.where;
                const float room = bw - 32 * px, w = help_font_.width(where, px), k = w > room ? room / w : 1;
                help_font_.draw(r, where, bx + 16 * px, by + 39 * px + help_font_.height() * px * (1 - std::max(0.75f, k)) / 2, px,
                                {0.5f, 0.63f, 0.75f, level}, k, std::max(0.75f, k));
                if (event_open(chapter_, e)) {
                    // (its state, and the Kudos its last race won)
                    std::string state = won(e) ? page_.won : page_.not_raced;
                    if (const std::optional<float> k = event_kudos(e)) {
                        char b[48];
                        std::snprintf(b, sizeof b, "%s%.1f Kudos", won(e) ? ", " : "", double(*k));
                        state = (won(e) ? state : std::string()) + b;
                    }
                    help_font_.draw(r, state, bx + 16 * px, by + 89 * px, px, {0.63f, 0.63f, 0.63f, level});
                }
                else {
                    char b[64];
                    std::snprintf(b, sizeof b, "%s %.1f", page_.locked.c_str(), double(e.kudos));
                    help_font_.draw(r, b, bx + 16 * px, by + 89 * px, px, {0.75f, 0.56f, 0.0f, level});
                }
            }
        }
        // The chapter's label, the note on the right.
        if (help_font_.ok()) {
            help_font_.draw(r, label_of(ch), g.x(page_.label_x), g.y(page_.label_y), px, {0.56f, 0.63f, 0.56f, level});
            const std::string note = chapter_won(chapter_) ? page_.note_won : page_.note_open;
            float y = g.y(page_.note_y);
            for (std::string_view l : gt3r::split(note, '|')) {
                const std::string line(gt3r::trim(l));
                help_font_.draw(r, line, g.x(page_.note_x) - help_font_.width(line, px), y, px, {0.78f, 0.78f, 0.78f, level});
                y += (help_font_.height() + 2) * px;
            }
        }
        // The strip: each event's icon in its box, a won one's mark over it, the one under the cursor framed in red.
        for (size_t i = 0; i < ch.events.size(); ++i) {
            const db::ModEvent& e = ch.events[i];
            const float s = page_.icon_size * px, x = g.x(page_.icons_x + int(i) * page_.icon_step), y = g.y(page_.icons_y);
            const bool under = int(i) == cursor_;
            const Color frame = under ? Color{200, 30, 20, u8(255 * level)} : Color{150, 150, 150, u8(200 * level)};
            ui.fill(x, y, s, 1 * px, frame), ui.fill(x, y + s - 1 * px, s, 1 * px, frame);
            ui.fill(x, y, 1 * px, s, frame), ui.fill(x + s - 1 * px, y, 1 * px, s, frame);
            const db::ModEventList::Kind* k = kind_of(e);
            const float lit = event_open(chapter_, e) ? 1.0f : 0.35f; // (one not open yet dimmed)
            if (SDL_Texture* icon = k ? picture(k->icon) : nullptr)
                mod_menu::draw_picture_item(r, icon, home_, x, y, s, s, px, {lit, lit, lit, level}, under, clock_);
            else if (help_font_.ok())
                help_font_.draw(r, std::to_string(i + 1), x + 6 * px, y + 10 * px, px, {1, 1, 1, level});
            if (won(e))
                if (SDL_Texture* m = picture(page_.done_mark)) {
                    SDL_SetTextureColorModFloat(m, kGold.r, kGold.g, kGold.b), SDL_SetTextureAlphaModFloat(m, level);
                    const SDL_FRect d{x + s * 0.35f, y - s * 0.3f, s * 0.8f, s * 0.8f};
                    SDL_RenderTexture(r, m, nullptr, &d);
                }
        }
    }

private:
    struct ModEventListPageCtx {
        const db::ModEventList::ChapterPage& p;
        float x0, px;
        float x(int v) const { return x0 + float(v) * px; }
        float y(int v) const { return float(v) * px; }
    };
    db::ModEventList::ChapterPage page_;
    size_t chapter_ = 0;
    int cursor_ = 0;
};

class ModChaptersScreen : public ModChapterBase {
public:
    ModChaptersScreen(App& app, std::string list, std::string music) : ModChapterBase(app, std::move(list), std::move(music)) {
        if (data_.chapters_page) page_ = *data_.chapters_page;
        mark_ = picture(page_.mark);
        // The cursor on the last chapter open.
        for (size_t c = 0; c < data_.chapters.size(); ++c)
            if (chapter_open(c)) cursor_ = int(c);
        glide_ = float(cursor_) - 1.5f; // (the chapters come in from below)
        welcome_ = !page_.welcome.empty() && help_font_.ok();
        welcome_left_ = page_.welcome_time;
        LOG_INFO("Chapters page of %s: %zu chapters", list_.c_str(), data_.chapters.size());
    }

    void update(App& app, double dt) override {
        step(app, dt);
        // The welcome first, alone, until any button (or welcome_time seconds, when it has one); the chapters come in after it.
        if (welcome_) {
            welcome_since_ += float(dt);
            bool any = false;
            for (size_t b = 0; b < gt3r::kPadButtonCount; ++b) any = any || app.menu().pressed(PadButton(b));
            if (any || (welcome_left_ > 0 && welcome_since_ >= welcome_left_)) welcome_ = false, glide_ = float(cursor_) - 1.5f, help_since_ = 0;
            return;
        }
        glide_ += (float(cursor_) - glide_) * std::min(1.0f, float(dt) * 9);
        const int n = int(data_.chapters.size());
        if (n == 0 || app.menu().pressed(PadButton::Triangle)) return app.pop();
        const int was = cursor_;
        if (app.menu().pressed(PadButton::Up) && cursor_ + 1 < n) cursor_++, beep("cursor");
        if (app.menu().pressed(PadButton::Down) && cursor_ > 0) cursor_--, beep("cursor");
        if (cursor_ != was && chapter_open(size_t(was)) != chapter_open(size_t(cursor_))) help_since_ = 0;
        if (app.menu().pressed(PadButton::Cross) || app.menu().pressed(PadButton::Start)) {
            if (!chapter_open(size_t(cursor_))) return;
            beep("ok");
            app.push(make_mod_chapter_screen(app, list_, music_, size_t(cursor_)));
        }
    }

    void render(App&, Ui& ui) override {
        float px = 1, x0 = 0, level = 0;
        backdrop(ui, px, x0, level);
        SDL_Renderer* r = app_.renderer();
        if (welcome_) {
            // Each line its own greeting, opened over kWelcomeOpen as the game's own.
            const float fade = std::clamp(welcome_since_ / kWelcomeOpen, 0.0f, 1.0f);
            float y = float(page_.welcome_y) * px;
            u32 seed = 1;
            for (std::string_view l : gt3r::split(page_.welcome, '|')) {
                mod_menu::draw_greeting(r, help_font_, std::string(gt3r::trim(l)), x0 + 320 * px, y, px, {0.85f, 0.85f, 0.85f, level}, fade,
                                        welcome_since_, seed++, home_.help_shadow_x, home_.help_shadow_y, home_.help_shadow_a);
                y += float(page_.welcome_step) * px;
            }
            return;
        }
        mod_menu::draw_tab(ui, r, help_font_, page_.title, x0, px, level, clock_);
        draw_kudos(x0, px, level);
        // Each chapter at its place from the one under the cursor, as the list glides there.
        for (size_t c = 0; c < data_.chapters.size(); ++c) {
            const float y = float(page_.y) - (float(c) - glide_) * float(page_.step);
            if (y < -60 || y > 520) continue;
            const db::ModEventChapter& ch = data_.chapters[c];
            const bool under = int(c) == cursor_, open = chapter_open(c);
            const float dim = under ? 1.0f : 0.5f;
            const float lx = x0 + float(page_.x) * px, ly = y * px;
            if (mark_) {
                SDL_SetTextureColorModFloat(mark_, kGold.r * dim, kGold.g * dim, kGold.b * dim), SDL_SetTextureAlphaModFloat(mark_, level);
                float w = 0, h = 0;
                SDL_GetTextureSize(mark_, &w, &h);
                const SDL_FRect d{lx + float(page_.mark_x) * px, ly + float(page_.mark_y) * px, w * px, h * px};
                SDL_RenderTexture(r, mark_, nullptr, &d);
            }
            if (help_font_.ok() && !ch.rank.empty())
                help_font_.draw(r, ch.rank, lx + float(page_.rank_dx) * px, ly + float(page_.rank_dy) * px, px,
                                {kGold.r * dim, kGold.g * dim, kGold.b * dim, level});
            mod_menu::draw_item(r, items_font_, home_, label_of(ch), lx, ly, px, level, under && open, clock_, !under || !open);
        }
        if (cursor_ >= 0 && size_t(cursor_) < data_.chapters.size()) {
            const bool open = chapter_open(size_t(cursor_));
            mod_menu::draw_help(r, help_font_, home_, open ? page_.help_title : std::string(), open ? page_.help : page_.help_locked, x0, px, level, help_since_);
        }
    }

private:
    static constexpr float kWelcomeOpen = 1.0f; // (seconds)
    db::ModEventList::ChaptersPage page_;
    SDL_Texture* mark_ = nullptr;
    bool welcome_ = false;                       // (the welcome shown, not yet the chapters)
    float welcome_left_ = 0, welcome_since_ = 0; // (welcome_time: 0, until a button; seconds it has been shown)
    int cursor_ = 0;
    float glide_ = 0;
};

} // namespace

std::unique_ptr<Screen> make_mod_chapters_screen(App& app, const std::string& list, const std::string& music) {
    return std::make_unique<ModChaptersScreen>(app, list, music);
}
// The results page ([results_page]) after an event's race worth Kudos: the chapter's count at the top left going from
// before the race to after it in steps (the event's last Kudos off, then the race's skill, style and penalty, or its lost
// figure), each step's word and figure in the middle, the Kudos still wanted for the chapter's next event not open under
// them. Cross or Start: all counted at once, then back.
class ModResultsScreen : public ModChapterBase {
public:
    ModResultsScreen(App& app, std::string list, std::string music, const std::string& event_id) : ModChapterBase(app, std::move(list), std::move(music)) {
        if (data_.results_page) page_ = *data_.results_page;
        for (size_t c = 0; c < data_.chapters.size(); ++c)
            for (const db::ModEvent& e : data_.chapters[c].events)
                if (e.id == event_id) chapter_ = c, event_ = &e;
        if (!event_) return;
        // The jokers the race brought (settled with its result), said once.
        if (const std::optional<std::string> g = app.config().get(kEventsSection, list_ + "#jokers_new")) {
            gained_ = std::atoi(g->c_str());
            app.config().set(kEventsSection, list_ + "#jokers_new", "0");
        }
        // A chapter the race made won, said once (its place from 1).
        if (const std::optional<std::string> w = app.config().get(kEventsSection, list_ + "#chapter_won"); w && std::atoi(w->c_str()) > 0) {
            chapter_won_ = std::atoi(w->c_str());
            app.config().set(kEventsSection, list_ + "#chapter_won", "0");
        }
        // Its kept parts: skill, style, penalty, total, the event's Kudos before ("-": none).
        const std::string kept = app.config().get(kEventsSection, list_ + "#kudos_parts:" + event_id).value_or("");
        std::vector<std::string> f;
        for (std::string_view x : gt3r::split(kept, ',')) f.emplace_back(gt3r::trim(x));
        const auto num = [&](size_t i) { return i < f.size() ? std::strtof(f[i].c_str(), nullptr) : 0.0f; };
        const float skill = num(0), style = num(1), penalty = num(2), total = num(3);
        const float previous = f.size() > 4 && f[4] != "-" ? num(4) : 0.0f;
        after_ = chapter_kudos(chapter_), before_ = after_ - total + previous;
        race_total_ = total, previous_ = previous;
        if (previous != 0) steps_.push_back({page_.previous, -previous});
        if (skill == 0 && style == 0 && penalty == 0) steps_.push_back({page_.lost, total}); // (lost or not finished)
        else steps_.push_back({page_.skill, skill}), steps_.push_back({page_.style, style}), steps_.push_back({page_.penalty, penalty});
        shown_ = before_;
    }

    void update(App& app, double dt) override {
        step(app, dt);
        const bool go = app.menu().pressed(PadButton::Cross) || app.menu().pressed(PadButton::Start) || app.menu().pressed(PadButton::Triangle);
        if (go && !done()) {
            step_ = steps_.size(), shown_ = after_;
            return beep("ok");
        }
        if (go) {
            beep("ok");
            // (its special race just raced: its result's page)
            const std::string v = app.config().get(kEventsSection, list_ + "#special_race").value_or("");
            if (event_ && v.size() > event_->id.size() && v.compare(0, event_->id.size() + 1, event_->id + ",") == 0) {
                app.pop();
                return app.push(std::make_unique<ModSpecialScreen>(app, list_, music_, chapter_, size_t(event_ - data_.chapters[chapter_].events.data()),
                                                                   ModSpecialScreen::Mode::Result));
            }
            return app.pop_back(); // (back to the chapter's page)
        }
        if (in_ < kFadeIn || done()) return;
        // The step under way: its figure counted at `rate` a second (faster for one over `most` seconds), then a pause.
        wait_ = std::max(0.0f, wait_ - float(dt));
        if (wait_ > 0) return;
        const float want = steps_[step_].second, rate = std::max(page_.rate, std::fabs(want) / std::max(page_.most, 0.1f));
        const float left = want - counted_, d = std::min(std::fabs(left), rate * float(dt));
        counted_ += left > 0 ? d : -d;
        if (std::fabs(want - counted_) < 0.0001f) {
            counted_ = 0, ++step_, wait_ = 1.0f;
            base_ += want;
            if (done()) shown_ = after_;
        }
        if (!done()) shown_ = before_ + base_ + counted_;
    }

    void render(App&, Ui& ui) override {
        float px = 1, x0 = 0, level = 0;
        backdrop(ui, px, x0, level);
        // (its title's tab only without the chapter's Kudos mark, which stands where the tab would)
        if (!picture(home_.kudos_mark)) mod_menu::draw_tab(ui, app_.renderer(), help_font_, page_.title, x0, px, level, clock_);
        draw_kudos(x0, px, level, shown_);
        if (!event_) return;
        // A row: its word right-aligned before the mark, the figure after it.
        SDL_Texture* mark = picture(home_.kudos_mark);
        const auto row = [&](const std::string& word, float value, int mx, int my) {
            float mw = 0, mh = 0;
            if (mark) SDL_GetTextureSize(mark, &mw, &mh);
            const float x = x0 + float(mx) * px, y = float(my) * px, k = page_.mark_scale;
            if (mark) draw_picture(mark, x, y, px, {1, 1, 1, level}, k);
            const float foot = y + mh * k * px * 0.72f;
            if (items_font_.ok() && !word.empty()) {
                const float wx = x - float(page_.word_gap) * px - items_font_.width(word, px);
                const float wy = foot - items_font_.height() * px;
                items_font_.draw(app_.renderer(), word, wx + 2 * px, wy + 2 * px, px, {0, 0, 0, 0.7f * level});
                items_font_.draw(app_.renderer(), word, wx, wy, px, {0.9f, 0.9f, 0.9f, level});
            }
            if (kudos_font_.ok()) {
                char b[32];
                std::snprintf(b, sizeof b, "%.1f", double(value));
                const float fs = px * page_.figure_scale, fy = foot - kudos_font_.height() * fs;
                kudos_font_.draw(app_.renderer(), b, x + mw * k * 0.92f * px, fy, fs, {0.85f, 0.85f, 0.85f, level});
            }
        };
        // (the row: what the race won, part by part, as the count at the top left takes it in; the last Kudos taken off
        // first on its own)
        if (done()) row(page_.total, race_total_, page_.count_x, page_.count_y);
        else if (previous_ != 0 && step_ == 0) row(steps_[step_].first, counted_, page_.count_x, page_.count_y);
        else row(steps_[step_].first, base_ + previous_ + counted_, page_.count_x, page_.count_y);
        // The chapter's next event not open yet: the Kudos it still wants.
        std::optional<float> next;
        for (const db::ModEvent& e : data_.chapters[chapter_].events)
            if (e.kudos > 0 && e.kudos > shown_ + 0.0001f && !event_kudos(e) && (!next || e.kudos < *next)) next = e.kudos; // (not open yet)
        if (next) row(page_.next, *next - shown_, page_.next_x, page_.next_y);
        // The jokers it brought, once the figures are counted: centred under them.
        if (done() && gained_ > 0 && items_font_.ok()) {
            std::string b = gained_ == 1 ? page_.joker_gained : page_.jokers_gained;
            if (const size_t at = b.find("%d"); at != std::string::npos) b.replace(at, 2, std::to_string(gained_));
            const float w = items_font_.width(b, px), x = x0 + 320 * px - w / 2, y = float(page_.next_y + 56) * px;
            items_font_.draw(app_.renderer(), b, x + 2 * px, y + 2 * px, px, {0, 0, 0, 0.7f * level});
            items_font_.draw(app_.renderer(), b, x, y, px, {0.95f, 0.8f, 0.1f, level});
        }
        // A chapter won, once the figures are counted: its line and the next chapter's, centred under the rest.
        if (done() && chapter_won_ > 0 && items_font_.ok()) {
            const bool last = size_t(chapter_won_) + 1 == data_.chapters.size(), any = size_t(chapter_won_) < data_.chapters.size();
            const std::string lines[2] = {page_.chapter_won, any ? (last ? page_.chapter_last : page_.chapter_next) : std::string()};
            float y = float(page_.next_y + (gained_ > 0 ? 82 : 56)) * px;
            for (const std::string& l : lines) {
                if (l.empty()) continue;
                const float x = x0 + 320 * px - items_font_.width(l, px) / 2;
                items_font_.draw(app_.renderer(), l, x + 2 * px, y + 2 * px, px, {0, 0, 0, 0.7f * level});
                items_font_.draw(app_.renderer(), l, x, y, px, {0.9f, 0.9f, 0.9f, level});
                y += 26 * px;
            }
        }
    }

private:
    bool done() const { return step_ >= steps_.size(); }

    db::ModEventList::ResultsPage page_;
    size_t chapter_ = 0, step_ = 0;
    const db::ModEvent* event_ = nullptr;
    std::vector<std::pair<std::string, float>> steps_; // (each step's word and figure)
    float before_ = 0, after_ = 0, shown_ = 0, base_ = 0, counted_ = 0, wait_ = 0.6f;
    float race_total_ = 0, previous_ = 0; // (the race's Kudos; the event's last, taken off first)
    int gained_ = 0; // (the jokers the race brought)
    int chapter_won_ = 0; // (a chapter the race made won: its place from 1)
};

// The page before the Kudos for an event with a time goal ([outcome_page]): its race's outcome as kept
// (<list>#outcome:<id>: won | failed | abandoned, the time made, the goal's); Cross goes on to the Kudos.
class ModOutcomeScreen : public ModChapterBase {
public:
    ModOutcomeScreen(App& app, std::string list, std::string music, std::string event_id, std::string kept)
        : ModChapterBase(app, std::move(list), std::move(music)), event_id_(std::move(event_id)) {
        if (data_.outcome_page) page_ = *data_.outcome_page;
        if (data_.setup_page) setup_ = *data_.setup_page;
        for (const db::ModEventChapter& c : data_.chapters)
            for (const db::ModEvent& e : c.events)
                if (e.id == event_id_) event_ = &e;
        std::vector<std::string> f;
        for (std::string_view x : gt3r::split(kept, ',')) f.emplace_back(gt3r::trim(x));
        if (f.size() >= 3) verdict_ = f[0], made_ms_ = std::atoll(f[1].c_str()), goal_ms_ = std::atoll(f[2].c_str());
        if (f.size() >= 4) // (a race against other cars: its cars in finishing order)
            for (std::string_view row : gt3r::split(f[3], ';')) {
                const std::vector<std::string_view> p = gt3r::split(row, ':');
                if (p.size() >= 3) rows_.push_back({std::atoi(std::string(p[0]).c_str()), std::string(p[1]), std::atoll(std::string(p[2]).c_str())});
            }
    }

    void update(App& app, double dt) override {
        step(app, dt);
        if (went_) return app.pop(); // (back from the Kudos: on to the chapter's page)
        if (app.menu().pressed(PadButton::Cross) || app.menu().pressed(PadButton::Start) || app.menu().pressed(PadButton::Triangle)) {
            beep("ok");
            went_ = true;
            app.push(std::make_unique<ModResultsScreen>(app, list_, music_, event_id_));
        }
    }

    void render(App&, Ui& ui) override {
        float px = 1, x0 = 0, level = 0;
        backdrop(ui, px, x0, level);
        if (!event_) return;
        SDL_Renderer* r = app_.renderer();
        const auto X = [&](int v) { return x0 + float(v) * px; };
        const auto Y = [&](int v) { return float(v) * px; };
        // A line of the help font at `k` of its size, centred on x.
        const auto line = [&](const std::string& t, float x, float y, float k, SDL_FColor c) {
            if (help_font_.ok()) help_font_.draw(r, t, x - help_font_.width(t, px * k) / 2, y, px * k, c);
        };
        const SDL_FColor gold{0.75f, 0.565f, 0, level}, grey{0.69f, 0.69f, 0.69f, level}, figure{0.88f, 0.75f, 0.06f, level};
        // The kind's logo and the title by it (the setup page's places).
        if (const db::ModEventList::Kind* k = kind_of(*event_))
            if (SDL_Texture* logo = picture(k->logo)) {
                float w = 0, h = 0;
                SDL_GetTextureSize(logo, &w, &h);
                SDL_SetTextureColorModFloat(logo, 1, 1, 1), SDL_SetTextureAlphaModFloat(logo, level);
                const SDL_FRect d{X(setup_.logo_x), Y(setup_.logo_y), w * px, h * px};
                SDL_RenderTexture(r, logo, nullptr, &d);
            }
        if (help_font_.ok())
            help_font_.draw(r, rows_.empty() ? page_.title : page_.race_title, X(setup_.title_x), Y(setup_.title_y), px, {0.9f, 0.9f, 0.9f, level});
        // A race against other cars: its table, the target place, the verdict.
        if (!rows_.empty()) {
            const float k = page_.label_scale;
            const auto left = [&](const std::string& t, float x, float y, float s, SDL_FColor c) {
                if (help_font_.ok()) help_font_.draw(r, t, x, y, px * s, c);
            };
            // (the table centred where two rows are: half a row higher for each row more)
            const float lift = (float(rows_.size()) - 2) * page_.race_row_step / 2, label_y = (float(page_.race_label_y) - lift) * px;
            left(page_.pos, X(page_.pos_label_x), label_y, k, gold);
            left(page_.car, X(page_.race_car_x), label_y, k, gold);
            line(page_.race_time, X(page_.race_time_x), label_y, k, gold);
            const Color box{26, 28, 30, u8(255 * page_.box_alpha * level)}, rule{50, 50, 50, u8(255 * level)};
            const long long winner = rows_[0].ms;
            for (size_t i = 0; i < rows_.size(); ++i) {
                const Row& w = rows_[i];
                const float y = float(page_.race_box_y) - lift + page_.race_row_step * float(i), h = float(page_.race_box_height);
                ui.fill(X(page_.pos_box_x), Y(0) + y * px, float(page_.pos_box_width) * px, h * px, box);
                ui.fill(X(page_.race_car_box_x), Y(0) + y * px, float(page_.race_car_box_width) * px, h * px, box);
                ui.fill(X(page_.time_box_x), Y(0) + y * px, float(page_.time_box_width) * px, h * px, box);
                if (i + 1 < rows_.size() && page_.race_line > 0)
                    ui.fill(X(page_.pos_box_x), (y + h) * px, float(page_.time_box_x + page_.time_box_width - page_.pos_box_x) * px, page_.race_line * px, rule);
                const float vy = (y + float(page_.value_y - page_.box_y)) * px;
                const std::string pos = place_text(static_cast<long long>(i + 1));
                if (help_font_.ok()) help_font_.draw(r, pos, X(page_.pos_x) - help_font_.width(pos, px * page_.value_scale), vy, px * page_.value_scale, grey);
                const float by = (y + float(page_.badge_y - page_.box_y)) * px;
                if (SDL_Texture* b = badge(w.car)) {
                    float bw = 0, bh = 0;
                    SDL_GetTextureSize(b, &bw, &bh);
                    const float hh = float(page_.badge_height) * px, ww = bh > 0 ? bw * hh / bh : 0;
                    SDL_SetTextureColorModFloat(b, 1, 1, 1), SDL_SetTextureAlphaModFloat(b, level);
                    const SDL_FRect d{X(page_.race_car_x), by, ww, hh};
                    SDL_RenderTexture(r, b, nullptr, &d);
                } else left(w.car, X(page_.race_car_x), vy, page_.value_scale, grey);
                if (w.ms > 0) {
                    std::string t = clock_text(w.ms);
                    if (i > 0 && winner > 0) {
                        const long long d = std::max(0LL, w.ms - winner);
                        char b[32];
                        std::snprintf(b, sizeof b, "+%lld.%03lld", d / 1000, d % 1000);
                        t = b;
                    }
                    line(t, X(page_.value_x), vy, page_.value_scale, grey);
                }
            }
            std::string head = page_.place_line;
            if (!head.empty() && head.back() != ' ') head += ' ';
            const std::string goal = place_text(goal_ms_ > 0 ? goal_ms_ : 1);
            if (help_font_.ok()) {
                const float s = page_.target_scale, w0 = help_font_.width(head, px * s), w1 = help_font_.width(goal, px * s);
                const float x = X(page_.centre_x) - (w0 + w1) / 2;
                help_font_.draw(r, head, x, Y(page_.target_y), px * s, {0.9f, 0.9f, 0.9f, level});
                help_font_.draw(r, goal, x + w0, Y(page_.target_y), px * s, figure);
            }
            const std::string& said = verdict_ == "won" ? page_.won : verdict_ == "failed" ? page_.failed : page_.abandoned;
            line(said, X(page_.centre_x), Y(page_.verdict_y), page_.verdict_scale, grey);
            return;
        }
        // The labels, the boxes, the car's badge (else its name) and the time made.
        line(page_.car, X(page_.car_x), Y(page_.label_y), page_.label_scale, gold);
        // (a race against the clock: the time left, under a minute's tenths, in place of the time made and the target)
        const bool clock = event_->goal == db::ModEvent::Goal::Time && goal_ms_ > 0;
        const bool cars = event_->goal == db::ModEvent::Goal::Overtake; // (made_ms_: the cars overtaken, goal_ms_: the target)
        char left[32];
        std::snprintf(left, sizeof left, "%.1f", double(std::max(0LL, goal_ms_ - made_ms_) / 100) / 10);
        line(cars ? page_.overtaken : clock ? page_.remaining : event_->goal == db::ModEvent::Goal::Lap ? page_.lap : page_.time, X(page_.time_x), Y(page_.label_y),
             page_.label_scale, gold);
        const Color box{26, 28, 30, u8(255 * page_.box_alpha * level)};
        ui.fill(X(page_.car_box_x), Y(page_.box_y), float(page_.car_box_width) * px, float(page_.box_height) * px, box);
        ui.fill(X(page_.time_box_x), Y(page_.box_y), float(page_.time_box_width) * px, float(page_.box_height) * px, box);
        if (const std::optional<PickedCar> car = driven()) {
            if (SDL_Texture* b = badge(car->label)) {
                float w = 0, h = 0;
                SDL_GetTextureSize(b, &w, &h);
                const float bh = float(page_.badge_height) * px, bw = h > 0 ? w * bh / h : 0;
                SDL_SetTextureColorModFloat(b, 1, 1, 1), SDL_SetTextureAlphaModFloat(b, level);
                const SDL_FRect d{X(page_.badge_x), Y(page_.badge_y), bw, bh};
                SDL_RenderTexture(r, b, nullptr, &d);
            } else if (help_font_.ok())
                help_font_.draw(r, car->label, X(page_.badge_x), Y(page_.badge_y), px, {0.9f, 0.9f, 0.9f, level});
        }
        if (cars && verdict_ != "abandoned") line(std::to_string(made_ms_), X(page_.value_x), Y(page_.value_y), page_.value_scale, grey);
        else if (made_ms_ > 0 && verdict_ != "abandoned") line(clock ? left : clock_text(made_ms_), X(page_.value_x), Y(page_.value_y), page_.value_scale, grey);
        // The target, its figure in gold; the verdict.
        if (goal_ms_ > 0 && help_font_.ok()) {
            char b[64];
            std::snprintf(b, sizeof b, "%.1f", double(goal_ms_) / 1000);
            if (clock && verdict_ != "abandoned") std::snprintf(b, sizeof b, "%s", left);
            if (cars) std::snprintf(b, sizeof b, "%lld %s", goal_ms_, page_.cars_unit.c_str()); // ("7 Cars": the colour from the figure on)
            std::string head = cars ? page_.cars_line : clock && verdict_ != "abandoned" ? page_.remaining_line : page_.target;
            if (!head.empty() && head.back() != ' ') head += ' '; // (a list's line loses its last space: "Target -" then the figure)
            const float k = page_.target_scale, w0 = help_font_.width(head, px * k), w1 = help_font_.width(b, px * k);
            const float x = X(page_.centre_x) - (w0 + w1) / 2;
            help_font_.draw(r, head, x, Y(page_.target_y), px * k, {0.9f, 0.9f, 0.9f, level});
            help_font_.draw(r, b, x + w0, Y(page_.target_y), px * k, figure);
        }
        const std::string& said = verdict_ == "won" ? page_.won : verdict_ == "failed" ? page_.failed : page_.abandoned;
        line(said, X(page_.centre_x), Y(page_.verdict_y), page_.verdict_scale, grey);
    }

private:
    // A time as m:ss.mmm (under a minute: s.mmm).
public:
    static std::string clock_text(long long ms) {
        char b[32];
        if (ms >= 60000) std::snprintf(b, sizeof b, "%lld:%02lld.%03lld", ms / 60000, ms / 1000 % 60, ms % 1000);
        else std::snprintf(b, sizeof b, "%lld.%03lld", ms / 1000, ms % 1000);
        return b;
    }

private:

    db::ModEventList::OutcomePage page_;
    db::ModEventList::SetupPage setup_;

public:
    bool has_page() const { return data_.outcome_page.has_value() && event_; }

private:
    std::string event_id_, verdict_;
    const db::ModEvent* event_ = nullptr;
    long long made_ms_ = 0, goal_ms_ = 0;
    struct Row {
        int entry = 0; // (0 the player's)
        std::string car;
        long long ms = 0; // (its time, or its estimate; 0 none)
    };
    std::vector<Row> rows_;
    // A place's words: 1st, 2nd, ... (the page's suffixes).
    std::string place_text(long long n) const {
        std::vector<std::string> s;
        for (std::string_view t : gt3r::split(page_.place_suffixes, ',')) s.emplace_back(gt3r::trim(t));
        const long long tens = n % 100;
        const size_t k = tens >= 11 && tens <= 13 ? 3 : n % 10 == 1 ? 0 : n % 10 == 2 ? 1 : n % 10 == 3 ? 2 : 3;
        return std::to_string(n) + (k < s.size() ? s[k] : std::string());
    }
    bool went_ = false;
};

// A championship's pages after a round (ModSeriesView): the round's result (its cars, times and points), then the
// standings (each car's points a round and the total; the target points, and at the end the verdict). Cross or Start goes
// on: to the next round's introduction, or to the Kudos page once the series is over.
class ModSeriesScreen : public ModChapterBase {
public:
    ModSeriesScreen(App& app, std::string list, std::string music, ModSeriesView view, std::function<void()> go, std::function<void()> leave)
        : ModChapterBase(app, std::move(list), std::move(music)), view_(std::move(view)), go_(std::move(go)), leave_(std::move(leave)) {
        if (data_.outcome_page) page_ = *data_.outcome_page;
        if (data_.setup_page) setup_ = *data_.setup_page;
        for (size_t c = 0; c < data_.chapters.size(); ++c)
            for (size_t i = 0; i < data_.chapters[c].events.size(); ++i)
                if (data_.chapters[c].events[i].id == view_.event_id) event_ = &data_.chapters[c].events[i], chapter_ = c, index_ = i;
    }

    void update(App& app, double dt) override {
        step(app, dt);
        if (!(app.menu().pressed(PadButton::Cross) || app.menu().pressed(PadButton::Start))) return;
        beep("ok");
        if (++stage_ < 2) return;
        app.pop();
        if (view_.over) return app.push(make_mod_results_screen(app, list_, music_, view_.event_id));
        if (data_.intro_page && event_)
            return app.push(std::make_unique<ModIntroScreen>(app, list_, music_, chapter_, index_, 0, false, 0, view_.round + 1, go_, leave_));
        if (go_) go_();
    }

    void render(App&, Ui& ui) override {
        float px = 1, x0 = 0, level = 0;
        backdrop(ui, px, x0, level);
        if (!event_ || view_.order.empty()) return;
        SDL_Renderer* r = app_.renderer();
        const auto X = [&](float v) { return x0 + v * px; };
        const SDL_FColor gold{0.75f, 0.565f, 0, level}, grey{0.69f, 0.69f, 0.69f, level}, figure{0.88f, 0.75f, 0.06f, level};
        const auto text = [&](const std::string& t, float x, float y, float k, SDL_FColor c, int align) { // (align: -1 left, 0 centred, 1 right)
            if (!help_font_.ok()) return;
            const float w = help_font_.width(t, px * k);
            help_font_.draw(r, t, align < 0 ? x : align == 0 ? x - w / 2 : x - w, y, px * k, c);
        };
        // The kind's logo and the page's title.
        if (const db::ModEventList::Kind* k = kind_of(*event_))
            if (SDL_Texture* logo = picture(k->logo)) {
                float w = 0, h = 0;
                SDL_GetTextureSize(logo, &w, &h);
                SDL_SetTextureColorModFloat(logo, 1, 1, 1), SDL_SetTextureAlphaModFloat(logo, level);
                const SDL_FRect d{X(float(setup_.logo_x)), float(setup_.logo_y) * px, w * px, h * px};
                SDL_RenderTexture(r, logo, nullptr, &d);
            }
        const bool last = view_.round >= view_.rounds;
        const std::string title = stage_ == 0 ? with_figures(last ? page_.final_result : page_.round_result, {view_.round})
                                  : last || view_.over ? page_.final_standings
                                                       : with_figures(page_.after_round, {view_.round, view_.rounds});
        text(title, X(float(setup_.title_x)), float(setup_.title_y) * px, 1, {0.9f, 0.9f, 0.9f, level}, -1);

        // The table: a row a car, centred where two rows are (half a row higher for each row more).
        const size_t n = stage_ == 0 ? view_.order.size() : view_.standing.size();
        const float step = page_.race_row_step, h = float(page_.race_box_height);
        const float lift = (float(n) - 2) * step / 2, label_y = (float(page_.race_label_y) - lift) * px;
        const float dx = stage_ == 0 ? page_.round_dx : page_.standings_dx, k = page_.label_scale, vs = page_.value_scale;
        const Color box{26, 28, 30, u8(255 * page_.box_alpha * level)}, rule{50, 50, 50, u8(255 * level)};
        const int rounds = std::max(1, view_.rounds);
        const auto round_x = [&](int i) { return page_.round_box_x - float(rounds - 1 - i) * page_.round_box_step; };
        // The columns' boxes: the place's, the car's, then the time's and the points' (a round) or the rounds' and the total.
        std::vector<std::pair<float, float>> boxes{{float(page_.pos_box_x) + dx, float(page_.pos_box_width)}};
        if (stage_ == 0) {
            boxes.push_back({float(page_.race_car_box_x) + dx, float(page_.race_car_box_width)});
            boxes.push_back({float(page_.time_box_x) + dx, float(page_.time_box_width)});
            boxes.push_back({page_.pts_box_x, page_.pts_box_width});
        } else {
            const float car_x = float(page_.race_car_box_x) + dx;
            boxes.push_back({car_x, round_x(0) - 2 - car_x});
            for (int i = 0; i < rounds; ++i) boxes.push_back({round_x(i), page_.round_box_width});
            boxes.push_back({page_.total_box_x, page_.total_box_width});
        }
        // The labels.
        text(page_.pos, X(float(page_.pos_label_x) + dx), label_y, k, gold, -1);
        text(page_.car, X(float(page_.race_car_x) + dx), label_y, k, gold, -1);
        if (stage_ == 0) {
            text(page_.race_time, X(float(page_.race_time_x) + dx), label_y, k, gold, 0);
            text(page_.pts, X(page_.pts_x), label_y, k, gold, 0);
        } else {
            text(page_.rounds_label, X((round_x(0) + round_x(rounds - 1) + page_.round_box_width) / 2), label_y + page_.rounds_label_dy * px, k, gold, 0);
            for (int i = 0; i < rounds; ++i) text(std::to_string(i + 1), X(round_x(i) + page_.round_box_width / 2), label_y, k, gold, 0);
            text(page_.total, X(page_.total_box_x + page_.total_box_width / 2), label_y, k, gold, 0);
        }
        const long long winner = view_.order[0].ms;
        for (size_t i = 0; i < n; ++i) {
            const float y = float(page_.race_box_y) - lift + step * float(i);
            for (const auto& [bx, bw] : boxes) ui.fill(X(bx), y * px, bw * px, h * px, box);
            if (i + 1 < n && page_.race_line > 0) {
                const float left = boxes.front().first, right = boxes.back().first + boxes.back().second;
                ui.fill(X(left), (y + h) * px, (right - left) * px, page_.race_line * px, rule);
            }
            const float vy = (y + float(page_.value_y - page_.box_y)) * px;
            text(place_text(static_cast<long long>(i + 1)), X(float(page_.pos_x) + dx), vy, vs, grey, 1);
            const int entry = stage_ == 0 ? view_.order[i].entry : view_.standing[i];
            const std::string car = entry >= 0 && size_t(entry) < view_.cars.size() ? view_.cars[size_t(entry)] : std::string();
            if (SDL_Texture* b = badge(car)) {
                float bw = 0, bh = 0;
                SDL_GetTextureSize(b, &bw, &bh);
                const float hh = float(page_.badge_height) * px, ww = bh > 0 ? bw * hh / bh : 0;
                SDL_SetTextureColorModFloat(b, 1, 1, 1), SDL_SetTextureAlphaModFloat(b, level);
                const SDL_FRect d{X(float(page_.race_car_x) + dx), (y + float(page_.badge_y - page_.box_y)) * px, ww, hh};
                SDL_RenderTexture(r, b, nullptr, &d);
            } else text(car, X(float(page_.race_car_x) + dx), vy, vs, grey, -1);
            if (stage_ == 0) {
                const ModSeriesView::Finisher& f = view_.order[i];
                if (f.ms > 0) {
                    std::string t = ModOutcomeScreen::clock_text(f.ms);
                    if (i > 0 && winner > 0) {
                        const long long d = std::max(0LL, f.ms - winner);
                        char b[32];
                        std::snprintf(b, sizeof b, "+%lld.%03lld", d / 1000, d % 1000);
                        t = b;
                    }
                    text(t, X(float(page_.value_x) + dx), vy, vs, grey, 0);
                }
                text(std::to_string(f.points), X(page_.pts_x), vy, vs, grey, 0);
            } else {
                int total = 0;
                for (int j = 0; j < rounds; ++j) {
                    const int got = size_t(j) < view_.points.size() && size_t(entry) < view_.points[size_t(j)].size() ? view_.points[size_t(j)][size_t(entry)] : -1;
                    if (got > 0) total += got;
                    const float rs = vs * page_.round_value_scale;
                    const float ry = vy + (help_font_.ok() ? help_font_.height() * px * (vs - rs) / 2 : 0);
                    text(size_t(j) < view_.points.size() ? std::to_string(std::max(0, got)) : std::string("-"), X(round_x(j) + page_.round_box_width / 2), ry, rs, grey, 0);
                }
                text(std::to_string(total), X(page_.total_box_x + page_.total_box_width / 2), vy, vs, grey, 0);
            }
        }
        // Under the standings: the target points, and at the end the verdict.
        if (stage_ == 1) {
            std::string head = page_.points_line;
            if (!head.empty() && head.back() != ' ') head += ' ';
            const std::string goal = std::to_string(view_.target_points);
            if (help_font_.ok()) {
                const float s = page_.target_scale, w0 = help_font_.width(head, px * s), w1 = help_font_.width(goal, px * s);
                const float x = X(float(page_.centre_x)) - (w0 + w1) / 2;
                help_font_.draw(r, head, x, float(page_.target_y) * px, px * s, {0.9f, 0.9f, 0.9f, level});
                help_font_.draw(r, goal, x + w0, float(page_.target_y) * px, px * s, figure);
            }
            if (view_.over) text(view_.won ? page_.won : page_.failed, X(float(page_.centre_x)), float(page_.verdict_y) * px, page_.verdict_scale, grey, 0);
        }
    }

private:
    std::string place_text(long long n) const {
        std::vector<std::string> s;
        for (std::string_view t : gt3r::split(page_.place_suffixes, ',')) s.emplace_back(gt3r::trim(t));
        const long long tens = n % 100;
        const size_t k = tens >= 11 && tens <= 13 ? 3 : n % 10 == 1 ? 0 : n % 10 == 2 ? 1 : n % 10 == 3 ? 2 : 3;
        return std::to_string(n) + (k < s.size() ? s[k] : std::string());
    }

    ModSeriesView view_;
    std::function<void()> go_, leave_;
    db::ModEventList::OutcomePage page_;
    db::ModEventList::SetupPage setup_;
    const db::ModEvent* event_ = nullptr;
    size_t chapter_ = 0, index_ = 0;
    int stage_ = 0; // 0 the round's result, 1 the standings
};

std::unique_ptr<Screen> make_mod_series_screen(App& app, const std::string& list, const std::string& music, ModSeriesView view,
                                               std::function<void()> go, std::function<void()> leave) {
    return std::make_unique<ModSeriesScreen>(app, list, music, std::move(view), std::move(go), std::move(leave));
}

// The Kudos page, after the outcome's for an event with a time goal (kept: <list>#outcome:<id>) when the list has one.
std::unique_ptr<Screen> make_mod_results_screen(App& app, const std::string& list, const std::string& music, const std::string& event_id) {
    const std::string key = list + "#outcome:" + event_id;
    if (const std::optional<std::string> kept = app.config().get(kEventsSection, key)) {
        const std::string k = *kept;
        app.config().set(kEventsSection, key, ""); // (shown once)
        if (!k.empty()) {
            auto s = std::make_unique<ModOutcomeScreen>(app, list, music, event_id, k);
            if (s->has_page()) return s;
        }
    }
    return std::make_unique<ModResultsScreen>(app, list, music, event_id);
}

std::unique_ptr<Screen> make_mod_chapter_screen(App& app, const std::string& list, const std::string& music, size_t chapter) {
    return std::make_unique<ModChapterScreen>(app, list, music, chapter);
}

} // namespace gt4r
