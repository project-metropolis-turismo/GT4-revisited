// Quick race: any event of the game with any car, nothing to unlock, nothing written to the saved game. Gran Turismo mode's events
// (each race of its event lists, championships' races one at a time), the license tests (the test itself, or a free run on its
// course), the missions and Arcade's single race on any course, each with the player's choice of car and color (car_picker.h).
//
// Pages: the event lists, an event list's events, then the setup (car, color, gearbox; Arcade: difficulty and laps; a license test:
// the test or a free run) and Start. The race runs on menus of its own (a new game's, booted for it, holding every license, so
// that an event asking for one offers A-spec; the player's options read from the data folder and never written back; the first view the last race's, [cameras] last_view): the event's own race sequence as Gran Turismo mode starts it (the event page's
// 0x... entry: race_code, no course, no opponents chosen; `solo_event`, `license`, `mission`), Arcade's single race as Arcade's
// GameRoot.doGame sets it up (its set_enemy_cars run in Arcade's own script, then every entry through MCarData.ShiftCarCode),
// with the pages the race sequence shows before and after the race. The race's results go into that new game only. Leaving the
// race comes back here. Replays saved from it go to the data folder's replays as any race's.
//
// The last choices are kept in config.ini [quickrace] (`event`, `car`, `paint`, `mt`, `level`, `laps`, `run`).
//
// The mods' events (formats/db/mod_quick_events.h): each list's chapters, each event raced as a custom race on its course with its
// opponents and laps and the player's choice of car. An event won (the player first across the line) is kept in config.ini
// [quickrace_mod_events] under `<list file>#<event id>`. A list with a garage: its Garage page holds its car challenges (a
// free run in the car, ended at the first lap under the time), each open from the start or once a chapter's events are all
// won; a car won goes into the garage ([quickrace_mod_garage] `<list file>` = label:paint, ..., the challenge kept as
// `<list file>#car:<label>`), in place of a car the player picks when it is full; the list's events take only its cars.
//
// Scripted runs (tests, pictures):
//   GT4R_QUICKRACE="event=am_sunday_0001,car=ka_01,paint=1,mt=1,start"
// selects the event (a race's label; `arcade:<course>` Arcade's single race there; `license:<test>` a test, `mission:<label>`)
// and the car; `level=<n>` Arcade's difficulty (the slider's value), `laps=<n>` its laps, `run=free` a license test's free run;
// `page=setup` / `page=cars` opens that page; `start` starts the race at once.
// A custom race: `page=custom` (or `race=<saved name>`) with `course=<label>`, `car`, `paint`, `mt`, `laps=<n>`, `place=<n>` (1
// pole), `grid=<car>:<paint>/...` (the opponents), `fill=<level>` (drawn as Arcade draws them), `save=<name>`, `start`.
//
// The custom race (the list's first item): any course, the laps, the player's car, color and place, up to the course's field
// (MCourseData.GetMaxCarNum) of opponents, each any car and color. It runs as Arcade's single race on its row sample_entry_6 (its
// start, tires and drivers; the game sets no skill per driver and no race has a catch-up), the entry table as doGame leaves it.
// "Fill the grid like Arcade" draws the opponents with Arcade's own set_enemy_cars at a level of -10 .. 10. Saved under a name
// in [quickrace_race<n>]; the last in [quickrace_custom].

#include "gt4r/app/app.h"
#include "gt4r/app/picture_font.h"
#include "gt4r/app/car_picker.h"
#include "gt4r/app/page.h"

#include "audio/audio_engine.h"
#include "base/log.h"
#include "gt4r/audio/sound_driver.h"
#include "gt4r/formats/db/mod_courses.h"
#include "gt4r/formats/db/mod_quick_events.h"
#include "gt4r/race/style_count.h"
#include "gt4r/formats/db/race_events.h"
#include "gt4r/formats/db/race_labels.h"
#include "gt4r/menu/game.h"
#include "gt4r/menu/project.h"
#include "gt4r/menu/race_natives.h"
#include "gt4r/menu/runtime.h"
#include "gt4r/menu/save_editor.h"
#include "gt4r/race/drive_camera.h"
#include "gt4r/save/host_files.h"
#include "gt4r/script/vm.h"

#include "app/text_keyboard.h"

#include <algorithm>
#include <ctime>
#include <functional>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>

namespace gt4r {

namespace {

using script::Value;

enum class Kind { Event, License, Mission, Arcade, ModEvent, CarChallenge };

struct QuickEvent {
    std::string id;       // [quickrace] event: the race's label, or "arcade:<course>"
    std::string race;     // the RACE label as the menus give it ("am_sunday_0001", "l0b0001"; Arcade: none)
    std::string name;     // as listed
    std::string course;   // its course's label (crs/<course>)
    std::string course_name;
    Kind kind = Kind::Event;
    int laps = 0, grid = 0; // the event row's (0: none)
    int mod = -1;           // a mod event's index in the mod events; a car challenge's in its list's cars
    int list = -1;          // a mod event's or car challenge's list (mod_lists_)
    std::string chapter;    // a mod event's chapter id
};

struct Category {
    std::string title, group; // group: the heading it is listed under
    std::vector<size_t> events;
};

constexpr const char* kSection = "quickrace";

// A script function called with these values.
Value call(script::Vm& vm, const Value& fn, std::vector<Value> args) { return vm.call(fn, args); }
Value call(script::Vm& vm, const std::string& path, std::vector<Value> args) { return vm.call(vm.lookup(path), args); }

menu::RuntimeConfig menus_config(App& app) {
    menu::RuntimeConfig config;
    gt3r::Vfs* vfs = app.vfs();
    config.list = [vfs](const std::string& folder) { return vfs->list_dir(folder); };
    if (Disc* disc = app.disc()) {
        config.program_image = [disc] { return disc->program_image(); };
        config.region = disc->info().region, config.product = disc->info().product;
    }
    const bool prologue = app.db() && app.db()->prologue();
    if (const std::vector<std::string> languages = menu::project_languages(config.list, prologue ? "prologue" : "boot"); !languages.empty()) {
        config.language = languages[0];
        if (Disc* disc = app.disc(); disc && std::find(languages.begin(), languages.end(), disc->info().language) != languages.end())
            config.language = disc->info().language;
    }
    return config; // (no data folder: no options file, no memory card; nothing is written)
}

std::string config_get(App& app, const char* key, const std::string& fallback = {}) {
    const std::optional<std::string> v = app.config().get(kSection, key);
    return v ? *v : fallback;
}
int config_int(App& app, const char* key, int fallback) {
    const std::string v = config_get(app, key);
    return v.empty() ? fallback : std::atoi(v.c_str());
}

// A custom race (config.ini: the last one in [quickrace_custom], saved ones in [quickrace_race<n>] with `name`).
constexpr const char* kCustomSection = "quickrace_custom";
constexpr const char* kSavedSection = "quickrace_race";
constexpr const char* kModEventsSection = "quickrace_mod_events";
constexpr const char* kModGarageSection = "quickrace_mod_garage";

// A lap time, "m:ss.xx".
std::string lap_text(long long ms) {
    char b[32];
    std::snprintf(b, sizeof b, "%lld:%02lld.%02lld", ms / 60000, ms / 1000 % 60, ms / 10 % 100);
    return b;
}

std::string ordinal(int n) {
    const int t = n % 100;
    const char* s = (t >= 11 && t <= 13) ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th";
    return std::to_string(n) + s;
}
constexpr int kMaxLaps = 99;

struct CustomRace {
    std::string name; // a saved race's ("" : not saved)
    std::string course;
    int laps = 2, place = -1; // the player's start place (0 the front; -1 the back)
    PickedCar car;
    std::vector<PickedCar> opponents;

    static PickedCar parse(const std::string& t) {
        PickedCar c;
        const size_t colon = t.find(':');
        c.label = t.substr(0, colon);
        if (colon != std::string::npos) c.paint = std::max(0, std::atoi(t.c_str() + colon + 1));
        return c;
    }
    void read(const gt3r::IniDocument& cfg, const std::string& section) {
        const auto get = [&](const char* k) { return cfg.get(section, k).value_or(""); };
        name = get("name"), course = get("course");
        if (const std::string v = get("laps"); !v.empty()) laps = std::clamp(std::atoi(v.c_str()), 1, kMaxLaps);
        if (const std::string v = get("place"); !v.empty()) place = std::atoi(v.c_str());
        car = parse(get("car"));
        opponents.clear();
        const int n = std::clamp(std::atoi(get("opponents").c_str()), 0, 63);
        for (int k = 1; k <= n; ++k) opponents.push_back(parse(cfg.get(section, "opponent" + std::to_string(k)).value_or("")));
    }
    void write(gt3r::IniDocument& cfg, const std::string& section) const {
        cfg.set(section, "name", name), cfg.set(section, "course", course), cfg.set(section, "laps", std::to_string(laps));
        cfg.set(section, "place", std::to_string(place)), cfg.set(section, "car", car.label + ":" + std::to_string(car.paint));
        cfg.set(section, "opponents", std::to_string(opponents.size()));
        for (size_t k = 0; k < opponents.size(); ++k) cfg.set(section, "opponent" + std::to_string(k + 1), opponents[k].label + ":" + std::to_string(opponents[k].paint));
    }
    // Each entry's start place by its number (0 the player's): the player's place, the opponents in order in the others.
    std::vector<int> grid_slots() const {
        const int n = int(opponents.size()) + 1;
        const int mine = place < 0 ? n - 1 : std::min(place, n - 1);
        std::vector<int> out{mine};
        for (int k = 0; k < n - 1; ++k) out.push_back(k < mine ? k : k + 1);
        return out;
    }
};

class QuickRaceScreen : public Screen {
public:
    // `only_list`: a mod events list's file (a front page's): its garage and chapters alone, under the list's title.
    // `garage`: open on the list's garage alone (Triangle there closes the screen).
    explicit QuickRaceScreen(App& app, std::string only_list = {}, std::string music = {}, bool garage = false, const std::string& event = {},
                             ModListGo go = ModListGo::Page, long long goal_ms = 0, bool joker = false, int head_start_s = 0)
        : app_(app), music_(std::move(music)), joker_(joker && go == ModListGo::Race), head_start_s_(go == ModListGo::Race ? head_start_s : 0) {
        db::SpecDb* sdb = app.db();
        if (!sdb || !app.vfs()) throw FormatError("This disc's events are not read yet.");
        prologue_ = sdb->prologue();
        cars_ = CarCatalog::of(app);
        if (prologue_) read_prologue(app);
        else read_events(app);
        // The last choices.
        car_.label = config_get(app, "car");
        car_.paint = config_int(app, "paint", 0);
        if (!cars_->find(car_.label) && !cars_->cars().empty()) car_ = {cars_->cars().front().label, 0};
        if (prologue_ && !prologue_races_.count(car_.label) && !prologue_races_.empty()) car_ = {prologue_races_.begin()->first, 0};
        manual_ = config_int(app, "mt", 0) != 0;
        level_ = config_int(app, "level", 0);
        laps_ = std::clamp(config_int(app, "laps", 0), 0, 99);
        free_run_ = config_get(app, "run") == "free";
        if (const std::string a = config_get(app, "aids"); !a.empty()) aids_ = std::clamp(std::atoi(a.c_str()), 0, 2);
        const std::string last = config_get(app, "event");
        for (size_t i = 0; i < events_.size(); ++i)
            if (events_[i].id == last) event_ = int(i);
        custom_.read(app.config(), kCustomSection);
        if (!cars_->find(custom_.car.label)) custom_.car = car_;
        read_saved();
        pages_.push_back({Page::Top});
        for (const ModList& l : mod_lists_)
            if (!only_list.empty() && l.file == only_list) only_group_ = "Mods' events: " + l.title, only_title_ = l.title;
        if (garage && !only_group_.empty())
            for (size_t i = 0; i < categories_.size(); ++i)
                if (categories_[i].group == only_group_ && categories_[i].title == "Garage") {
                    pages_.clear();
                    pages_.push_back({Page::List, i, {}});
                    break;
                }
        // One event's page alone (its chapter's page picked it): leaving it leaves the screen.
        if (!event.empty())
            for (size_t i = 0; i < events_.size(); ++i)
                if (events_[i].kind == Kind::ModEvent && events_[i].id == "mod:" + only_list + "#" + event) {
                    pages_.clear(), event_ = int(i);
                    // (the player's target time, from the event's setup page, as its goal's time)
                    if (goal_ms > 0 && events_[i].mod >= 0 && size_t(events_[i].mod) < mod_events_.size()) {
                        db::ModEvent& me = mod_events_[size_t(events_[i].mod)];
                        if (me.goal == db::ModEvent::Goal::Overtake) me.target_cars = int(goal_ms); // (an overtaking goal's: its cars)
                        else if (me.goal == db::ModEvent::Goal::Win) me.target_place = int(goal_ms); // (a race's: its target place)
                        else if (me.goal == db::ModEvent::Goal::Points) me.target_points = int(goal_ms); // (a championship's: its points)
                        else allowed_ms_[events_[i].mod] = me.time_ms, me.time_ms = goal_ms;      // (its own, for its Kudos)
                    }
                    open_setup();
                    direct_go_ = go; // (its race started at once, the screen left when it is over)
                    break;
                }
        script_from_env();
    }

    void update(App& app, double dt) override {
        // A front page's list: its music, again after a race.
        if (!music_.empty() && !app.audio().music_playing() && !app.audio().play_music_file(music_, true, audio::stream_request(115.0f / 128.0f)))
            LOG_WARN("Quick race: the music %s did not play", music_.c_str()), music_.clear();
        if (typing_) return edit(app);
        // An event's race (or practice) asked for by its page: started at once, the screen left when it is over (a series
        // kept for its standings).
        // (a race asked for: a black page as the game's loading, kLoading seconds, then the race)
        if (loading_) {
            loading_t_ += float(dt);
            if (loading_t_ < kLoading) return;
            std::function<void()> go = std::move(loading_);
            loading_ = nullptr;
            return go();
        }
        if (direct_go_ != ModListGo::Page) {
            if (!went_) {
                went_ = true, practice_ = direct_go_ == ModListGo::Practice;
                loading_t_ = 0, loading_ = [this, &app] { start(app); };
                return;
            }
            if (error_.empty() && series_ && std::exchange(series_->pages, false)) return show_series_pages(app);
            if (error_.empty() && series_ && series_->over && db::is_series(mod_events_[size_t(events_[size_t(series_->event)].mod)]) &&
                mod_events_[size_t(events_[size_t(series_->event)].mod)].goal == db::ModEvent::Goal::Points) { // (not finished: its Kudos)
                series_.reset(), app.pop();
                if (!result_event_.empty()) app.push(make_mod_results_screen(app, result_list_, music_, result_event_));
                return;
            }
            if (error_.empty() && (pages_.empty() || pages_.back().kind != Page::Series)) {
                app.pop();
                if (!result_event_.empty()) app.push(make_mod_results_screen(app, result_list_, music_, result_event_));
                return;
            }
        }
        if (!error_.empty() && app.menu().pressed(PadButton::Cross)) error_.clear();
        if (script_start_) {
            script_start_ = false;
            start(app);
            return;
        }
        if (std::exchange(script_cars_, false)) {
            app.push(make_car_picker(app, cars_, {"QUICK RACE: YOUR CAR", car_}, [this](const PickedCar& c) { car_ = c, keep(); }));
            return;
        }
        if (script_custom_start_) {
            script_custom_start_ = false;
            start_custom(app);
            return;
        }
        Page& p = pages_.back();
        if (p.kind == Page::Setup) build_ahead(app);
        if (p.kind == Page::Custom) app.course_ahead().want(app.vfs(), app.gpu(), custom_.course);
        build(p);
        p.rows.update(app);
        if (go_) {
            const std::function<void()> go = std::exchange(go_, {});
            go();
            return;
        }
        if (app.menu().pressed(PadButton::Triangle)) {
            if (p.kind == Page::Series) series_.reset();
            if (pages_.size() > 1) pages_.pop_back();
            else app.course_ahead().drop(), app.pop();
        }
    }

    void on_event(App&, const SDL_Event& e) override {
        if (!typing_) return;
        if (e.type == SDL_EVENT_TEXT_INPUT) keys_.close(); // (a real keyboard types: ours is not needed)
        const gt3r::TextKeyboard::Result r = gt3r::text_field_event(e, typed_text_, !keys_.is_open());
        if (r != gt3r::TextKeyboard::Result::None) typed_ = r;
    }

    void render(App& app, Ui& ui) override {
        // An event's race asked for by its page: nothing of this screen shows while the race loads or once it is over (black,
        // as a loading), but its error or a series' standings.
        if (direct_go_ != ModListGo::Page && error_.empty() && (pages_.empty() || pages_.back().kind != Page::Series)) {
            if (loading_) draw_loading(app, ui);
            return;
        }
        Page& p = pages_.back();
        build(p);
        if (typing_ && keys_.is_open()) {
            page_header(app, ui, "QUICK RACE", "Save the custom race");
            return keys_.draw(ui, typed_text_);
        }
        page_header(app, ui, only_title_.empty() ? std::string("QUICK RACE") : only_title_, title(p));
        p.rows.render(ui, {20, 28, 410, 17 * 18 + 1});
        float y = 34;
        const auto line = [&](const std::string& t, Color c = colors::kText) {
            for (const std::string& l : Ui::wrap(t, 180)) ui.text(446, y, l, c), y += 12;
        };
        const QuickEvent* e = shown_event(p);
        if (e) {
            line(e->name);
            line(e->course_name, colors::kDim);
            const bool rows = e->kind == Kind::Event || e->kind == Kind::ModEvent;
            const int races = e->kind == Kind::ModEvent ? db::series_races(mod_events_[size_t(e->mod)]) : 1;
            if (races > 1) line(std::to_string(races) + " races", colors::kDim);
            else if (rows && e->laps > 0) line(std::to_string(e->laps) + (e->laps == 1 ? " lap" : " laps"), colors::kDim);
            if (rows && e->grid > 1) line(std::to_string(e->grid - 1) + (e->grid == 2 ? " opponent" : " opponents"), colors::kDim);
            if (e->kind == Kind::ModEvent) line(mod_passed(*e) ? "Won" : "Goal: " + goal_text(mod_events_[size_t(e->mod)]), colors::kDim);
            if (e->kind == Kind::CarChallenge) {
                const db::ModCarChallenge& c = mod_lists_[size_t(e->list)].cars[size_t(e->mod)];
                line("A lap under " + lap_text(c.target_ms) + ", as many laps as it takes", colors::kDim);
                line(challenge_state(*e), colors::kDim);
            }
            y += 8;
        }
        if (p.kind == Page::Custom) {
            line("Custom race", colors::kText);
            line(course_name(custom_.course), colors::kDim);
            const int field = field_size(custom_.course);
            line(field <= 1 ? std::string("This course races one car.") : "Up to " + std::to_string(field) + " cars on this course.", colors::kDim);
            y += 8;
            line("The opponents drive as Arcade's single race has them: the game sets no skill per driver (Arcade's difficulty chooses which cars race). Fill the grid like Arcade draws them at a level, or choose each car.", colors::kDim);
            if (typing_) y += 8, line("Type a name, then Enter.", colors::kAccent), line(typed_text_ + "_", colors::kText);
        } else if (p.kind == Page::Top)
            line("Any event of the game with any car. Nothing is unlocked and nothing is saved to your game.", colors::kDim);
        if (p.kind == Page::Setup) {
            const Kind k = event_ >= 0 ? events_[size_t(event_)].kind : Kind::Event;
            if (k == Kind::CarChallenge)
                line("Beat the time on any lap: the car is yours once a lap is under it. Kept by GT4 Revisited (config.ini), not in your game.", colors::kDim);
            else if (k == Kind::ModEvent && mod_lists_[size_t(events_[size_t(event_)].list)].slots > 0)
                line("Raced in a car of your garage. A win is kept by GT4 Revisited (config.ini), not in your game.", colors::kDim);
            else if (k == Kind::ModEvent)
                line("Any car may enter. A win is kept by GT4 Revisited (config.ini), not in your game.", colors::kDim);
            else
                line("The event's entry rules are not asked for. The results are not kept in your game.", colors::kDim);
        }
        if (p.kind == Page::Series && series_) {
            const Series& sr = *series_;
            const db::ModEvent& m = mod_events_[size_t(events_[size_t(sr.event)].mod)];
            line("Goal: " + goal_text(m), colors::kDim);
            y += 4;
            if (m.goal == db::ModEvent::Goal::Time) {
                line("Time so far: " + lap_text(sr.time_ms), colors::kText);
                line("Time left: " + lap_text(std::max(0LL, m.time_ms - sr.time_ms)), colors::kDim);
            } else {
                line("Standings", colors::kText);
                std::vector<size_t> order(sr.points.size());
                for (size_t i = 0; i < order.size(); ++i) order[i] = i;
                std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return sr.points[a] > sr.points[b]; });
                for (size_t k = 0; k < order.size(); ++k)
                    line(std::to_string(k + 1) + ". " + sr.names[order[k]] + ": " + std::to_string(sr.points[order[k]]),
                         order[k] == 0 ? colors::kAccent : colors::kDim);
            }
            y += 8;
            line(sr.over ? std::string("The series is over.") : "Triangle leaves the series: it is not won.", colors::kDim);
        }
        if (!error_.empty()) y += 8, line(error_, colors::kBad);
        const std::string hint = p.rows.hint();
        ui.footer(hint + (hint.empty() ? "" : "  ") + "{Triangle}: back");
    }

private:
    struct Page {
        enum Kind { Top, List, Setup, Custom, Courses, Series } kind = Top;
        size_t category = 0;
        PageRows rows;
    };

    // ---- The events ----------------------------------------------------------------------------------------------------
    // Gran Turismo 4 Prologue: its arcade's courses and cars (the configuration script's main::prologue ArcadeCourseList and
    // ArcadeCarList), the race as its arcade's setupRace sets it up.
    void read_prologue(App& app) {
        probe_ = new_menus(app);
        script::Vm& vm = probe_->vm();
        std::map<std::string, std::string> names;
        for (const db::CourseEntry& c : app.db()->courses())
            if (!c.name.empty() && can_show(c.name)) names[c.label] = c.name;
        Category cat{"Single Race", "Arcade", {}};
        if (const std::vector<Value>* crs = vm.attribute(vm.lookup("main::prologue::ArcadeCourseList"), "crs_list").items())
            for (const Value& c : *crs) {
                QuickEvent q;
                q.kind = Kind::Arcade, q.course = vm.attribute(c, "code").to_string();
                if (q.course.empty() || !app.vfs()->exists("crs/" + q.course)) continue;
                std::string name = names.count(q.course) ? names[q.course] : q.course; // (the label, where the disc's name cannot be shown)
                if (!name.empty()) name[0] = char(std::toupper(static_cast<unsigned char>(name[0])));
                q.id = "arcade:" + q.course, q.name = q.course_name = name;
                q.grid = std::max(1, int(vm.attribute(c, "max_entry").as_float()));
                prologue_dirt_[q.course] = vm.attribute(c, "is_dirt").truthy();
                cat.events.push_back(events_.size());
                events_.push_back(std::move(q));
            }
        if (const std::vector<Value>* cars = vm.attribute(vm.lookup("main::prologue::ArcadeCarList"), "car_list").items())
            for (const Value& c : *cars) prologue_races_[vm.attribute(c, "car_code").to_string()] = vm.attribute(c, "race_code").to_string();
        if (!cat.events.empty()) categories_.push_back(std::move(cat));
        LOG_INFO("Quick race: Prologue's arcade, %zu courses, %zu cars", events_.size(), prologue_races_.size());
    }

    void read_events(App& app) {
        gt3r::Vfs* vfs = app.vfs();
        const auto read = [vfs](const std::string& path) { return vfs->read(path); };
        menu::SaveEditor editor(read, menus_config(app));
        editor.start(menu::GameState{});
        const db::RaceEvents rows(*app.db(), read);
        const std::string region = app.disc() ? app.disc()->info().region : std::string("us");
        std::map<std::string, std::string> course_names;
        // (names the app's pages cannot show are made of the database's American names or the labels)
        for (const menu::SaveEditor::Course& c : editor.courses())
            if (can_show(c.name)) course_names[c.label] = c.name;
        for (const db::CourseEntry& c : app.db()->courses())
            if (!course_names.count(c.label) && !c.name.empty() && can_show(c.name)) course_names[c.label] = c.name;
        const auto course_name = [&](const std::string& label) {
            const auto it = course_names.find(label);
            return it != course_names.end() ? it->second : label;
        };
        const auto row = [&](const std::string& label) -> std::optional<db::RaceEvent> {
            for (const std::string& l : db::race_labels(label, region))
                if (std::optional<db::RaceEvent> e = rows.event(l)) return e;
            return std::nullopt;
        };
        const auto add = [&](Category& cat, QuickEvent q) {
            if (const std::optional<db::RaceEvent> e = row(q.race)) {
                q.course = e->course, q.laps = e->laps, q.grid = e->grid;
                if (q.course_name.empty() || !can_show(q.course_name)) q.course_name = course_name(e->course);
            }
            if (!can_show(q.name)) q.name = cat.title + " " + std::to_string(cat.events.size() + 1) + ": " + q.course_name;
            if (q.course.empty() || !app.vfs()->exists("crs/" + q.course)) return; // (an event without a course of the disc's)
            cat.events.push_back(events_.size());
            events_.push_back(std::move(q));
        };
        // Gran Turismo mode's event lists, each race of an event.
        for (const menu::SaveEditor::EventList& l : editor.events()) {
            Category cat{can_show(l.title) ? l.title : "Events " + std::to_string(categories_.size() + 1), "Gran Turismo mode", {}};
            for (const menu::SaveEditor::Event& e : l.events)
                for (size_t r = 0; r < e.races.size(); ++r) {
                    QuickEvent q;
                    q.kind = Kind::Event, q.race = q.id = e.races[r].label, q.course_name = e.races[r].name;
                    q.name = e.races.size() > 1 ? e.name + " " + std::to_string(r + 1) + ": " + e.races[r].name : e.name;
                    add(cat, std::move(q));
                }
            if (!cat.events.empty()) categories_.push_back(std::move(cat));
        }
        // The license tests.
        for (const menu::SaveEditor::License& l : editor.licenses()) {
            std::string license = l.name;
            if (!can_show(license)) { // ("l0b" .. : the license's letters)
                license = l.category.size() > 2 ? l.category.substr(2) : l.category;
                for (char& ch : license) ch = char(std::toupper(static_cast<unsigned char>(ch)));
                license += " License";
            }
            Category cat{license, "License tests", {}};
            for (const menu::SaveEditor::LicenseTest& t : l.tests) {
                QuickEvent q;
                q.kind = Kind::License, q.race = t.label, q.id = "license:" + t.label, q.name = t.name;
                add(cat, std::move(q));
            }
            if (!cat.events.empty()) categories_.push_back(std::move(cat));
        }
        // The missions.
        {
            Category cat{"Missions", "Missions", {}};
            for (const menu::SaveEditor::Mission& m : editor.missions()) {
                QuickEvent q;
                q.kind = Kind::Mission, q.race = m.label, q.id = "mission:" + m.label, q.name = m.name;
                add(cat, std::move(q));
            }
            if (!cat.events.empty()) categories_.push_back(std::move(cat));
        }
        // Arcade's single race: every course of the disc's lists that has a course file.
        {
            Category cat{"Single Race", "Arcade", {}};
            std::set<std::string> seen;
            for (const menu::SaveEditor::Course& c : editor.courses()) {
                if (!seen.insert(c.label).second || !app.vfs()->exists("crs/" + c.label)) continue;
                QuickEvent q;
                q.kind = Kind::Arcade, q.id = "arcade:" + c.label, q.course = c.label, q.name = q.course_name = course_name(c.label);
                cat.events.push_back(events_.size());
                events_.push_back(std::move(q));
            }
            if (!cat.events.empty()) categories_.push_back(std::move(cat));
        }
        // The mods' courses (formats/db/mod_courses.h): Arcade's single race on each, as on a disc course.
        {
            Category cat{"Single Race", "Mods' courses", {}};
            for (const db::ModCourseDef& c : app.db() ? app.db()->mod_courses().courses() : std::vector<db::ModCourseDef>{}) {
                if (!app.vfs()->exists("crs/" + c.label)) continue;
                QuickEvent q;
                q.kind = Kind::Arcade, q.id = "arcade:" + c.label, q.course = c.label, q.name = q.course_name = c.name;
                cat.events.push_back(events_.size());
                events_.push_back(std::move(q));
            }
            if (!cat.events.empty()) categories_.push_back(std::move(cat));
        }
        read_mod_events(app, course_name);
        LOG_INFO("Quick race: %zu events in %zu lists", events_.size(), categories_.size());
    }

    // The mods' events: a list's chapters, each a page of its events. An event whose course or opponents' cars are missing is
    // left out (the log says which).
    template <class Name> void read_mod_events(App& app, const Name& course_name) {
        gt3r::Vfs* vfs = app.vfs();
        std::vector<std::string> warnings;
        const std::vector<db::ModEventList> lists = db::read_mod_events(
            [vfs](const std::string& dir) { return vfs->list_dir(dir); },
            [vfs](const std::string& path) -> std::optional<std::string> {
                const std::optional<Bytes> b = vfs->read(path);
                if (!b) return std::nullopt;
                return std::string(b->begin(), b->end());
            },
            &warnings);
        for (const std::string& w : warnings) LOG_WARN("Mod events: %s", w.c_str());
        for (const db::ModEventList& l : lists) {
            const int li = int(mod_lists_.size());
            mod_lists_.push_back({l.file, l.title, l.garage_slots, l.cars, l.chapters, l.kudos, l.car_cpf, l.home ? l.home->help_font : std::string(),
                                  l.race_hud ? std::make_shared<const db::ModRaceHud>(*l.race_hud) : nullptr,
                                  std::make_shared<const db::ModEventList>(l)});
            const std::string group = "Mods' events: " + l.title;
            Category garage{"Garage", group, {}};
            for (size_t k = 0; k < l.cars.size(); ++k) {
                const db::ModCarChallenge& c = l.cars[k];
                const std::string missing = !vfs->exists("crs/" + c.course) ? "the course " + c.course : !cars_->find(c.label) ? "the car " + c.label : "";
                if (!missing.empty()) {
                    LOG_WARN("Mod events: %s, the %s challenge left out: no %s", l.file.c_str(), c.label.c_str(), missing.c_str());
                    continue;
                }
                QuickEvent q;
                q.kind = Kind::CarChallenge, q.id = "mod:" + l.file + "#car:" + c.label, q.course = c.course, q.course_name = course_name(c.course);
                q.name = cars_->name(c.label), q.grid = 1, q.mod = int(k), q.list = li;
                garage.events.push_back(events_.size());
                events_.push_back(std::move(q));
            }
            if (!garage.events.empty()) categories_.push_back(std::move(garage));
            for (const db::ModEventChapter& c : l.chapters) {
                Category cat{c.name, group, {}};
                for (const db::ModEvent& e : c.events) {
                    std::string missing;
                    if (!vfs->exists("crs/" + e.course)) missing = "the course " + e.course;
                    for (const db::ModEventRace& r : e.more)
                        if (missing.empty() && !vfs->exists("crs/" + r.course)) missing = "the course " + r.course;
                    for (const db::ModEventCar& o : e.opponents)
                        if (missing.empty() && !cars_->find(o.label)) missing = "the car " + o.label;
                    if (!missing.empty()) {
                        LOG_WARN("Mod events: %s, %s left out: no %s", l.file.c_str(), e.id.c_str(), missing.c_str());
                        continue;
                    }
                    QuickEvent q;
                    q.kind = Kind::ModEvent, q.id = "mod:" + l.file + "#" + e.id, q.course = e.course, q.course_name = course_name(e.course);
                    q.name = e.name.empty() ? q.course_name : e.name;
                    q.laps = e.laps, q.grid = int(e.opponents.size()) + 1, q.mod = int(mod_events_.size()), q.list = li, q.chapter = c.id;
                    mod_events_.push_back(e);
                    cat.events.push_back(events_.size());
                    events_.push_back(std::move(q));
                }
                if (!cat.events.empty()) categories_.push_back(std::move(cat));
            }
        }
    }
    // A mod event won before (config.ini [quickrace_mod_events]).
    bool mod_passed(const QuickEvent& e) const { return app_.config().get(kModEventsSection, mod_key(e)).value_or("") == "won"; }
    static std::string mod_key(const QuickEvent& e) { return e.id.substr(4); } // ("mod:" off)
    // An event of list `list` won (its key "<list file>#<id>"), saved; a chapter it makes won (each of its events won) is
    // kept for the results page to say (<list file>#chapter_won: its place from 1).
    void mark_won(int list, const std::string& key) {
        if (list < 0 || size_t(list) >= mod_lists_.size()) return;
        const ModList& l = mod_lists_[size_t(list)];
        const std::string id = key.substr(key.find('#') + 1);
        const auto all_won = [&](const db::ModEventChapter& ch) {
            return !ch.events.empty() && std::all_of(ch.events.begin(), ch.events.end(), [&](const db::ModEvent& ev) { return won(l.file + "#" + ev.id); });
        };
        for (size_t c = 0; c < l.chapters.size(); ++c)
            for (const db::ModEvent& ev : l.chapters[c].events)
                if (ev.id == id) {
                    const bool before = all_won(l.chapters[c]);
                    app_.config().set(kModEventsSection, key, "won");
                    if (!before && all_won(l.chapters[c])) app_.config().set(kModEventsSection, l.file + "#chapter_won", std::to_string(c + 1));
                    return app_.save_config();
                }
        app_.config().set(kModEventsSection, key, "won"), app_.save_config();
    }
    bool won(const std::string& key) const { return app_.config().get(kModEventsSection, key).value_or("") == "won"; }
    // A list's garage, as config.ini keeps it (cars the catalog no longer has left out).
    std::vector<PickedCar> garage_of(int list) const {
        std::vector<PickedCar> out;
        const std::string v = app_.config().get(kModGarageSection, mod_lists_[size_t(list)].file).value_or("");
        for (std::string_view item : gt3r::split(v, ',')) {
            const std::string t(gt3r::trim(item));
            const size_t colon = t.find(':');
            PickedCar c{t.substr(0, colon), colon == std::string::npos ? 0 : std::atoi(t.c_str() + colon + 1)};
            if (!c.label.empty() && cars_->find(c.label)) out.push_back(c);
        }
        return out;
    }
    void set_garage(int list, const std::vector<PickedCar>& cars) {
        std::string v;
        for (const PickedCar& c : cars) v += (v.empty() ? "" : ",") + c.label + ":" + std::to_string(c.paint);
        app_.config().set(kModGarageSection, mod_lists_[size_t(list)].file, v);
        app_.save_config();
    }
    // A chapter of a list won: every event of it listed here won.
    bool chapter_won(int list, const std::string& id) const {
        for (const QuickEvent& e : events_)
            if (e.kind == Kind::ModEvent && e.list == list && e.chapter == id && !mod_passed(e)) return false;
        return true;
    }
    std::string chapter_name(int list, const std::string& id) const {
        for (const db::ModEventChapter& c : mod_lists_[size_t(list)].chapters)
            if (c.id == id) return c.name;
        return id;
    }
    // A car challenge opened: at the start, by its chapter won, or by its event's special race won.
    bool challenge_open(const QuickEvent& e) const {
        const auto& l = mod_lists_[size_t(e.list)];
        const db::ModCarChallenge& c = l.cars[size_t(e.mod)];
        if (c.open.empty()) return true;
        if (std::any_of(l.chapters.begin(), l.chapters.end(), [&](const db::ModEventChapter& ch) { return ch.id == c.open; }))
            return chapter_won(e.list, c.open);
        return app_.config().get(kModEventsSection, l.file + "#special:" + c.open).has_value();
    }
    // An event's special race judged on its race's Kudos (`total`) in `car`: won once (`<list>#special:<id>`), the race's
    // verdict kept for its page after the Kudos (`<list>#special_race` = id, 1 passed | 0 failed | - not valid: the car
    // or the hours not the special's).
    void judge_special(const std::string& file, const db::ModEvent& m, const std::string& car, float total) {
        if (practice_ || !(m.special > 0) || app_.config().get(kModEventsSection, file + "#special:" + m.id)) return;
        const bool valid = (m.special_car.empty() || m.special_car == car) && db::special_hours_hold(m, (long long)std::time(nullptr));
        const bool passed = valid && total + 0.0001f >= m.special;
        if (passed) app_.config().set(kModEventsSection, file + "#special:" + m.id, "1");
        app_.config().set(kModEventsSection, file + "#special_race", m.id + "," + (passed ? "1" : valid ? "0" : "-"));
        LOG_INFO("Quick race: special race %s: %s", m.id.c_str(), passed ? "passed" : valid ? "failed" : "not valid");
    }
    bool in_garage(int list, const std::string& label) const {
        const std::vector<PickedCar> g = garage_of(list);
        return std::any_of(g.begin(), g.end(), [&](const PickedCar& c) { return c.label == label; });
    }
    std::string challenge_state(const QuickEvent& e) const {
        const db::ModCarChallenge& c = mod_lists_[size_t(e.list)].cars[size_t(e.mod)];
        if (in_garage(e.list, c.label)) return "In your garage";
        if (won(mod_key(e))) return "Won";
        if (!challenge_open(e)) {
            const auto& chs = mod_lists_[size_t(e.list)].chapters;
            if (std::any_of(chs.begin(), chs.end(), [&](const db::ModEventChapter& ch) { return ch.id == c.open; }))
                return "Opens once " + chapter_name(e.list, c.open) + " is won";
            return "Opens with a special race";
        }
        return "Open";
    }

    // ---- Pages ---------------------------------------------------------------------------------------------------------
    std::string title(const Page& p) const {
        if (p.kind == Page::List) return categories_[p.category].group + ": " + categories_[p.category].title;
        if (p.kind == Page::Setup && event_ >= 0) return events_[size_t(event_)].name;
        if (p.kind == Page::Custom) return custom_.name.empty() ? std::string("Custom race") : "Custom race: " + custom_.name;
        if (p.kind == Page::Courses) return "Custom race: the course";
        if (p.kind == Page::Series && series_) return events_[size_t(series_->event)].name;
        return "Choose an event";
    }
    const QuickEvent* shown_event(const Page& p) const {
        if (p.kind == Page::Setup) return event_ >= 0 ? &events_[size_t(event_)] : nullptr;
        if (p.kind == Page::List) {
            const std::vector<size_t>& list = categories_[p.category].events;
            if (p.rows.selected >= 0 && p.rows.selected < int(list.size())) return &events_[list[size_t(p.rows.selected)]];
        }
        return nullptr;
    }

    void build(Page& p) {
        PageRows& r = p.rows;
        r.rows.clear();
        if (p.kind == Page::Top && !only_group_.empty()) { // (a front page's list: its garage and chapters alone)
            for (size_t i = 0; i < categories_.size(); ++i)
                if (categories_[i].group == only_group_)
                    r.action(categories_[i].title, std::to_string(categories_[i].events.size()), "list its events", [this, i] {
                        go_ = [this, i] {
                            Page n{Page::List, i, {}};
                            const std::vector<size_t>& list = categories_[i].events;
                            for (size_t k = 0; k < list.size(); ++k)
                                if (int(list[k]) == event_) n.rows.selected = int(k), n.rows.scroll.first = std::max(0, int(k) - 8);
                            pages_.push_back(std::move(n));
                        };
                    });
            return;
        }
        if (p.kind == Page::Top) {
            if (!prologue_) r.heading("Custom race");
            if (!prologue_) r.action("Custom race", custom_.name.empty() ? course_name(custom_.course) : custom_.name, "set it up", [this] {
                go_ = [this] { open_custom(); };
            });
            for (size_t i = 0; i < saved_.size() && !prologue_; ++i) {
                PageRow& row = r.action(saved_[i].name, course_name(saved_[i].course), "set it up", [this, i] {
                    go_ = [this, i] { custom_ = saved_[i], open_custom(); };
                });
                row.other = [this, i] { go_ = [this, i] { remove_saved(i); }; }, row.other_hint = "delete it";
            }
            if (event_ >= 0) r.action("Last event", events_[size_t(event_)].name, "set it up", [this] { go_ = [this] { open_setup(); }; });
            std::string group = prologue_ ? std::string() : std::string("Custom race");
            for (size_t i = 0; i < categories_.size(); ++i) {
                if (categories_[i].group != group) r.heading(group = categories_[i].group);
                r.action(categories_[i].title, std::to_string(categories_[i].events.size()), "list its events", [this, i] {
                    go_ = [this, i] {
                        Page n{Page::List, i, {}};
                        const std::vector<size_t>& list = categories_[i].events;
                        for (size_t k = 0; k < list.size(); ++k)
                            if (int(list[k]) == event_) n.rows.selected = int(k), n.rows.scroll.first = std::max(0, int(k) - 8);
                        pages_.push_back(std::move(n));
                    };
                });
            }
            return;
        }
        if (p.kind == Page::List) {
            for (size_t k : categories_[p.category].events) {
                const QuickEvent& e = events_[k];
                const std::string shown = e.kind == Kind::CarChallenge ? (in_garage(e.list, mod_lists_[size_t(e.list)].cars[size_t(e.mod)].label) ? std::string("In garage")
                                                                          : !challenge_open(e) ? std::string("Locked")
                                                                                               : lap_text(mod_lists_[size_t(e.list)].cars[size_t(e.mod)].target_ms))
                                          : e.kind == Kind::ModEvent ? (mod_passed(e) ? std::string("Won") : std::string())
                                          : e.kind == Kind::Arcade || e.name.find(e.course_name) != std::string::npos ? std::string() : e.course_name;
                r.action(e.name, shown, "set it up", [this, k] {
                    go_ = [this, k] { event_ = int(k), open_setup(); };
                });
            }
            return;
        }
        if (p.kind == Page::Courses) {
            for (const std::string& c : course_list_)
                r.action(course_name(c), "", "race here", [this, c] {
                    go_ = [this, c] {
                        custom_.course = c;
                        fit_field(), keep_custom(), pages_.pop_back();
                    };
                });
            return;
        }
        if (p.kind == Page::Custom) {
            build_custom(r);
            return;
        }
        if (p.kind == Page::Series) {
            build_series(r);
            return;
        }
        // The setup.
        if (event_ < 0) return;
        const QuickEvent& e = events_[size_t(event_)];
        r.info("Course", e.course_name);
        if (e.kind == Kind::CarChallenge) return build_challenge(r, e);
        const bool garage_list = e.kind == Kind::ModEvent && mod_lists_[size_t(e.list)].slots > 0;
        std::vector<PickedCar> garage;
        if (garage_list) {
            garage = garage_of(e.list);
            if (garage_pick_ < 0) garage_pick_ = drive_pick(e.list, garage);
            if (garage.empty()) r.info("Car", "None yet: win one in the Garage");
            else {
                std::vector<std::string> names;
                for (const PickedCar& c : garage) names.push_back(cars_->name(c.label) + ", " + paint_name(c));
                r.choice("Car", names, size_t(std::clamp(garage_pick_, 0, int(names.size()) - 1)), [this](size_t i) { garage_pick_ = int(i); });
            }
        } else
        r.action("Car", cars_->name(car_.label), "choose another", [this] {
            go_ = [this] {
                CarPickerOptions o;
                o.title = "QUICK RACE: YOUR CAR", o.now = car_;
                if (prologue_) o.allowed = [this](const CarCatalog::Car& c) { return prologue_races_.count(c.label) > 0; }; // (its arcade's cars)
                app_.push(make_car_picker(app_, cars_, o, [this](const PickedCar& c) { car_ = c, keep(); }));
            };
        });
        if (!garage_list) {
            const std::vector<CarCatalog::Paint>& paints = cars_->paints(car_.label);
            std::vector<std::string> names;
            for (const CarCatalog::Paint& c : paints) names.push_back(c.name);
            r.choice("Color", names, size_t(std::clamp(car_.paint, 0, int(names.size()) - 1)), [this](size_t i) { car_.paint = int(i), keep(); });
        }
        r.choice("Transmission", {"Automatic", "Manual"}, manual_ ? 1 : 0, [this](size_t i) { manual_ = i == 1, keep(); });
        if (e.kind == Kind::ModEvent) aids_row(r);
        if (e.kind == Kind::Arcade && prologue_) {
            r.choice("Difficulty", {"1", "2", "3"}, size_t(std::clamp(level_, 0, 2)), [this](size_t i) { level_ = int(i), keep(); });
            std::vector<std::string> laps{"The race's"};
            for (int n = 1; n <= 99; ++n) laps.push_back(std::to_string(n));
            r.choice("Laps", laps, size_t(laps_), [this](size_t i) { laps_ = int(i), keep(); });
        } else if (e.kind == Kind::Arcade) {
            // The difficulty as Arcade's slider has it: -1 .. 1 for a car with races of its own on this kind of course, else -10 .. 10.
            const int lo = arcade_has_races() ? -1 : -10, hi = -lo;
            std::vector<std::string> names;
            for (int v = lo; v <= hi; ++v) names.push_back(v > 0 ? "+" + std::to_string(v) : std::to_string(v));
            r.choice("Difficulty", names, size_t(std::clamp(level_, lo, hi) - lo), [this, lo](size_t i) { level_ = int(i) + lo, keep(); });
            std::vector<std::string> laps{"Your option's"};
            for (int n = 1; n <= 99; ++n) laps.push_back(std::to_string(n));
            r.choice("Laps", laps, size_t(laps_), [this](size_t i) { laps_ = int(i), keep(); });
        } else if (e.kind == Kind::License) {
            r.choice("Run", {"The test", "A free run on its course"}, free_run_ ? 1 : 0, [this](size_t i) { free_run_ = i == 1, keep(); });
        } else {
            if (e.kind == Kind::ModEvent && db::series_races(mod_events_[size_t(e.mod)]) > 1) {
                const db::ModEvent& m = mod_events_[size_t(e.mod)];
                for (int i = 0; i < db::series_races(m); ++i) {
                    const db::ModEventRace rc = series_race(m, i);
                    r.info("Race " + std::to_string(i + 1), course_name(rc.course) + ", " + std::to_string(rc.laps) + (rc.laps == 1 ? " lap" : " laps"));
                }
            } else if (e.laps > 0)
                r.info("Laps", std::to_string(e.laps));
            if (e.grid > 1) r.info("Opponents", std::to_string(e.grid - 1));
            if (e.kind == Kind::ModEvent) {
                if (e.mod >= 0 && e.mod < int(mod_events_.size()))
                    for (size_t k = 0; k < mod_events_[size_t(e.mod)].opponents.size(); ++k) {
                        const db::ModEventCar& o = mod_events_[size_t(e.mod)].opponents[k];
                        r.info("Opponent " + std::to_string(k + 1), cars_->name(o.label) + ", " + paint_name({o.label, o.paint}));
                    }
                r.info("Goal", goal_text(mod_events_[size_t(e.mod)]));
                const auto last = mod_last_.find(e.id);
                r.info("Result", last != mod_last_.end() ? last->second : mod_passed(e) ? std::string("Won before") : std::string("Not won yet"));
            }
        }
        if (garage_list && garage.empty()) return;
        const bool series = e.kind == Kind::ModEvent && db::is_series(mod_events_[size_t(e.mod)]);
        r.action("Start", "", series ? "start the first race" : "start the race", [this] { go_ = [this] { start(app_); }; });
    }

    // The driving aids of a mod event or car challenge, as Arcade's quick tune has them (QuickTuneDrivingAssist): none, the traction
    // control, or it and the stability control (the race's TCS is on whenever the ASM is). None unless chosen: the request's
    // assist_asm, assist_tcs and RaceStart::aids (a free run takes no aids of the request).
    void aids_row(PageRows& r) {
        r.choice("Driving aids", {"None", "Traction control", "Traction and stability"}, size_t(aids_), [this](size_t i) { aids_ = int(i), keep(); });
    }

    // A car challenge's page: the car and its color, the lap to beat, the garage, and the car it replaces when full.
    void build_challenge(PageRows& r, const QuickEvent& e) {
        const ModList& l = mod_lists_[size_t(e.list)];
        const db::ModCarChallenge& c = l.cars[size_t(e.mod)];
        r.info("Car", cars_->name(c.label));
        {
            std::vector<std::string> names;
            for (const CarCatalog::Paint& p : cars_->paints(c.label)) names.push_back(p.name);
            if (challenge_paint_ < 0) challenge_paint_ = c.paint;
            if (!names.empty()) r.choice("Color", names, size_t(std::clamp(challenge_paint_, 0, int(names.size()) - 1)), [this](size_t i) { challenge_paint_ = int(i); });
        }
        r.choice("Transmission", {"Automatic", "Manual"}, manual_ ? 1 : 0, [this](size_t i) { manual_ = i == 1, keep(); });
        aids_row(r);
        r.info("Lap to beat", lap_text(c.target_ms));
        r.info("Laps", "As many as it takes");
        const std::vector<PickedCar> g = garage_of(e.list);
        const bool owned = in_garage(e.list, c.label);
        if (l.slots > 0) r.info("Garage", std::to_string(g.size()) + " of " + std::to_string(l.slots) + (l.slots == 1 ? " car" : " cars"));
        const auto last = mod_last_.find(e.id);
        r.info("Result", last != mod_last_.end() ? last->second : challenge_state(e));
        if (!challenge_open(e)) return;
        if (!owned && l.slots > 0 && int(g.size()) >= l.slots) {
            std::vector<std::string> names;
            for (const PickedCar& p : g) names.push_back(cars_->name(p.label));
            r.choice("Replaces", names, size_t(std::clamp(replace_, 0, int(names.size()) - 1)), [this](size_t i) { replace_ = int(i); });
        }
        r.action("Start", "", "start the challenge", [this] { go_ = [this] { start(app_); }; });
    }

    // ---- The custom race ------------------------------------------------------------------------------------------------
    void open_custom() {
        if (course_list_.empty())
            for (const QuickEvent& e : events_)
                if (e.kind == Kind::Arcade) course_list_.push_back(e.course);
        if (custom_.course.empty() && !course_list_.empty()) custom_.course = course_list_.front();
        if (!cars_->find(custom_.car.label)) custom_.car = car_;
        fit_field();
        if (custom_.opponents.empty() && field_size(custom_.course) > 1) fill_like_arcade(std::min(5, field_size(custom_.course) - 1));
        pages_.push_back({Page::Custom});
        keep_custom();
    }
    std::string course_name(const std::string& label) const {
        for (const QuickEvent& e : events_)
            if (e.kind == Kind::Arcade && e.course == label) return e.course_name;
        return label;
    }
    // The course's most cars (MCourseData.GetMaxCarNum: COURSE +0x11), the player's included.
    int field_size(const std::string& course) {
        if (course.empty()) return 1;
        if (const auto it = fields_.find(course); it != fields_.end()) return it->second;
        int n = 1;
        try {
            if (!probe_) probe_ = new_menus(app_);
            script::Vm& vm = probe_->vm();
            n = std::max(1, int(call(vm, "main::menu::MCourseData::GetMaxCarNum", {Value::string(course)}).as_float()));
        } catch (const std::exception& e) {
            LOG_WARN("Quick race: the course's field: %s", e.what());
        }
        return fields_[course] = n;
    }
    void fit_field() {
        const int most = field_size(custom_.course) - 1;
        if (int(custom_.opponents.size()) > most) custom_.opponents.resize(size_t(std::max(0, most)));
        if (custom_.place > int(custom_.opponents.size())) custom_.place = -1;
    }
    // `count` opponents as Arcade draws them for the player's car on the course at Arcade's level (GameRoot.set_enemy_cars in
    // Arcade's own script: MCarData.PickUpEnemyCars around the car's evaluation); places past what it drew keep their cars.
    void fill_like_arcade(int count) {
        try {
            if (!probe_) probe_ = new_menus(app_);
            menu::Runtime& rt = *probe_;
            if (!probe_arcade_) rt.start_project("arcade"), probe_arcade_ = true;
            script::Vm& vm = rt.vm();
            const auto set = [&](const char* module, const char* name, const Value& v) {
                if (std::shared_ptr<script::Reference> m = vm.member(vm.lookup(module), name)) m->set(vm, v);
            };
            menu::RaceRequest& q = rt.game().race;
            set("ArcadeProject::CourseRoot", "current_crs", Value::string(custom_.course));
            set("ArcadeProject::CarRoot", "current_car", Value::string(custom_.car.label));
            set("ArcadeProject::CarRoot", "current_col", Value::integer(custom_.car.paint));
            set("ArcadeProject::GameRoot", "current_game", Value::string("SingleRace"));
            q.course = custom_.course, q.car = custom_.car.label, q.paint = custom_.car.paint, q.enemy_level = std::clamp(fill_level_, -10, 10);
            q.difficulty = "NORMAL", q.overwrite_enemy_num = 0, q.max_entry = count + 1, q.entries.clear(), q.entry_paints.clear();
            call(vm, "ArcadeProject::GameRoot::set_enemy_cars", {Value::string(custom_.course)});
            std::vector<PickedCar> drawn;
            for (int i = 1; i <= q.overwrite_enemy_num && i < int(q.entries.size()); ++i)
                if (!q.entries[size_t(i)].empty()) drawn.push_back({q.entries[size_t(i)], i < int(q.entry_paints.size()) ? q.entry_paints[size_t(i)] : 0});
            if (drawn.empty()) {
                error_ = "Arcade draws no opponents for this car: choose them one by one.";
                return;
            }
            std::vector<PickedCar> out = drawn;
            for (size_t k = out.size(); k < size_t(count) && k < custom_.opponents.size(); ++k) out.push_back(custom_.opponents[k]);
            while (int(out.size()) < count) out.push_back(drawn[out.size() % drawn.size()]);
            custom_.opponents = out;
        } catch (const std::exception& e) {
            error_ = std::string("Arcade's draw failed: ") + e.what();
            LOG_WARN("Quick race: %s", error_.c_str());
        }
    }
    void build_custom(PageRows& r) {
        r.action("Course", course_name(custom_.course), "choose another", [this] {
            go_ = [this] {
                Page n{Page::Courses, 0, {}};
                for (size_t i = 0; i < course_list_.size(); ++i)
                    if (course_list_[i] == custom_.course) n.rows.selected = int(i), n.rows.scroll.first = std::max(0, int(i) - 8);
                pages_.push_back(std::move(n));
            };
        });
        {
            std::vector<std::string> laps;
            for (int n = 1; n <= kMaxLaps; ++n) laps.push_back(std::to_string(n));
            r.choice("Laps", laps, size_t(std::clamp(custom_.laps, 1, kMaxLaps) - 1), [this](size_t i) { custom_.laps = int(i) + 1, keep_custom(); });
        }
        r.action("Your car", cars_->name(custom_.car.label) + ", " + paint_name(custom_.car), "choose another", [this] {
            go_ = [this] { pick(-1); };
        });
        r.choice("Transmission", {"Automatic", "Manual"}, manual_ ? 1 : 0, [this](size_t i) { manual_ = i == 1, keep(); });
        const int most = field_size(custom_.course) - 1;
        if (most <= 0) {
            r.info("Opponents", "none on this course");
        } else {
            std::vector<std::string> counts;
            for (int n = 1; n <= most; ++n) counts.push_back(std::to_string(n));
            const int now = std::clamp(int(custom_.opponents.size()), 1, most);
            r.choice("Opponents", counts, size_t(now - 1), [this](size_t i) {
                const int n = int(i) + 1;
                if (n < int(custom_.opponents.size())) custom_.opponents.resize(size_t(n));
                else if (n > int(custom_.opponents.size())) fill_like_arcade(n);
                fit_field(), keep_custom();
            });
            std::vector<std::string> places;
            const int cars = int(custom_.opponents.size()) + 1;
            for (int k = 1; k <= cars; ++k) places.push_back(k == 1 ? std::string("1st (pole)") : k == 2 ? "2nd" : k == 3 ? "3rd" : std::to_string(k) + "th");
            const int mine = custom_.place < 0 ? cars - 1 : std::min(custom_.place, cars - 1);
            r.choice("Your place", places, size_t(mine), [this, cars](size_t i) { custom_.place = int(i) == cars - 1 ? -1 : int(i), keep_custom(); });
            std::vector<std::string> levels;
            for (int v = -10; v <= 10; ++v) levels.push_back(v > 0 ? "+" + std::to_string(v) : std::to_string(v));
            PageRow& fill = r.choice("Fill the grid like Arcade", levels, size_t(std::clamp(fill_level_, -10, 10) + 10), [this](size_t i) { fill_level_ = int(i) - 10, keep(); });
            fill.press = [this] { go_ = [this] { fill_like_arcade(int(custom_.opponents.size())), keep_custom(); }; };
            fill.press_hint = "draw the opponents at this level";
            for (size_t k = 0; k < custom_.opponents.size(); ++k) {
                const PickedCar& o = custom_.opponents[k];
                r.action("Opponent " + std::to_string(k + 1), cars_->name(o.label) + ", " + paint_name(o), "choose another", [this, k] { go_ = [this, k] { pick(int(k)); }; });
            }
        }
        r.action("Save as...", custom_.name, "keep it under a name", [this] { go_ = [this] { ask_name(); }; });
        r.action("Start", "", "start the race", [this] { go_ = [this] { start_custom(app_); }; });
    }
    std::string paint_name(const PickedCar& c) {
        const std::vector<CarCatalog::Paint>& p = cars_->paints(c.label);
        return p[size_t(std::clamp(c.paint, 0, int(p.size()) - 1))].name;
    }
    void pick(int who) { // -1 the player's car
        CarPickerOptions o;
        o.title = who < 0 ? std::string("CUSTOM RACE: YOUR CAR") : "CUSTOM RACE: OPPONENT " + std::to_string(who + 1);
        o.now = who < 0 ? custom_.car : custom_.opponents[size_t(who)];
        app_.push(make_car_picker(app_, cars_, o, [this, who](const PickedCar& c) {
            if (who < 0) custom_.car = c;
            else if (who < int(custom_.opponents.size())) custom_.opponents[size_t(who)] = c;
            keep_custom();
        }));
    }
    void keep_custom() {
        custom_.write(app_.config(), kCustomSection);
        keep();
    }
    void read_saved() {
        saved_.clear();
        for (int n = 1; n < 1000; ++n) {
            const std::string section = kSavedSection + std::to_string(n);
            if (!app_.config().find(section)) break;
            CustomRace c;
            c.read(app_.config(), section);
            if (!c.name.empty()) saved_.push_back(std::move(c));
        }
    }
    void write_saved() {
        std::vector<gt3r::IniDocument::Section>& all = app_.config().sections();
        all.erase(std::remove_if(all.begin(), all.end(), [](const gt3r::IniDocument::Section& s) { return s.name.rfind(kSavedSection, 0) == 0; }), all.end());
        for (size_t i = 0; i < saved_.size(); ++i) saved_[i].write(app_.config(), kSavedSection + std::to_string(i + 1));
        app_.save_config();
    }
    void save_as(const std::string& name) {
        custom_.name = name;
        bool replaced = false;
        for (CustomRace& c : saved_)
            if (c.name == name) c = custom_, replaced = true; // (the same name replaces it)
        if (!replaced) saved_.push_back(custom_);
        write_saved(), keep_custom();
    }
    void remove_saved(size_t i) {
        if (i >= saved_.size()) return;
        if (custom_.name == saved_[i].name) custom_.name.clear(), keep_custom();
        saved_.erase(saved_.begin() + long(i));
        write_saved();
    }
    void ask_name() {
        typed_text_ = custom_.name, typed_ = gt3r::TextKeyboard::Result::None;
        typing_ = true, typing_started_ = false;
        if (!Ui::prompts_keyboard()) keys_.open("Name of this race", "Save", true);
    }
    void edit(App& app) {
        if (!typing_started_) {
            typing_started_ = true;
            window_ = SDL_GetRenderWindow(app.renderer());
            if (window_) SDL_StartTextInput(window_);
            return; // (the press that opened it is not its first key)
        }
        gt3r::TextKeyboard::Result r = std::exchange(typed_, gt3r::TextKeyboard::Result::None);
        if (keys_.is_open())
            if (const gt3r::TextKeyboard::Result pressed = keys_.update(app.menu(), {}, typed_text_); pressed != gt3r::TextKeyboard::Result::None) r = pressed;
        if (r == gt3r::TextKeyboard::Result::None) return;
        typing_ = false;
        keys_.close();
        if (window_) SDL_StopTextInput(window_), window_ = nullptr;
        const std::string t(gt3r::trim(typed_text_));
        if (r == gt3r::TextKeyboard::Result::Done && !t.empty()) save_as(t);
    }

    // Arcade's single race (its race row sample_entry_6: its start, tires and drivers) with the custom race's cars and places.
    void start_custom(App& app) { start_grid(app, custom_, {}); }

    // A mod event's goal, as its page says it.
    static std::string goal_text(const db::ModEvent& m) {
        const std::string t = lap_text(m.time_ms), laps = std::to_string(m.laps) + (m.laps == 1 ? " lap" : " laps");
        switch (m.goal) {
        case db::ModEvent::Goal::Lap: return "A lap under " + t + " in " + laps;
        case db::ModEvent::Goal::Average: return "An average lap under " + t + " over " + laps;
        case db::ModEvent::Goal::Time: return db::series_races(m) > 1 ? "All the races in under " + t : "The " + laps + " in under " + t;
        case db::ModEvent::Goal::Points: return "At least " + std::to_string(m.points) + " points";
        case db::ModEvent::Goal::Overtake: return "Overtake " + std::to_string(m.target_cars > 0 ? m.target_cars : m.cars) + " cars in " + t;
        case db::ModEvent::Goal::Win: break;
        }
        return db::series_races(m) > 1 ? std::string("The most points") : std::string("Finish first");
    }
    // Whether a run met a mod event's goal, and what to say of it.
    // The car of the list's garage its garage page made the one to drive ([quickrace_mod_garage] `<list file>#drive`),
    // else the first.
    int drive_pick(int list, const std::vector<PickedCar>& garage) const {
        const std::string d = app_.config().get(kModGarageSection, mod_lists_[size_t(list)].file + "#drive").value_or("");
        const auto it = std::find_if(garage.begin(), garage.end(), [&](const PickedCar& c) { return c.label == d.substr(0, d.find(':')); });
        return it == garage.end() ? 0 : int(it - garage.begin());
    }

    static std::pair<bool, std::string> judge(const db::ModEvent& m, const menu::RaceResult& r) {
        if (!r.finished) return {false, "Not finished"};
        switch (m.goal) {
        case db::ModEvent::Goal::Lap: {
            const bool ok = r.best_lap_ms > 0 && r.best_lap_ms <= m.time_ms;
            return {ok, (r.best_lap_ms > 0 ? "Best lap " + lap_text(r.best_lap_ms) : std::string("No lap")) + (ok ? ": won" : ": not won")};
        }
        case db::ModEvent::Goal::Average: {
            const long long avg = m.laps > 0 ? (long long)r.time_ms / m.laps : 0;
            const bool ok = avg > 0 && avg <= m.time_ms;
            return {ok, "Average " + lap_text(avg) + (ok ? ": won" : ": not won")};
        }
        case db::ModEvent::Goal::Time: {
            const bool ok = r.time_ms <= m.time_ms;
            return {ok, ok ? "In " + lap_text(r.time_ms) + ": won" : std::string("Out of time: not won")};
        }
        case db::ModEvent::Goal::Overtake: {
            const int n = std::max(0, r.overtakes), goal = m.target_cars > 0 ? m.target_cars : m.cars;
            return {n >= goal, std::to_string(n) + " of " + std::to_string(goal) + " cars overtaken" + (n >= goal ? ": won" : ": not won")};
        }
        case db::ModEvent::Goal::Win:
        case db::ModEvent::Goal::Points: break;
        }
        const bool ok = r.place < (m.goal == db::ModEvent::Goal::Win && m.target_place > 0 ? m.target_place : 1); // (its target place or better)
        return {ok, ordinal(r.place + 1) + (ok ? ": won" : ": not won")};
    }

    // The race's Kudos so far for the own display: its style and penalties counted as its result will count them (the clean
    // race's bonus only at its end), a joker's doubled. Taken by the next start_grid.
    static std::function<std::optional<float>()> kudos_so_far(const db::ModEventList::Kudos& rules, const db::ModEvent& m, db::KudosRace k,
                                                             std::shared_ptr<const race::StyleCount> style, bool joker) {
        if (!style) return nullptr;
        k.finished = true, k.won = true;
        return [rules, m, k, style, joker]() -> std::optional<float> {
            db::KudosRace r = k;
            // (a slide under way counted as it climbs, not only once it ends)
            r.slides = style->live_slides(), r.slide_points = style->live_slide_points(), r.penalty_points = style->penalty_points();
            const db::KudosParts p = db::event_kudos_parts(rules, m, r);
            const float v = p.style + (r.penalty_points > 0 ? p.penalty : 0);
            return joker ? 2 * v : v;
        };
    }
    std::function<std::optional<float>()> next_kudos_so_far_; // (the next mod race's: kudos_so_far)

    // A race of the custom race's kind: `custom`'s course, laps, cars and the player's place; `on_result` given each run's result.
    void start_grid(App& app, CustomRace custom, std::function<void(const menu::RaceResult&)> on_result, s64 time_limit_ms = 0,
                    std::function<void(const race::CarState&, float)> on_step = {}, const db::ModEvent* fly = nullptr,
                    std::shared_ptr<const race::StyleCount> style = nullptr) {
        if (custom.course.empty() || !cars_->find(custom.car.label)) return;
        app.course_ahead().want(app.vfs(), app.gpu(), custom.course);
        try {
            std::unique_ptr<menu::Runtime> rt = new_menus(app);
            rt->start_project("arcade");
            menu::GameState& g = rt->game();
            menu::RaceRequest& q = g.race;
            q = menu::RaceRequest{};
            q.sequence = "single_race", q.race = "sample_entry_6", q.course = custom.course, q.laps = std::clamp(custom.laps, 1, kMaxLaps);
            q.car = custom.car.label, q.paint = custom.car.paint, q.manual = manual_ ? 1 : 0, q.garage_slot = -1;
            q.assist_asm = g.option_int("assist_asm", 0), q.assist_tcs = g.option_int("assist_tcs", 0);
            if (mod_aids_) q.assist_asm = aids_ == 2, q.assist_tcs = aids_ >= 1; // (a mod event's own row)
            const int n = std::min(int(custom.opponents.size()), field_size(custom.course) - 1);
            q.max_entry = n + 1, q.overwrite_enemy_num = 0;
            script::Vm& vm = rt->vm();
            const Value game = vm.lookup("main::game");
            const Value shift = vm.lookup("main::menu::MCarData::ShiftCarCode");
            // The entry table as Arcade's doGame leaves it: every entry through ShiftCarCode (the dirt and snow versions).
            for (int i = 0; i <= n; ++i) {
                const PickedCar& c = i == 0 ? custom.car : custom.opponents[size_t(i - 1)];
                const Value car = call(vm, shift, {Value::string(c.label), Value::string(custom.course)});
                call(vm, vm.attribute(game, "setEntryCarCode"), {Value::integer(i), car, Value::integer(c.paint)});
            }
            q.overwrite_enemy_num = n;
            const Value type = call(vm, "main::menu::MCourseData::GetType", {Value::string(custom.course)});
            const bool loose = type.as_string() == "dirt" || type.as_string() == "snow";
            const bool normal = call(vm, "main::menu::MCarData::IsTireNormal", {Value::string(custom.car.label)}).truthy();
            q.tire = loose ? 11 : normal ? 4 : 1 + 6;
            g.major_menu_project = "arcade", g.next_sequence = "single_race", g.next_menu_project = "arcade";
            g.options["automatic_gear"] = s32(manual_ ? 0 : 1);
            menu::start_quick_work(*rt, q);
            RaceStart s;
            s.course = q.course, s.car = q.car, s.paint = q.paint, s.cars = n + 1, s.laps = q.laps;
            s.menus = rt.get(), s.sequence = "single_race";
            custom.place = std::min(custom.place, n);
            s.grid_slots = custom.grid_slots();
            if (mod_aids_) s.aids = aids_;
            s.on_result = std::move(on_result), s.time_limit_ms = time_limit_ms, s.on_player_step = std::move(on_step);
            s.alone = n == 0;
            if (fly) { // (a mod event: its course's flythrough first, under its place and the time there)
                s.flythrough = true, s.flythrough_utc = fly->utc;
                for (const ModList& l : mod_lists_)
                    for (const db::ModEventChapter& c : l.chapters)
                        for (const db::ModEvent& ev : c.events)
                            if (&ev == fly || ev.id == fly->id) {
                                s.flythrough_font = l.help_font;
                                if (l.kudos && style) s.pop_picture = l.kudos->pop_picture, s.pop_slide = l.kudos->pop_slide, s.pop_hit = l.kudos->pop_hit;
                                // Its own display (the list's options: by default), the target on it, the car's odometer.
                                const std::string hud = app.config().get("quickrace_mod_options", l.file + "#hud").value_or("own");
                                if (l.race_hud) s.pause_hud = l.race_hud, s.mod_list = l.list; // (its pause in any case)
                                if (hud == "gt4_grey") s.hud_grey = l.race_hud ? l.race_hud->grey : 0.75f;
                                if (l.race_hud && hud == "own") {
                                    s.own_hud = l.race_hud, s.mod_list = l.list;
                                    if (fly->goal == db::ModEvent::Goal::Lap || fly->goal == db::ModEvent::Goal::Time || fly->goal == db::ModEvent::Goal::Average)
                                        s.hud_target_ms = fly->time_ms;
                                    // (a race with other cars to race, not traffic: the place and the gaps to them)
                                    s.hud_rivals = !custom.opponents.empty() && fly->traffic_kmh <= 0 && fly->goal != db::ModEvent::Goal::Time &&
                                                   fly->goal != db::ModEvent::Goal::Overtake;
                                    s.hud_versus = s.hud_rivals && custom.opponents.size() == 1 && fly->more.empty();
                                    const std::string key = l.file + "#odometer:" + custom.car.label;
                                    s.odometer_m = std::max(0.0, std::strtod(app.config().get(kModEventsSection, key).value_or("0").c_str(), nullptr));
                                    App* a = &app;
                                    const double before = s.odometer_m;
                                    s.on_trip = [a, key, before](double m) {
                                        char b[48];
                                        std::snprintf(b, sizeof b, "%.1f", before + m);
                                        a->config().set(kModEventsSection, key, b), a->save_config();
                                    };
                                }
                            }
                s.style_shown = std::move(style);
                if (head_start_s_ != 0 && custom.opponents.size() == 1 && fly->more.empty()) s.head_start_s = float(head_start_s_);
                s.ghost = custom.opponents.empty() && custom.laps > 1; // (alone against the clock: the best lap's ghost)
                if (!custom.opponents.empty()) s.traffic_kmh = fly->traffic_kmh, s.traffic_corner = fly->traffic_corner;
                if (fly->goal == db::ModEvent::Goal::Overtake) s.overtake_target = fly->target_cars > 0 ? fly->target_cars : fly->cars;
                s.kudos_so_far = std::move(next_kudos_so_far_), next_kudos_so_far_ = nullptr;
                s.flythrough_caption = !fly->area.empty() ? fly->area : !fly->where.empty() ? fly->where : fly->name;
            }
            LOG_INFO("Quick race: custom race at %s, %d laps, %s and %d opponents, the player %d", q.course.c_str(), q.laps, q.car.c_str(), n, s.grid_slots[0] + 1);
            std::unique_ptr<Screen> race = make_race_screen(app, s);
            race_menus_ = std::move(rt);
            error_.clear();
            app.push(std::move(race));
        } catch (const std::exception& ex) {
            error_ = std::string("The race could not be started: ") + ex.what();
            LOG_WARN("Quick race: %s", error_.c_str());
        }
    }

    void open_setup() {
        challenge_paint_ = -1, replace_ = 0, garage_pick_ = -1; // (-1: the car the garage page set, else the first)
        Page n{Page::Setup, 0, {}};
        pages_.push_back(std::move(n));
        keep();
    }

    void keep() {
        gt3r::IniDocument& c = app_.config();
        if (event_ >= 0) c.set(kSection, "event", events_[size_t(event_)].id);
        c.set(kSection, "car", car_.label), c.set(kSection, "paint", std::to_string(car_.paint));
        c.set(kSection, "mt", manual_ ? "1" : "0"), c.set(kSection, "level", std::to_string(level_)), c.set(kSection, "laps", std::to_string(laps_));
        c.set(kSection, "run", free_run_ ? "free" : "test");
        c.set(kSection, "aids", std::to_string(aids_));
        app_.save_config();
    }

    // ---- The race ------------------------------------------------------------------------------------------------------
    std::unique_ptr<menu::Runtime> new_menus(App& app) {
        gt3r::Vfs* vfs = app.vfs();
        auto rt = std::make_unique<menu::Runtime>([vfs](const std::string& path) { return vfs->read(path); }, menus_config(app));
        rt->boot();
        menu::hold_every_license(*rt); // (nothing to unlock: an event that asks for a license offers A-spec)
        // The player's options (the view, the units, the sound's volumes) as the data folder keeps them, read only.
        if (const std::optional<std::string> t = host::read_text(app.save_dir() + "gt4r-options.txt")) rt->game().options_from_text(*t);
        // The first view: the one the last race was left in ([cameras] last_view, kept by every race), as in the player's game.
        if (const std::string last = app.config().get("cameras", "last_view").value_or(""); !last.empty())
            rt->game().options["view_type"] = std::string(race::DriveCamera::option(std::atoi(last.c_str())));
        return rt;
    }

    // Arcade's car has races of its own on the course's kind (MCarData.GetRaceCode, ARCADEINFO_NORMAL).
    bool arcade_has_races() {
        if (event_ < 0 || events_[size_t(event_)].kind != Kind::Arcade) return false;
        const std::string key = car_.label + "@" + events_[size_t(event_)].course;
        if (const auto it = has_races_.find(key); it != has_races_.end()) return it->second;
        bool has = false;
        try {
            if (!probe_) probe_ = new_menus(app_);
            script::Vm& vm = probe_->vm();
            const Value type = call(vm, "main::menu::MCourseData::GetType", {Value::string(events_[size_t(event_)].course)});
            const int kind = type.as_string() == "wet" ? 1 : type.as_string() == "dirt" ? 2 : type.as_string() == "snow" ? 3 : 0;
            has = !call(vm, "main::menu::MCarData::GetRaceCode", {Value::string(car_.label), Value::integer(kind), Value::string("NORMAL")}).is_nil();
        } catch (const std::exception& e) {
            LOG_WARN("Quick race: the car's Arcade races: %s", e.what());
        }
        return has_races_[key] = has;
    }

    // Arcade's single race as GameRoot.doGame sets it up for "SingleRace", in Arcade's own script.
    void arcade_setup(menu::Runtime& rt, const QuickEvent& e) {
        menu::GameState& g = rt.game();
        menu::RaceRequest& q = g.race;
        rt.start_project("arcade");
        script::Vm& vm = rt.vm();
        const auto set = [&](const char* module, const char* name, const Value& v) {
            if (std::shared_ptr<script::Reference> m = vm.member(vm.lookup(module), name)) m->set(vm, v);
        };
        set("ArcadeProject::CourseRoot", "current_crs", Value::string(e.course));
        set("ArcadeProject::CarRoot", "current_car", Value::string(car_.label));
        set("ArcadeProject::CarRoot", "current_col", Value::integer(car_.paint));
        set("ArcadeProject::GameRoot", "current_game", Value::string("SingleRace"));
        q.course = e.course, q.car = car_.label, q.paint = car_.paint;
        if (arcade_has_races()) q.difficulty = level_ < 0 ? "EASY" : level_ > 0 ? "HARD" : "NORMAL";
        else q.enemy_level = std::clamp(level_, -10, 10);
        q.overwrite_enemy_num = 0;
        g.major_menu_project = "arcade", g.next_sequence = "single_race", g.next_menu_project = "arcade";
        // The field: the course's most cars, two for an open car of model type 2 (the open-top option's page is not asked).
        int max_entry = int(call(vm, "main::menu::MCourseData::GetMaxCarNum", {Value::string(e.course)}).as_float());
        if (call(vm, "main::menu::MCarData::GetOpenModelType", {Value::string(car_.label)}).as_float() == 2 && max_entry > 2) max_entry = 2;
        q.max_entry = std::max(1, max_entry);
        call(vm, "ArcadeProject::GameRoot::set_enemy_cars", {Value::string(e.course)});
        // Every entry through ShiftCarCode (the dirt and snow versions).
        const Value game = vm.lookup("main::game");
        const Value shift = vm.lookup("main::menu::MCarData::ShiftCarCode");
        for (int i = 0; i < q.overwrite_enemy_num + 1; ++i) {
            const Value got = call(vm, vm.attribute(game, "getEntryCarCode"), {Value::integer(i)});
            const std::vector<Value>* pair = got.items();
            if (!pair || pair->size() < 2) continue;
            const Value car = call(vm, shift, {(*pair)[0], Value::string(e.course)});
            call(vm, vm.attribute(game, "setEntryCarCode"), {Value::integer(i), car, (*pair)[1]});
        }
        if (laps_ > 0) q.laps = laps_;
        // The setting page's tire: on dirt 11, else its default (the fifth of the normal tires, the second of the racing ones).
        const Value type = call(vm, "main::menu::MCourseData::GetType", {Value::string(e.course)});
        const bool loose = type.as_string() == "dirt" || type.as_string() == "snow";
        const bool normal = call(vm, "main::menu::MCarData::IsTireNormal", {Value::string(car_.label)}).truthy();
        q.tire = loose ? 11 : normal ? 4 : 1 + 6;
    }

    // Prologue's arcade's setupRace: its dirt race on a dirt course (the car's dirt version), else the car's own race, "_h" or "_p"
    // after it at the second and third difficulty; the course's field.
    void prologue_setup(menu::Runtime& rt, const QuickEvent& e) {
        script::Vm& vm = rt.vm();
        menu::RaceRequest& q = rt.game().race;
        const bool dirt = prologue_dirt_[e.course];
        std::string race = dirt ? vm.lookup("main::prologue::DIRT_RACECODE").to_string() : prologue_races_[car_.label];
        const int level = std::clamp(level_, 0, 2);
        if (level == 1) race += "_h";
        if (level == 2) race += "_p";
        q.race = race, q.course = e.course, q.max_entry = e.grid, q.paint = car_.paint;
        const std::string car = dirt ? vm.lookup("main::prologue::DIRT_PREFIX").to_string() + car_.label : car_.label;
        vm.member(vm.lookup("main::game"), "car_code")->set(vm, Value::string(car)); // (the dirt version's row kept beside its car)
        rt.game().options["difficulty"] = s32(level);
        if (laps_ > 0) q.laps = laps_;
    }

    // The event's course read and built while the rest goes on; not a license test's or a mission's, which has its road section's
    // own cones.
    void build_ahead(App& app) {
        if (event_ < 0) return;
        const QuickEvent& e = events_[size_t(event_)];
        if (e.kind == Kind::Mission || (e.kind == Kind::License && !free_run_)) return;
        app.course_ahead().want(app.vfs(), app.gpu(), e.course);
    }

    void start(App& app) {
        if (event_ < 0) return;
        build_ahead(app);
        const QuickEvent& e = events_[size_t(event_)];
        if (e.kind == Kind::ModEvent) return start_mod_event(app, e);
        try {
            std::unique_ptr<menu::Runtime> rt = new_menus(app);
            menu::GameState& g = rt->game();
            menu::RaceRequest& q = g.race;
            q = menu::RaceRequest{};
            q.car = car_.label, q.paint = car_.paint, q.manual = manual_ ? 1 : 0, q.garage_slot = -1;
            q.assist_asm = g.option_int("assist_asm", 0), q.assist_tcs = g.option_int("assist_tcs", 0);
            std::string sequence;
            switch (e.kind) {
            case Kind::Event:
                // The event page's entry: the race's label, no course, no opponents of the scripts'.
                sequence = "solo_event", q.race = e.race, q.course = e.course, q.max_entry = e.grid > 0 ? e.grid : 6;
                break;
            case Kind::License:
                if (free_run_) sequence = "freerun", q.course = e.course, q.max_entry = 1;
                else sequence = "license", q.race = e.race, q.course = e.course, q.max_entry = std::max(1, e.grid);
                break;
            case Kind::Mission: sequence = "mission", q.race = e.race, q.course = e.course, q.max_entry = std::max(1, e.grid); break;
            case Kind::ModEvent: return; // (start_mod_event)
            case Kind::CarChallenge: {
                const db::ModCarChallenge& c = mod_lists_[size_t(e.list)].cars[size_t(e.mod)];
                q.car = c.label, q.paint = std::max(0, challenge_paint_ < 0 ? c.paint : challenge_paint_);
                q.assist_asm = aids_ == 2, q.assist_tcs = aids_ >= 1;
                sequence = "freerun", q.course = e.course, q.max_entry = 1;
                break;
            }
            case Kind::Arcade:
                sequence = "single_race";
                if (prologue_) prologue_setup(*rt, e);
                else arcade_setup(*rt, e);
                break;
            }
            q.sequence = sequence;
            g.next_sequence = sequence;
            g.options["automatic_gear"] = s32(manual_ ? 0 : 1); // (the gearbox a race of the menus reads)
            menu::start_quick_work(*rt, q);
            RaceStart s;
            s.course = q.course, s.car = q.car, s.paint = q.paint, s.cars = std::max(1, q.max_entry), s.laps = q.laps > 0 ? q.laps : 3;
            s.menus = rt.get(), s.sequence = sequence;
            if (e.kind == Kind::CarChallenge) {
                const db::ModCarChallenge& c = mod_lists_[size_t(e.list)].cars[size_t(e.mod)];
                s.target_lap_ms = c.target_ms, s.aids = aids_;
                s.on_result = [this, id = e.id, key = mod_key(e), list = e.list, car = PickedCar{q.car, q.paint}, replace = replace_](const menu::RaceResult& r) {
                    if (r.watched) return;
                    if (!r.finished) {
                        mod_last_[id] = "Not won";
                        return;
                    }
                    app_.config().set(kModEventsSection, key, "won");
                    std::vector<PickedCar> g = garage_of(list);
                    const int slots = mod_lists_[size_t(list)].slots;
                    if (slots > 0 && std::none_of(g.begin(), g.end(), [&](const PickedCar& p) { return p.label == car.label; })) {
                        if (int(g.size()) < slots) g.push_back(car);
                        else if (!g.empty()) g[size_t(std::clamp(replace, 0, int(g.size()) - 1))] = car;
                    }
                    set_garage(list, g); // (saves the config)
                    mod_last_[id] = slots > 0 ? "Won: in your garage" : "Won";
                    LOG_INFO("Quick race: car challenge %s won", id.c_str());
                };
            }
            LOG_INFO("Quick race: %s (%s) at %s with %s, paint %d, %d cars", e.name.c_str(), sequence.c_str(), q.course.c_str(), q.car.c_str(), q.paint, s.cars);
            std::unique_ptr<Screen> race = make_race_screen(app, s);
            race_menus_ = std::move(rt); // (they outlive the race screen: it runs its menus on them)
            error_.clear();
            app.push(std::move(race));
        } catch (const std::exception& ex) {
            error_ = std::string("The race could not be started: ") + ex.what();
            LOG_WARN("Quick race: %s", error_.c_str());
        }
    }

    // A mod event: a custom race with its course, laps, opponents and the player's place, the player's car and color; won
    // when the player's car finishes first.
    void start_mod_event(App& app, const QuickEvent& e) {
        if (e.mod < 0 || e.mod >= int(mod_events_.size())) return;
        const db::ModEvent& m = mod_events_[size_t(e.mod)];
        CustomRace grid;
        grid.course = m.course, grid.laps = m.laps, grid.place = m.place, grid.car = car_;
        if (mod_lists_[size_t(e.list)].slots > 0) { // (a list with a garage: one of its cars)
            const std::vector<PickedCar> g = garage_of(e.list);
            if (g.empty()) return;
            if (garage_pick_ < 0) garage_pick_ = drive_pick(e.list, g);
            grid.car = g[size_t(std::clamp(garage_pick_, 0, int(g.size()) - 1))];
        }
        for (const db::ModEventCar& o : m.opponents) // (a paint past the car's last: its last)
            grid.opponents.push_back({o.label, std::clamp(o.paint, 0, std::max(0, int(cars_->paints(o.label).size()) - 1))});
        const int field = field_size(m.course) - 1;
        if (int(grid.opponents.size()) > field) {
            LOG_WARN("Quick race: %s has %zu opponents, the course races %d", e.id.c_str(), grid.opponents.size(), field);
            grid.opponents.resize(size_t(std::max(0, field)));
        }
        const std::string id = e.id, key = mod_key(e);
        if (practice_) { // (its first race alone, the result not kept)
            grid.opponents.clear();
            mod_aids_ = true;
            struct Off {
                bool& b;
                ~Off() { b = false; }
            } off{mod_aids_};
            return start_grid(app, grid, [](const menu::RaceResult&) {});
        }
        if (db::is_series(m)) {
            Series sr;
            sr.event = int(&e - events_.data()), sr.grid = grid, sr.joker = joker_;
            sr.points.assign(grid.opponents.size() + 1, 0);
            sr.names.push_back("You (" + cars_->name(grid.car.label) + ")");
            for (const PickedCar& o : grid.opponents) sr.names.push_back(cars_->name(o.label));
            if (const ModList& list = mod_lists_[size_t(e.list)]; list.kudos) {
                sr.kudos = kudos_race(list, m, e, grid);
                sr.style = std::make_shared<race::StyleCount>(style_rules(*list.kudos));
            }
            series_ = std::move(sr);
            if (pages_.back().kind != Page::Series) pages_.push_back({Page::Series});
            return run_series_race(app);
        }
        mod_aids_ = true;
        struct Off {
            bool& b;
            ~Off() { b = false; }
        } off{mod_aids_};
        // Its Kudos ([kudos]; a time goal's): its own time allowed, the target (the goal's time here), the car's CPF.
        const ModList& list = mod_lists_[size_t(e.list)];
        std::optional<db::KudosRace> kudos;
        if (list.kudos) kudos = kudos_race(list, m, e, grid);
        const std::string kudos_key = list.file + "#kudos:" + m.id;
        const std::optional<db::ModEventList::Kudos> rules = list.kudos;
        // The race's style and penalties, counted step by step (race/style_count.h, by the list's [kudos]).
        std::shared_ptr<race::StyleCount> style;
        if (kudos && rules) style = std::make_shared<race::StyleCount>(style_rules(*rules));
        std::function<void(const race::CarState&, float)> on_step;
        if (style) on_step = [style](const race::CarState& c, float dt) { style->step(c, dt); };
        if (style && rules) next_kudos_so_far_ = kudos_so_far(*rules, m, *kudos, style, joker_);
        start_grid(app, grid, [this, id, key, m, kudos, kudos_key, rules, style, joker = joker_, list_at = e.list, car = grid.car.label](const menu::RaceResult& r) {
            if (r.watched) return;
            const auto [won, said] = judge(m, r);
            mod_last_[id] = said;
            if (won) mark_won(list_at, key);
            if (kudos && rules) {
                db::KudosRace k = *kudos;
                k.finished = r.finished, k.won = won;
                k.result_ms = m.goal == db::ModEvent::Goal::Lap ? r.best_lap_ms
                              : m.goal == db::ModEvent::Goal::Average ? (m.laps > 0 ? (long long)r.time_ms / m.laps : 0)
                                                                      : (long long)r.time_ms;
                k.place = r.place;
                if (m.goal == db::ModEvent::Goal::Overtake) k.overtakes = std::max(0, r.overtakes), k.result_ms = k.overtakes;
                keep_outcome(kudos_key, m, won, r.finished, k.result_ms, &r);
                // (a race won: its margin, the next car's time less the player's, in tenths of a second)
                if (won && r.order.size() > 1 && r.order[1].finished && r.order[1].time_ms > r.time_ms)
                    k.margin_tenths = int((r.order[1].time_ms - r.time_ms) / 100);
                if (style) {
                    style->finish();
                    k.slides = style->slides(), k.slide_points = style->slide_points(), k.penalty_points = style->penalty_points();
                }
                const db::KudosParts raw = db::event_kudos_parts(*rules, m, k), parts = joker ? db::with_joker(raw) : raw;
                keep_parts(kudos_key, parts);
                char b[32];
                std::snprintf(b, sizeof b, "%.1f", double(parts.total));
                app_.config().set(kModEventsSection, kudos_key, b); // (its last race's)
                judge_special(mod_lists_[size_t(list_at)].file, m, car, parts.total);
                settle_jokers(mod_lists_[size_t(list_at)], joker); // (saves the config)
                mod_last_[id] += std::string(", Kudos ") + b + (joker ? " (joker)" : "");
                LOG_INFO("Quick race: Kudos skill %.1f, style %.1f (%d slides, %d points), penalty %.1f (%d points)", double(parts.skill),
                         double(parts.style), k.slides, k.slide_points, double(parts.penalty), k.penalty_points);
            }
            LOG_INFO("Quick race: mod event %s, %s", id.c_str(), mod_last_[id].c_str());
        }, m.goal == db::ModEvent::Goal::Time || m.goal == db::ModEvent::Goal::Overtake ? s64(m.time_ms) : 0, on_step, &m, style);
    }

    // ---- A series: a mod event of several races (or of the points goal), run one after another --------------------------
    // Its standings are kept here until the series is over or left; only a won series is kept (config.ini).
    struct Series {
        int event = -1;                 // events_
        CustomRace grid;                // the cars and the player's place, as at the start
        int next = 0;                   // the race to run next
        std::vector<int> points;        // by entry: 0 the player
        std::vector<std::string> names; // by entry
        long long time_ms = 0;          // the races' time so far (the time goal)
        std::vector<std::string> results; // what each race run gave the player
        bool over = false, won = false;
        std::string said;
        std::optional<db::KudosRace> kudos;      // its Kudos' inputs ([kudos]), the style counted over all its races
        std::shared_ptr<race::StyleCount> style;
        bool joker = false; // (a joker played on it: its Kudos doubled)
        // A championship run from its page (an event's race asked for at once): its pages after each round
        // (make_mod_series_screen): each round's points by entry (-1 not in it), the last round's order, the standing.
        std::vector<std::vector<int>> round_points;
        std::vector<ModSeriesView::Finisher> last;
        std::vector<int> standing;
        bool pages = false; // (a round over: its pages to show)
    };

    static db::ModEventRace series_race(const db::ModEvent& m, int i) {
        return i <= 0 ? db::ModEventRace{m.course, m.laps} : m.more[size_t(std::min(i, int(m.more.size())) - 1)];
    }

    void build_series(PageRows& r) {
        if (!series_) return;
        Series& sr = *series_;
        const QuickEvent& e = events_[size_t(sr.event)];
        const db::ModEvent& m = mod_events_[size_t(e.mod)];
        const int n = db::series_races(m);
        for (int i = 0; i < n; ++i) {
            const db::ModEventRace rc = series_race(m, i);
            std::string v = course_name(rc.course) + ", " + std::to_string(rc.laps) + (rc.laps == 1 ? " lap" : " laps");
            if (i < int(sr.results.size())) v += ": " + sr.results[size_t(i)];
            else if (sr.over) v += ": not run";
            r.info("Race " + std::to_string(i + 1), v);
        }
        if (sr.over) {
            r.info("Result", sr.said);
            r.action("Done", "", "back to the event", [this] {
                go_ = [this] {
                    series_.reset();
                    if (pages_.size() > 1) pages_.pop_back();
                };
            });
            return;
        }
        if (sr.next > 0) r.info("Result", "Race " + std::to_string(sr.next) + " of " + std::to_string(n) + " run");
        r.action(sr.next == 0 ? "Start" : "Next race", "Race " + std::to_string(sr.next + 1), "start it", [this] { go_ = [this] { run_series_race(app_); }; });
        r.action("Leave the series", "", "it is not won", [this] {
            go_ = [this] {
                series_.reset();
                if (pages_.size() > 1) pages_.pop_back();
            };
        });
    }

    // A championship's pages after its round: the result and standings, then its next round's introduction (the round run
    // from there; back leaves the series and this screen) or, over, its Kudos (this screen left).
    void show_series_pages(App& app) {
        Series& sr = *series_;
        const QuickEvent& e = events_[size_t(sr.event)];
        const db::ModEvent& m = mod_events_[size_t(e.mod)];
        ModSeriesView v;
        v.event_id = m.id, v.round = int(sr.round_points.size()), v.rounds = db::series_races(m);
        v.cars.push_back(sr.grid.car.label);
        for (const PickedCar& o : sr.grid.opponents) v.cars.push_back(o.label);
        v.order = sr.last, v.points = sr.round_points, v.standing = sr.standing;
        v.target_points = m.target_points > 0 ? m.target_points : m.points;
        v.over = sr.over, v.won = sr.won;
        const std::string list = mod_lists_[size_t(e.list)].file;
        if (sr.over) {
            series_.reset();
            app.pop();
            return app.push(make_mod_series_screen(app, list, music_, std::move(v), {}, {}));
        }
        app.push(make_mod_series_screen(app, list, music_, std::move(v), [this] { loading_t_ = 0, loading_ = [this] { run_series_race(app_); }; }, [this] {
            series_.reset();
            app_.pop();
        }));
    }

    void run_series_race(App& app) {
        if (!series_ || series_->over) return;
        Series& sr = *series_;
        const QuickEvent& e = events_[size_t(sr.event)];
        const db::ModEvent m = mod_events_[size_t(e.mod)];
        const db::ModEventRace rc = series_race(m, sr.next);
        CustomRace grid = sr.grid;
        grid.course = rc.course, grid.laps = rc.laps;
        const int field = field_size(rc.course) - 1; // (a course of fewer cars: the first opponents)
        if (int(grid.opponents.size()) > field) grid.opponents.resize(size_t(std::max(0, field)));
        const s64 limit = m.goal == db::ModEvent::Goal::Time ? s64(std::max(1LL, m.time_ms - sr.time_ms)) : 0;
        mod_aids_ = true;
        struct Off {
            bool& b;
            ~Off() { b = false; }
        } off{mod_aids_};
        const std::string id = e.id, key = mod_key(e);
        std::function<void(const race::CarState&, float)> on_step;
        if (sr.style) on_step = [style = sr.style](const race::CarState& c, float dt) { style->step(c, dt); };
        if (sr.style && sr.kudos && mod_lists_[size_t(e.list)].kudos)
            next_kudos_so_far_ = kudos_so_far(*mod_lists_[size_t(e.list)].kudos, m, *sr.kudos, sr.style, sr.joker);
        start_grid(app, grid, [this, id, key, m](const menu::RaceResult& r) {
            if (r.watched || !series_ || series_->over) return;
            series_result(m, id, key, r);
        }, limit, on_step, &mod_events_[size_t(e.mod)], sr.style);
    }

    // A series race's result: the points, the time, and the series won or lost once the races left cannot change it.
    void series_result(const db::ModEvent& m, const std::string& id, const std::string& key, const menu::RaceResult& r) {
        Series& sr = *series_;
        const int n = db::series_races(m);
        ++sr.next;
        const auto end = [&](bool won, std::string said) {
            sr.over = true, sr.won = won, sr.said = std::move(said);
            mod_last_[id] = sr.said;
            if (won) mark_won(events_[size_t(sr.event)].list, key);
            // Its Kudos: its time, place or points; its style over all its races.
            const QuickEvent& qe = events_[size_t(sr.event)];
            const ModList& list = mod_lists_[size_t(qe.list)];
            if (sr.kudos && list.kudos) {
                db::KudosRace k = *sr.kudos;
                k.finished = r.finished, k.won = won;
                k.result_ms = sr.time_ms, k.points = sr.points.empty() ? 0 : sr.points[0];
                k.place = 0;
                for (size_t i = 1; i < sr.points.size(); ++i) k.place += sr.points[i] > k.points;
                if (sr.style) {
                    sr.style->finish();
                    k.slides = sr.style->slides(), k.slide_points = sr.style->slide_points(), k.penalty_points = sr.style->penalty_points();
                }
                keep_outcome(list.file + "#kudos:" + m.id, m, k.won, k.finished, k.result_ms);
                const db::KudosParts raw = db::event_kudos_parts(*list.kudos, m, k), parts = sr.joker ? db::with_joker(raw) : raw;
                keep_parts(list.file + "#kudos:" + m.id, parts);
                char b[32];
                std::snprintf(b, sizeof b, "%.1f", double(parts.total));
                app_.config().set(kModEventsSection, list.file + "#kudos:" + m.id, b);
                judge_special(list.file, m, sr.grid.car.label, parts.total);
                settle_jokers(list, sr.joker); // (saves the config)
                mod_last_[id] = sr.said += std::string(", Kudos ") + b + (sr.joker ? " (joker)" : "");
                LOG_INFO("Quick race: Kudos skill %.1f, style %.1f (%d slides, %d points), penalty %.1f (%d points)", double(parts.skill),
                         double(parts.style), k.slides, k.slide_points, double(parts.penalty), k.penalty_points);
            }
            LOG_INFO("Quick race: series %s over after %d races: %s", id.c_str(), sr.next, sr.said.c_str());
        };
        // (a championship from its page: its round's result and standings for its pages; not finished, the Kudos at once)
        if (direct_go_ == ModListGo::Race && m.goal == db::ModEvent::Goal::Points && r.finished) {
            std::vector<int> got(sr.points.size(), -1);
            sr.last.clear();
            for (size_t k = 0; k < r.order.size(); ++k) {
                const menu::RaceResult::Finisher& f = r.order[k];
                if (f.entry < 0 || f.entry >= int(got.size())) continue;
                got[size_t(f.entry)] = db::series_points(int(k));
                const long long ms = f.finished && f.time_ms != menu::kNoTime ? (long long)f.time_ms : (long long)f.estimate_ms;
                sr.last.push_back({f.entry, ms, got[size_t(f.entry)]});
            }
            sr.round_points.push_back(got);
            std::vector<int> order = sr.standing;
            if (order.empty()) // (the first round: its finishing order, then any car not in it)
                for (const ModSeriesView::Finisher& f : sr.last) order.push_back(f.entry);
            for (int i = 0; i < int(got.size()); ++i)
                if (std::find(order.begin(), order.end(), i) == order.end()) order.push_back(i);
            const auto total = [&](int e) {
                int t = 0;
                for (const std::vector<int>& p : sr.round_points)
                    if (size_t(e) < p.size() && p[size_t(e)] > 0) t += p[size_t(e)];
                return t;
            };
            std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return total(a) > total(b); });
            sr.standing = order, sr.pages = true;
        }
        if (!r.finished) {
            sr.results.push_back(m.goal == db::ModEvent::Goal::Time ? "out of time" : "not finished");
            return end(false, m.goal == db::ModEvent::Goal::Time ? "Out of time: not won" : "Not finished: not won");
        }
        if (m.goal == db::ModEvent::Goal::Time) {
            sr.time_ms += r.time_ms;
            sr.results.push_back(lap_text(r.time_ms) + " (" + lap_text(sr.time_ms) + " in all)");
            if (sr.next >= n) end(sr.time_ms <= m.time_ms, sr.time_ms <= m.time_ms ? "In " + lap_text(sr.time_ms) + ": won" : std::string("Out of time: not won"));
            return;
        }
        // The points by finishing order; the entries a smaller course left out keep theirs.
        int cars = 0;
        for (size_t k = 0; k < r.order.size(); ++k) {
            const int entry = r.order[k].entry;
            if (entry < 0 || entry >= int(sr.points.size())) continue;
            const int got = db::series_points(int(k));
            sr.points[size_t(entry)] += got;
            if (entry == 0) sr.results.push_back(ordinal(int(k) + 1) + ", " + std::to_string(got) + (got == 1 ? " point" : " points"));
            ++cars;
        }
        if (int(sr.results.size()) < sr.next) sr.results.push_back(ordinal(r.place + 1));
        const db::SeriesState st = db::series_state(m, sr.points, n - sr.next, std::max(cars, 2));
        const std::string pts = std::to_string(sr.points[0]) + " points";
        // (the points goal: every round run, as a championship's; the most points: over once decided)
        if (m.goal == db::ModEvent::Goal::Points && sr.next < n) return;
        if (st == db::SeriesState::Won) end(true, pts + ": won");
        else if (st == db::SeriesState::Lost || sr.next >= n) end(false, pts + ": not won");
    }

    void script_from_env() {
        const char* env = SDL_getenv("GT4R_QUICKRACE");
        if (!env) return;
        std::string page, save_name;
        bool fill = false;
        for (std::string_view kv : gt3r::split(env, ',')) {
            const size_t eq = kv.find('=');
            const std::string k(gt3r::trim(kv.substr(0, eq))), v(eq == std::string_view::npos ? std::string() : std::string(gt3r::trim(kv.substr(eq + 1))));
            if (k == "event") {
                event_ = -1;
                for (size_t i = 0; i < events_.size(); ++i)
                    if (events_[i].id == v || events_[i].race == v) event_ = int(i);
                if (event_ < 0) {
                    std::string near;
                    for (const QuickEvent& e : events_)
                        if (e.id.find(v) != std::string::npos && near.size() < 400) near += " " + e.id;
                    LOG_WARN("Quick race: no event %s (%s)", v.c_str(), near.c_str());
                }
            } else if (k == "car") car_.label = v;
            else if (k == "paint") car_.paint = std::atoi(v.c_str());
            else if (k == "mt") manual_ = v != "0";
            else if (k == "level") level_ = std::atoi(v.c_str());
            else if (k == "laps") laps_ = std::clamp(std::atoi(v.c_str()), 0, 99);
            else if (k == "run") free_run_ = v == "free";
            else if (k == "page") page = v;
            else if (k == "start") script_start_ = true;
            else if (k == "course") custom_.course = v;
            else if (k == "place") custom_.place = std::atoi(v.c_str()) - 1;
            else if (k == "race") {
                for (const CustomRace& c : saved_)
                    if (c.name == v) custom_ = c, page = "custom";
            } else if (k == "grid") {
                custom_.opponents.clear();
                for (std::string_view o : gt3r::split(v, '/')) custom_.opponents.push_back(CustomRace::parse(std::string(gt3r::trim(o))));
            } else if (k == "save") save_name = v;
            else if (k == "fill") fill_level_ = std::atoi(v.c_str()), fill = true;
        }
        if (page == "custom") {
            const int laps = laps_;
            if (laps > 0) custom_.laps = laps;
            if (cars_->find(car_.label) && SDL_getenv("GT4R_QUICKRACE") && std::string(SDL_getenv("GT4R_QUICKRACE")).find("car=") != std::string::npos) custom_.car = car_;
            open_custom();
            if (fill) fill_like_arcade(int(custom_.opponents.size()));
            if (!save_name.empty()) save_as(save_name);
            if (script_start_) script_start_ = false, script_custom_start_ = true;
            return;
        }
        if (event_ >= 0 && (page == "setup" || page == "cars")) pages_.push_back({Page::Setup});
        script_cars_ = page == "cars";
        if (page == "list" && event_ >= 0)
            for (size_t c = 0; c < categories_.size(); ++c)
                for (size_t k = 0; k < categories_[c].events.size(); ++k)
                    if (int(categories_[c].events[k]) == event_) {
                        Page n{Page::List, c, {}};
                        n.rows.selected = int(k);
                        pages_.push_back(std::move(n));
                    }
    }

    App& app_;
    std::shared_ptr<CarCatalog> cars_;
    std::vector<QuickEvent> events_;
    std::vector<Category> categories_;
    std::vector<Page> pages_;
    std::function<void()> go_;
    int event_ = -1;
    PickedCar car_;
    bool manual_ = false, free_run_ = false, script_start_ = false;
    int level_ = 0, laps_ = 0;
    std::map<std::string, bool> has_races_;
    std::unique_ptr<menu::Runtime> probe_;      // menus for the natives' answers on the setup page
    std::unique_ptr<menu::Runtime> race_menus_; // the last race's
    // The mods' events (QuickEvent::mod), and each one's last result this visit by its id.
    std::vector<db::ModEvent> mod_events_;
    std::map<int, long long> allowed_ms_; // by mod event: its own time allowed, its goal's time the player's target
    std::map<std::string, std::string> mod_last_;
    std::optional<Series> series_; // the series being run (Page::Series)
    struct ModList {
        std::string file, title;
        int slots = 0;
        std::vector<db::ModCarChallenge> cars;
        std::vector<db::ModEventChapter> chapters;
        std::optional<db::ModEventList::Kudos> kudos; // ([kudos]: its events' races are worth Kudos)
        std::map<std::string, float> car_cpf;
        std::string help_font; // ([home]'s: the flythrough's caption)
        std::shared_ptr<const db::ModRaceHud> race_hud; // ([race_hud]: its own race display, as its options say)
        std::shared_ptr<const db::ModEventList> list;   // (all of it: its menus' look for the race's pause)
    };

    // An event with a time goal: its race's outcome kept for the page before the Kudos (make_mod_results_screen):
    // `<list>#outcome:<id>` = won | failed | abandoned, the time made, the goal's (ms). `kudos_key`: `<list>#kudos:<id>`.
    // A race to win against other cars (one race, `r` its result): the player's place (from 1), the target's (1), then each
    // car in finishing order, "entry:label:ms" with ';' between (its time; not finished, its estimate; 0 none).
    void keep_outcome(const std::string& kudos_key, const db::ModEvent& m, bool won, bool finished, long long result_ms,
                      const menu::RaceResult* r = nullptr) {
        const size_t hash = kudos_key.rfind("#kudos:");
        if (hash == std::string::npos) return;
        const std::string key = kudos_key.substr(0, hash) + "#outcome:" + kudos_key.substr(hash + 7);
        if (m.goal == db::ModEvent::Goal::Win && m.more.empty() && r && r->order.size() > 1) {
            std::string rows;
            for (const menu::RaceResult::Finisher& f : r->order) {
                const long long ms = f.finished && f.time_ms != menu::kNoTime ? (long long)f.time_ms : (long long)f.estimate_ms;
                rows += (rows.empty() ? "" : ";") + std::to_string(f.entry) + ":" + f.car + ":" + std::to_string(ms);
            }
            app_.config().set(kModEventsSection, key, std::string(won ? "won" : finished ? "failed" : "abandoned") + ", " + std::to_string(r->place + 1) + ", " +
                                                          std::to_string(std::max(1, m.target_place)) + ", " + rows);
            return;
        }
        if (m.goal != db::ModEvent::Goal::Lap && m.goal != db::ModEvent::Goal::Time && m.goal != db::ModEvent::Goal::Average &&
            m.goal != db::ModEvent::Goal::Overtake)
            return;
        char b[96];
        // (an overtaking goal's: the cars overtaken and the target)
        const long long goal = m.goal == db::ModEvent::Goal::Overtake ? (m.target_cars > 0 ? m.target_cars : m.cars) : m.time_ms;
        std::snprintf(b, sizeof b, "%s, %lld, %lld", won ? "won" : finished ? "failed" : "abandoned", result_ms, goal);
        app_.config().set(kModEventsSection, key, b);
    }

    // A race's Kudos parts kept for the results page (make_mod_results_screen): `<list>#kudos_parts:<id>` = skill, style,
    // penalty, total, the event's Kudos before it ("-": none), and the page asked for when the race's screen comes back.
    void keep_parts(const std::string& kudos_key, const db::KudosParts& p) {
        const std::string before = app_.config().get(kModEventsSection, kudos_key).value_or("-");
        char b[96];
        std::snprintf(b, sizeof b, "%.1f,%.1f,%.1f,%.1f,%s", double(p.skill), double(p.style), double(p.penalty), double(p.total), before.c_str());
        const size_t hash = kudos_key.find("#kudos:");
        if (hash == std::string::npos) return;
        app_.config().set(kModEventsSection, kudos_key.substr(0, hash) + "#kudos_parts:" + kudos_key.substr(hash + 7), b);
        result_list_ = kudos_key.substr(0, hash), result_event_ = kudos_key.substr(hash + 7);
    }

    // A race's Kudos given ([kudos] jokers_*): the joker played on it spent, then the jokers the list's Kudos (all its
    // chapters') now bring given; how many is kept for the results page (<list>#jokers_new). Saves the config.
    void settle_jokers(const ModList& list, bool joker) {
        gt3r::IniDocument& c = app_.config();
        if (list.kudos && list.kudos->jokers_every > 0) {
            db::Jokers j = db::parse_jokers(*list.kudos, c.get(kModEventsSection, list.file + "#jokers").value_or(""));
            if (joker && j.held > 0) --j.held;
            float total = 0;
            for (const db::ModEventChapter& ch : list.chapters)
                for (const db::ModEvent& ev : ch.events)
                    if (const std::optional<std::string> v = c.get(kModEventsSection, list.file + "#kudos:" + ev.id)) total += std::strtof(v->c_str(), nullptr);
            const int given = db::give_jokers(*list.kudos, j, total);
            c.set(kModEventsSection, list.file + "#jokers", db::jokers_text(j));
            c.set(kModEventsSection, list.file + "#jokers_new", std::to_string(given));
            if (joker || given) LOG_INFO("Quick race: jokers %d held%s, %d given (Kudos %.1f, the next at %.1f)", j.held, joker ? " (one spent)" : "",
                                         given, double(total), double(j.next));
        }
        app_.save_config();
    }

    // How a race counts its style and penalties ([kudos]: race/style_count.h).
    static race::StyleRules style_rules(const db::ModEventList::Kudos& k) {
        race::StyleRules sr;
        sr.slide_speed = k.slide_speed, sr.full_speed = k.full_speed, sr.slide_angle = k.slide_angle, sr.slide_rate = k.slide_rate;
        sr.levels = k.slide_levels, sr.wall_hit = k.wall_hit, sr.hard_wall = k.hard_wall, sr.car_hit = k.car_hit;
        sr.hit_gap = k.hit_gap, sr.wall_points = k.wall_points, sr.hard_points = k.hard_points, sr.car_points = k.car_points;
        return sr;
    }

    // A mod event's race as its Kudos ([kudos]) read it before it is run: its time allowed and target (a time goal), the
    // car's CPF, the opponents and their mean CPF (the list's [car_cpf], 1 without).
    db::KudosRace kudos_race(const ModList& list, const db::ModEvent& m, const QuickEvent& e, const CustomRace& grid) const {
        db::KudosRace k;
        const auto own = allowed_ms_.find(e.mod);
        k.allowed_ms = own != allowed_ms_.end() ? own->second : m.time_ms, k.target_ms = m.time_ms;
        k.target_cars = m.target_cars > 0 ? m.target_cars : m.cars;
        k.target_place = m.target_place > 0 ? m.target_place : 1;
        k.target_points = m.target_points;
        const auto cpf = [&](const std::string& label) {
            const auto c = list.car_cpf.find(label);
            return c != list.car_cpf.end() ? c->second : 1.0f;
        };
        k.cpf = cpf(grid.car.label);
        k.opponents = int(grid.opponents.size());
        if (k.opponents == 1 && m.more.empty()) k.head_start_s = head_start_s_;
        if (k.opponents > 0) {
            float sum = 0;
            for (const PickedCar& o : grid.opponents) sum += cpf(o.label);
            k.opponents_cpf = sum / float(k.opponents);
        }
        return k;
    }

    std::vector<ModList> mod_lists_;
    std::string only_group_, only_title_; // a front page's list: its categories' group, its title
    std::string music_;                    // its pages' music (a host path, "" none)
    int challenge_paint_ = -1, replace_ = 0, garage_pick_ = 0; // a car challenge's page's choices; a garage list's event's car
    int aids_ = 0;          // a mod event's or car challenge's driving aids: 0 none, 1 the TCS, 2 the TCS and ASM ([quickrace] aids)
    bool mod_aids_ = false; // start_grid for a mod event (its aids_)
    ModListGo direct_go_ = ModListGo::Page; // an event's page asked for its race (or practice) at once
    // The loading's words ([home] loading, in its item_font) at the bottom right of the black page, grey.
    void draw_loading(App& app, Ui& ui) {
        const int at = series_ ? series_->event : event_;
        if (at < 0 || size_t(at) >= events_.size() || events_[size_t(at)].list < 0) return;
        const ModList& l = mod_lists_[size_t(events_[size_t(at)].list)];
        if (!l.list || !l.list->home || l.list->home->loading.empty()) return;
        const db::ModEventList::Home& h = *l.list->home;
        if (!loading_font_tried_) {
            loading_font_tried_ = true;
            if (!h.item_font.empty() && app.vfs() && loading_font_.load(app.renderer(), *app.vfs(), h.item_font) && h.item_scale > 0)
                loading_font_.set_scale(h.item_scale);
        }
        if (!loading_font_.ok()) return;
        const float px = float(Ui::kHeight) / 480.0f, x0 = (ui.width() - 640 * px) / 2;
        const float x = x0 + float(h.loading_right) * px - loading_font_.width(h.loading, px);
        loading_font_.draw(app.renderer(), h.loading, x, float(h.loading_y) * px, px, {0.6f, 0.6f, 0.6f, 1});
    }
    PictureFont loading_font_;
    bool loading_font_tried_ = false;

    // A race waiting on the black page as the game's loading would (direct_go_'s, a championship's next round).
    static constexpr float kLoading = 1.5f;
    std::function<void()> loading_;
    float loading_t_ = 0;
    bool joker_ = false; // a joker played on that race (its Kudos doubled, spent with its result)
    int head_start_s_ = 0; // that race's head start (one opponent; seconds, below 0 the player's)
    bool went_ = false, practice_ = false; // (that race started; a practice: its first race alone, not counted)
    std::string result_list_, result_event_; // (keep_parts: the results page to show once back)
    // The custom race.
    CustomRace custom_;
    std::vector<CustomRace> saved_;
    std::vector<std::string> course_list_;
    std::map<std::string, int> fields_;
    int fill_level_ = 0;
    // Prologue's arcade: the cars' own races, the dirt courses.
    bool prologue_ = false;
    std::map<std::string, std::string> prologue_races_;
    std::map<std::string, bool> prologue_dirt_;
    bool probe_arcade_ = false, script_custom_start_ = false, script_cars_ = false;
    // A name typed.
    gt3r::TextKeyboard keys_;
    gt3r::TextKeyboard::Result typed_ = gt3r::TextKeyboard::Result::None;
    std::string typed_text_;
    bool typing_ = false, typing_started_ = false;
    SDL_Window* window_ = nullptr;
    std::string error_;
};

} // namespace

std::unique_ptr<Screen> make_quick_race_screen(App& app) { return std::make_unique<QuickRaceScreen>(app); }
std::unique_ptr<Screen> make_mod_list_screen(App& app, const std::string& list, const std::string& music, bool garage, const std::string& event,
                                             ModListGo go, long long goal_ms, bool joker, int head_start_s) {
    return std::make_unique<QuickRaceScreen>(app, list, music, garage, event, go, goal_ms, joker, head_start_s);
}

} // namespace gt4r
