#include "gt4r/formats/db/mod_quick_events.h"

#include "base/config.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <cstdlib>
#include <map>

namespace gt4r::db {

namespace {

using gt3r::to_lower;
using gt3r::trim;

// A value without a trailing " ; comment" / " # comment".
std::string value_text(std::string_view v) {
    for (size_t i = 1; i < v.size(); ++i)
        if ((v[i] == ';' || v[i] == '#') && (v[i - 1] == ' ' || v[i - 1] == '\t')) {
            v = v.substr(0, i);
            break;
        }
    return std::string(trim(v));
}

// A course or car label: lower-case letters, digits and underscores.
bool valid_label(const std::string& l) {
    if (l.empty() || l.size() > 31) return false;
    for (char c : l)
        if (!(std::islower(static_cast<unsigned char>(c)) || std::isdigit(static_cast<unsigned char>(c)) || c == '_')) return false;
    return true;
}

// A whole number, nothing else on it.
std::optional<int> number(const std::string& v) {
    if (v.empty()) return std::nullopt;
    char* end = nullptr;
    const long n = std::strtol(v.c_str(), &end, 10);
    if (!end || *end != '\0' || n < -1000000 || n > 1000000) return std::nullopt;
    return int(n);
}

std::string stem(const std::string& file) {
    std::string s = file.substr(file.rfind('/') == std::string::npos ? 0 : file.rfind('/') + 1);
    if (s.size() > 4 && s.compare(s.size() - 4, 4, ".ini") == 0) s.resize(s.size() - 4);
    return s;
}

} // namespace

KudosParts event_kudos_parts(const ModEventList::Kudos& k, const ModEvent& e, const KudosRace& race) {
    // (in single floats, each figure cut to a tenth toward 0, as the game keeps them)
    const auto tenth = [](float v) { return float(int(v * 10)) / 10; };
    KudosParts out;
    if (!race.finished) return out.total = k.abandoned, out;
    if (!race.won) return out.total = k.lost, out;
    const float step = k.step_from + float(e.step - 1) * (k.step_to - k.step_from) / float(std::max(1, k.steps));
    const auto style_and_penalty = [&] {
        out.style = tenth((float(race.slides) * k.per_slide + float(race.slide_points) * k.per_slide_point) * race.cpf * step);
        const bool clean = race.penalty_points <= 0 && race.heavy_penalties <= 0;
        const float penalty = clean ? (e.goal == ModEvent::Goal::Win || e.goal == ModEvent::Goal::Points ? k.clean_race : k.clean)
                                    : float(race.penalty_points) * k.per_penalty + float(race.heavy_penalties) * k.per_heavy;
        out.penalty = tenth(penalty * race.cpf * step);
        out.total = tenth(out.skill + out.style + out.penalty);
        return out;
    };
    // A race against other cars: its place, margin or points by the cars' match.
    if (e.goal == ModEvent::Goal::Win || e.goal == ModEvent::Goal::Points) {
        const float d = (race.opponents_cpf - race.cpf) / std::max(k.handicap, 0.001f);
        const float g = race.opponents > 0 ? (1 + (d > 0 ? d * d : -d * d)) / 2 : 0.5f;
        int laps = e.laps;
        for (const ModEventRace& r : e.more) laps += r.laps;
        const int races = 1 + int(e.more.size());
        float sum = 0, kind = k.kind_base;
        if (e.goal == ModEvent::Goal::Points) {
            const float most = float(races * series_points(0)), goal = float(e.points);
            const auto score = [&](float x) { return tenth(most > goal ? (x - goal) / (most - goal) * g : 0.0f); };
            sum = tenth(k.per_points * score(float(race.points)) + k.per_points * score(float(std::max(race.target_points, e.points)))); // (the target's)
        } else if (race.opponents == 1 && races == 1) {
            const float m = float(race.margin_tenths + 10 * race.head_start_s) / std::max(k.margin_scale, 0.001f);
            sum = tenth(k.per_margin * (1 + (m > 0 ? std::sqrt(m) : -std::sqrt(-m))) * 2 * g);
        } else {
            const float n = float(std::max(1, race.opponents));
            const auto score = [&](float place) { return tenth((n - place) / n * 2 * g); };
            sum = tenth(k.per_place * score(float(race.place)) + k.per_place * score(float(std::max(1, race.target_place) - 1))); // (the target's place)
        }
        if (race.opponents == 1) {
            const int x = std::clamp(laps * races, 1, std::max(1, k.duel_laps));
            kind += k.duel_from + float(x - 1) * (k.duel_to - k.duel_from) / float(std::max(1, k.duel_laps - 1));
        } else {
            const int x = std::clamp(laps * std::max(1, race.opponents), 1, std::max(1, k.race_laps));
            kind += k.race_from + float(x - 1) * (k.race_to - k.race_from) / float(std::max(1, k.race_laps - 1));
        }
        out.skill = tenth(sum * kind * step);
        return style_and_penalty();
    }
    // An overtaking goal: the cars overtaken and the target, from the event's cars (1) to its most (2).
    if (e.goal == ModEvent::Goal::Overtake) {
        const float lo = float(e.cars), hi = float(std::max(e.max_cars, e.cars + 1));
        const auto score = [&](int n) { return tenth(1 + std::clamp((float(n) - lo) / (hi - lo), 0.0f, 1.0f)); };
        const float sum = tenth(k.per_result * score(race.overtakes) + k.per_target * score(race.target_cars > 0 ? race.target_cars : e.cars));
        out.skill = tenth(sum * (k.kind_base + k.challenge) * step);
        return style_and_penalty();
    }
    const float allowed = float(race.allowed_ms), base = float(e.base_ms > 0 ? e.base_ms : race.allowed_ms);
    const float par = base - base * k.par_per_cpf * (race.cpf - 1);
    // A time's score: 0 at the time allowed, 1 at the par, up to 2 under it.
    const auto score = [&](float t) {
        if (t > par) return tenth(allowed > par ? (allowed - t) / (allowed - par) : 1.0f);
        const float most = k.under_par * race.cpf / (1 + k.under_par_step * float(e.step) / 24) * (base / 60000);
        return tenth(1 + std::min(most > 0 ? (par - t) / 1000 / most : 1.0f, 1.0f));
    };
    const float sum = tenth(k.per_result * score(float(race.result_ms)) + k.per_target * score(float(race.target_ms > 0 ? race.target_ms : race.allowed_ms)));
    float kind = k.kind_base + k.hotlap;
    if (e.goal == ModEvent::Goal::Time) {
        int laps = e.laps;
        for (const ModEventRace& r : e.more) laps += r.laps;
        laps = std::clamp(laps * (1 + int(e.more.size())), 1, std::max(1, k.timed_laps));
        kind = k.kind_base + k.timed_from + float(laps - 1) * (k.timed_to - k.timed_from) / float(std::max(1, k.timed_laps - 1));
    }
    out.skill = tenth(sum * kind * step);
    return style_and_penalty();
}

float event_kudos(const ModEventList::Kudos& k, const ModEvent& e, const KudosRace& race) { return event_kudos_parts(k, e, race).total; }

KudosParts with_joker(const KudosParts& p) { return {p.skill * 2, p.style * 2, p.penalty * 2, p.total * 2}; }

int give_jokers(const ModEventList::Kudos& k, Jokers& j, float total) {
    if (!(k.jokers_every > 0)) return 0;
    if (!(j.next > 0)) j.next = k.jokers_every;
    int given = 0;
    while (total > j.next && j.held < k.jokers_max) j.next += k.jokers_every, ++j.held, ++given;
    return given;
}

Jokers parse_jokers(const ModEventList::Kudos& k, const std::string& kept) {
    Jokers j;
    j.held = k.jokers_first;
    int held = 0;
    float next = 0;
    if (std::sscanf(kept.c_str(), "%d %f", &held, &next) == 2) j.held = std::max(0, held), j.next = next;
    return j;
}

std::string jokers_text(const Jokers& j) {
    char b[48];
    std::snprintf(b, sizeof b, "%d %g", j.held, double(j.next));
    return b;
}

std::optional<long long> parse_lap_time(const std::string& text) {
    const std::string t(trim(text));
    if (t.empty()) return std::nullopt;
    const size_t colon = t.find(':');
    const std::string min = colon == std::string::npos ? "" : t.substr(0, colon), sec = colon == std::string::npos ? t : t.substr(colon + 1);
    char* end = nullptr;
    long m = 0;
    if (!min.empty()) {
        m = std::strtol(min.c_str(), &end, 10);
        if (!end || *end || m < 0) return std::nullopt;
    }
    const double s = std::strtod(sec.c_str(), &end);
    if (!end || *end || sec.empty() || s < 0 || (!min.empty() && s >= 60)) return std::nullopt;
    const long long ms = (long long)m * 60000 + (long long)(s * 1000 + 0.5);
    return ms > 0 ? std::optional<long long>(ms) : std::nullopt;
}

bool is_series(const ModEvent& e) { return !e.more.empty() || e.goal == ModEvent::Goal::Points; }

bool special_hours_hold(const ModEvent& e, long long now) {
    if (e.special_from < 0 || e.special_to < 0) return true;
    std::tm t{};
    std::time_t at = std::time_t(now);
    if (e.utc < 90) {
        at += std::time_t(std::lround(e.utc * 3600));
        if (const std::tm* g = std::gmtime(&at)) t = *g;
    } else if (const std::tm* l = std::localtime(&at)) t = *l;
    const int hhmm = t.tm_hour * 100 + t.tm_min, from = e.special_from % 2400, to = e.special_to;
    return from < to ? hhmm >= from && hhmm < to : hhmm >= from || hhmm < to;
}

int series_points(int place) {
    static constexpr int kPoints[] = {10, 6, 4, 3, 2, 1};
    return place >= 0 && place < 6 ? kPoints[place] : 0;
}

SeriesState series_state(const ModEvent& e, const std::vector<int>& points, int left, int cars) {
    if (points.empty()) return SeriesState::Open;
    const int mine = points[0], most = series_points(0), least = series_points(std::max(0, cars - 1));
    left = std::max(0, left);
    if (e.goal == ModEvent::Goal::Points) {
        const int goal = e.target_points > 0 ? e.target_points : e.points; // (the player's target)
        if (mine >= goal) return SeriesState::Won;
        return mine + most * left < goal ? SeriesState::Lost : SeriesState::Open;
    }
    // The most points: ahead of every opponent even should the player take the least of each race left and they the most;
    // lost once one is sure to stay level or ahead.
    bool won = true;
    for (size_t i = 1; i < points.size(); ++i) {
        if (points[i] + least * left >= mine + most * left) return SeriesState::Lost;
        if (mine + least * left <= points[i] + most * left) won = false;
    }
    return won ? SeriesState::Won : SeriesState::Open;
}

std::optional<ModEventList> parse_mod_events(std::string_view text, const std::string& file, std::vector<std::string>* warnings) {
    const auto warn = [&](int line, const std::string& m) {
        if (warnings) warnings->push_back(file + (line > 0 ? ":" + std::to_string(line) : std::string()) + ": " + m);
    };
    ModEventList out;
    out.file = file, out.title = stem(file);

    // The lines in order: [events], [chapter] and [event] start a block each; keys belong to the last one.
    enum class Block { None, List, Garage, GaragePage, Kind, ChaptersPage, ChapterPage, EventPage, IntroPage, SetupPage, OptionsPage, ResultsPage, SpecialPage, OutcomePage, RaceHud, CarCpf, Kudos, Car, Chapter, Event, Home, HomeItem, Other } block = Block::None;
    struct Pending {
        ModEvent e;
        int line = 0;
        bool bad = false;
        std::string why;
    };
    std::optional<Pending> event;
    struct PendingCar {
        ModCarChallenge c;
        int line = 0;
        std::string why;
    };
    std::optional<PendingCar> car;
    const auto close_car = [&] {
        if (!car) return;
        PendingCar& p = *car;
        if (p.why.empty() && p.c.label.empty()) p.why = "no car";
        if (p.why.empty() && p.c.course.empty()) p.why = "no course";
        if (p.why.empty() && p.c.target_ms <= 0) p.why = "no time";
        if (!p.why.empty()) warn(p.line, "car challenge left out: " + p.why);
        else out.cars.push_back(std::move(p.c));
        car.reset();
    };
    int n = 0, chapter_events = 0;
    const auto chapter = [&]() -> ModEventChapter& {
        if (out.chapters.empty()) out.chapters.push_back({});
        return out.chapters.back();
    };
    const auto close_event = [&] {
        if (!event) return;
        Pending& p = *event;
        if (!p.bad && p.e.course.empty()) p.bad = true, p.why = "no course";
        if (!p.bad && p.e.goal != ModEvent::Goal::Win && p.e.goal != ModEvent::Goal::Points && p.e.time_ms <= 0) p.bad = true, p.why = "a goal with no time";
        if (!p.bad && p.e.goal == ModEvent::Goal::Points && p.e.points <= 0) p.bad = true, p.why = "the points goal with no points";
        if (!p.bad && p.e.goal == ModEvent::Goal::Overtake && (p.e.cars <= 0 || p.e.opponents.empty() || !p.e.more.empty()))
            p.bad = true, p.why = "the overtaking goal with no cars to overtake, no opponents or several races";
        if (!p.bad && p.e.goal == ModEvent::Goal::Overtake && p.e.max_cars < p.e.cars) p.e.max_cars = p.e.cars + 10;
        if (!p.bad && !p.e.more.empty() && (p.e.goal == ModEvent::Goal::Lap || p.e.goal == ModEvent::Goal::Average))
            p.bad = true, p.why = "a lap or average goal over several races";
        for (ModEventRace& r : p.e.more)
            if (r.laps <= 0) r.laps = p.e.laps; // (the event's laps, wherever they were given)
        if (p.bad) warn(p.line, "event left out: " + p.why);
        else {
            ModEventChapter& c = chapter();
            ++chapter_events;
            p.e.step = c.step >= 0 ? c.step : int(out.chapters.size()) - 1;
            if (p.e.id.empty()) p.e.id = std::to_string(out.chapters.size()) + "." + std::to_string(chapter_events);
            c.events.push_back(std::move(p.e));
        }
        event.reset();
    };
    for (std::string_view raw : gt3r::split(text, '\n')) {
        ++n;
        const std::string_view line = trim(raw);
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line.front() == '[') {
            const size_t close = line.find(']');
            if (close == std::string_view::npos) {
                warn(n, "a section's name without its ]");
                continue;
            }
            const std::string name = to_lower(trim(line.substr(1, close - 1)));
            close_event();
            close_car();
            if (name == "events") block = Block::List;
            else if (name == "garage") block = Block::Garage;
            else if (name == "garage_page") {
                block = Block::GaragePage;
                if (!out.garage_page) out.garage_page.emplace();
            }
            else if (name == "kind") {
                block = Block::Kind;
                out.kinds.push_back({});
            } else if (name == "chapters_page") {
                block = Block::ChaptersPage;
                if (!out.chapters_page) out.chapters_page.emplace();
            } else if (name == "chapter_page") {
                block = Block::ChapterPage;
                if (!out.chapter_page) out.chapter_page.emplace();
            } else if (name == "event_page") {
                block = Block::EventPage;
                if (!out.event_page) out.event_page.emplace();
            } else if (name == "intro_page") {
                block = Block::IntroPage;
                if (!out.intro_page) out.intro_page.emplace();
            } else if (name == "setup_page") {
                block = Block::SetupPage;
                if (!out.setup_page) out.setup_page.emplace();
            } else if (name == "options_page") {
                block = Block::OptionsPage;
                if (!out.options_page) out.options_page.emplace();
            } else if (name == "results_page") {
                block = Block::ResultsPage;
                if (!out.results_page) out.results_page.emplace();
            } else if (name == "special_page") {
                block = Block::SpecialPage;
                if (!out.special_page) out.special_page.emplace();
            } else if (name == "outcome_page") {
                block = Block::OutcomePage;
                if (!out.outcome_page) out.outcome_page.emplace();
            } else if (name == "race_hud") {
                block = Block::RaceHud;
                if (!out.race_hud) out.race_hud.emplace();
            } else if (name == "car_cpf")
                block = Block::CarCpf;
            else if (name == "kudos") {
                block = Block::Kudos;
                if (!out.kudos) out.kudos.emplace();
            }
            else if (name == "home") {
                block = Block::Home;
                if (!out.home) out.home.emplace();
            } else if (name == "home_item") {
                block = Block::HomeItem;
                if (!out.home) out.home.emplace();
                out.home->items.push_back({});
            }
            else if (name == "car") {
                block = Block::Car;
                car = PendingCar{};
                car->line = n;
            }
            else if (name == "chapter") {
                block = Block::Chapter, chapter_events = 0;
                out.chapters.push_back({});
            } else if (name == "event") {
                block = Block::Event;
                event = Pending{};
                event->line = n;
            } else {
                block = Block::Other;
                warn(n, "[" + name + "] is not read");
            }
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        const std::string key = to_lower(trim(line.substr(0, eq))), v = value_text(line.substr(eq + 1));
        switch (block) {
        case Block::List:
            if (key == "title") out.title = v;
            else if (key == "title_menu") {
                const std::string b = to_lower(v);
                if (b == "yes" || b == "1" || b == "true") out.title_menu = true;
                else if (b == "no" || b == "0" || b == "false") out.title_menu = false;
                else warn(n, "title_menu = " + v + ": yes or no");
            } else if (key == "front_picture") out.front_picture = v;
            else if (key == "front_music") out.front_music = v;
            else if (key == "menu_music") out.menu_music = v;
            else if (key == "front_text") out.front_text = v;
            else if (key == "front_font") out.front_font = v;
            else if (key == "front_text_blink") {
                float on = 0, off = 0, lead = 0;
                const int got = std::sscanf(v.c_str(), "%f , %f , %f", &on, &off, &lead);
                if (got < 2 || on <= 0 || off <= 0 || on > 60 || off > 60 || lead < 0 || lead > 60)
                    warn(n, "front_text_blink = " + v + ": seconds shown, seconds hidden[, seconds into the cycle]");
                else out.front_text_on = on, out.front_text_off = off, out.front_text_lead = lead;
            } else if (key == "front_text_after") {
                char* end = nullptr;
                const float f = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || f < 0 || f > 60) warn(n, "front_text_after = " + v + ": seconds");
                else out.front_text_after = f;
            } else if (key == "front_text_grey") {
                char* end = nullptr;
                const float f = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || f < 0 || f > 1) warn(n, "front_text_grey = " + v + ": 0 .. 1");
                else out.front_text_grey = f;
            } else if (key == "front_text_shadow") {
                float x = 0, y = 0, a = 0;
                if (std::sscanf(v.c_str(), "%f , %f , %f", &x, &y, &a) != 3 || std::fabs(x) > 64 || std::fabs(y) > 64 || a < 0 || a > 1)
                    warn(n, "front_text_shadow = " + v + ": pixels right, pixels down, opacity (0 .. 1)");
                else out.front_text_shadow_x = x, out.front_text_shadow_y = y, out.front_text_shadow_a = a;
            } else if (key == "front_text_y") {
                const std::optional<int> y = number(v);
                if (!y || *y < 0 || *y > 480) warn(n, "front_text_y = " + v + ": 0 .. 480");
                else out.front_text_y = *y;
            }
            else warn(n, key + " is not read");
            break;
        case Block::Home: {
            ModEventList::Home& h = *out.home;
            const auto whole = [&](int& to, int lo, int hi) {
                const std::optional<int> k = number(v);
                if (!k || *k < lo || *k > hi) warn(n, key + " = " + v + ": " + std::to_string(lo) + " .. " + std::to_string(hi));
                else to = *k;
            };
            // A colour read in 0 .. 255, kept in 0 .. 1.
            const auto rgb = [](ModEventList::HomeLayer& c) {
                for (float* f : {&c.r, &c.g, &c.b}) {
                    if (*f < 0 || *f > 255) return false;
                    *f /= 255;
                }
                return true;
            };
            const auto sizes = [](const ModEventList::HomeLayer& c) {
                return c.w_lo <= c.w_hi && c.h_lo <= c.h_hi && std::abs(c.w_lo) <= 640 && std::abs(c.w_hi) <= 640 &&
                       std::abs(c.h_lo) <= 480 && std::abs(c.h_hi) <= 480;
            };
            const auto fraction = [&](float& to, float lo, float hi) {
                char* end = nullptr;
                const float f = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || f < lo || f > hi) warn(n, key + " = " + v + ": a number");
                else to = f;
            };
            if (key == "picture") h.picture = v;
            else if (key == "title") h.title = v;
            else if (key == "item_font") h.item_font = v;
            else if (key == "help_font") h.help_font = v;
            else if (key == "car_badges") h.car_badges = v;
            else if (key == "kudos_mark") h.kudos_mark = v;
            else if (key == "kudos_font") h.kudos_font = v;
            else if (key == "kudos_x") whole(h.kudos_x, -640, 1280);
            else if (key == "kudos_y") whole(h.kudos_y, -480, 960);
            else if (key == "loading") h.loading = v;
            else if (key == "loading_right") whole(h.loading_right, -640, 1280);
            else if (key == "loading_y") whole(h.loading_y, -480, 960);
            else if (key == "kudos_scale") fraction(h.kudos_scale, 0.05f, 20);
            else if (key == "dim") fraction(h.dim, 0, 1);
            else if (key == "item_scale") fraction(h.item_scale, 0.1f, 8);
            else if (key == "item_color") {
                ModEventList::HomeLayer c;
                if (std::sscanf(v.c_str(), "%f , %f , %f", &c.r, &c.g, &c.b) != 3 || !rgb(c))
                    warn(n, "item_color = " + v + ": red, green, blue (0 .. 255)");
                else h.item_color = c;
            } else if (key == "item_shadow") {
                float x = 0, y = 0, a = 0;
                if (std::sscanf(v.c_str(), "%f , %f , %f", &x, &y, &a) != 3 || std::fabs(x) > 64 || std::fabs(y) > 64 || a < 0 || a > 1)
                    warn(n, "item_shadow = " + v + ": pixels right, pixels down, opacity (0 .. 1)");
                else h.shadow_x = x, h.shadow_y = y, h.shadow_a = a;
            } else if (key == "help_shadow") {
                float x = 0, y = 0, a = 0;
                if (std::sscanf(v.c_str(), "%f , %f , %f", &x, &y, &a) != 3 || std::fabs(x) > 64 || std::fabs(y) > 64 || a < 0 || a > 1)
                    warn(n, "help_shadow = " + v + ": pixels right, pixels down, opacity (0 .. 1)");
                else h.help_shadow_x = x, h.help_shadow_y = y, h.help_shadow_a = a;
            } else if (key == "help_delay") fraction(h.help_delay, 0, 10);
            else if (key == "help_fade") fraction(h.help_fade, 0, 10);
            else if (key == "cursor_rate") fraction(h.cursor_rate, 1, 240);
            else if (key == "cursor_stretch") {
                ModEventList::HomeLayer s;
                if (std::sscanf(v.c_str(), "%d , %d , %d , %d", &s.w_lo, &s.w_hi, &s.h_lo, &s.h_hi) != 4 || !sizes(s))
                    warn(n, "cursor_stretch = " + v + ": least and most wider, least and most taller (pixels)");
                else h.stretch = s;
            } else if (key == "cursor_backing") {
                ModEventList::HomeLayer c;
                if (std::sscanf(v.c_str(), "%f , %f , %f , %f", &c.r, &c.g, &c.b, &c.a) != 4 || !rgb(c) || c.a < 0 || c.a > 1)
                    warn(n, "cursor_backing = " + v + ": red, green, blue (0 .. 255), opacity (0 .. 1)");
                else h.backing = c;
            } else if (key == "cursor_layer") {
                ModEventList::HomeLayer c;
                const bool item = to_lower(v).rfind("item", 0) == 0;
                const int got = item ? std::sscanf(v.c_str() + 4, " , %f , %d , %d , %d , %d", &c.a, &c.w_lo, &c.w_hi, &c.h_lo, &c.h_hi)
                                     : std::sscanf(v.c_str(), "%f , %f , %f , %f , %d , %d , %d , %d", &c.r, &c.g, &c.b, &c.a, &c.w_lo, &c.w_hi, &c.h_lo, &c.h_hi);
                c.item_color = item;
                if (got != (item ? 5 : 8) || (!item && !rgb(c)) || c.a < 0 || c.a > 1 || !sizes(c) || h.layers.size() >= 16)
                    warn(n, "cursor_layer = " + v + ": red, green, blue (0 .. 255) or item, opacity (0 .. 1), least and most wider, "
                            "least and most taller (pixels); 16 at most");
                else h.layers.push_back(c);
            }
            else if (key == "item_x") whole(h.item_x, -640, 1280);
            else if (key == "item_y") whole(h.item_y, -480, 960);
            else if (key == "item_step") whole(h.item_step, 1, 480);
            else if (key == "help_x") whole(h.help_x, -640, 1280);
            else if (key == "help_y") whole(h.help_y, -480, 960);
            else if (key == "help_width") whole(h.help_width, 10, 1280);
            else warn(n, key + " is not read");
            break;
        }
        case Block::HomeItem: {
            ModEventList::HomeItem& it = out.home->items.back();
            if (key == "label") it.label = v;
            else if (key == "opens") {
                const std::string o = to_lower(v);
                if (o == "events" || o == "garage" || o == "options" || o == "back") it.opens = o;
                else warn(n, "opens = " + v + ": events, garage, options or back");
            } else if (key == "help_title") it.help_title = v;
            else if (key == "help") it.help = v;
            else warn(n, key + " is not read");
            break;
        }
        case Block::Garage:
            if (key == "slots") {
                const std::optional<int> k = number(v);
                if (!k || *k < 1 || *k > 99) warn(n, "slots = " + v + ": 1 .. 99");
                else out.garage_slots = *k;
            } else
                warn(n, key + " is not read");
            break;
        case Block::GaragePage: {
            ModEventList::GaragePage& g = *out.garage_page;
            const auto whole = [&](int& to, int lo, int hi) {
                const std::optional<int> k = number(v);
                if (!k || *k < lo || *k > hi) warn(n, key + " = " + v + ": " + std::to_string(lo) + " .. " + std::to_string(hi));
                else to = *k;
            };
            const auto fraction = [&](float& to, float lo, float hi) {
                char* end = nullptr;
                const float f = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || f < lo || f > hi) warn(n, key + " = " + v + ": a number");
                else to = f;
            };
            static const std::map<std::string, std::string ModEventList::GaragePage::*> texts{
                {"title", &ModEventList::GaragePage::title}, {"slots_title", &ModEventList::GaragePage::slots_title},
                {"empty", &ModEventList::GaragePage::empty}, {"back", &ModEventList::GaragePage::back},
                {"help_car_title", &ModEventList::GaragePage::help_car_title}, {"help_car", &ModEventList::GaragePage::help_car},
                {"help_empty_title", &ModEventList::GaragePage::help_empty_title}, {"help_empty", &ModEventList::GaragePage::help_empty},
                {"help_back_title", &ModEventList::GaragePage::help_back_title}, {"help_back", &ModEventList::GaragePage::help_back}};
            static const std::map<std::string, std::pair<int ModEventList::GaragePage::*, std::array<int, 2>>> numbers{
                {"slots_x", {&ModEventList::GaragePage::slots_x, {-640, 1280}}}, {"slots_y", {&ModEventList::GaragePage::slots_y, {-480, 960}}},
                {"slots_width", {&ModEventList::GaragePage::slots_width, {10, 1280}}}, {"slot_step", {&ModEventList::GaragePage::slot_step, {4, 480}}},
                {"label_x", {&ModEventList::GaragePage::label_x, {-640, 1280}}}, {"label_dy", {&ModEventList::GaragePage::label_dy, {-240, 240}}},
                {"back_y", {&ModEventList::GaragePage::back_y, {-480, 960}}}, {"badge_width", {&ModEventList::GaragePage::badge_width, {1, 640}}},
                {"badge_height", {&ModEventList::GaragePage::badge_height, {1, 480}}}, {"car_x", {&ModEventList::GaragePage::car_x, {-640, 1280}}},
                {"car_y", {&ModEventList::GaragePage::car_y, {-480, 960}}}, {"car_width", {&ModEventList::GaragePage::car_width, {10, 1280}}},
                {"car_height", {&ModEventList::GaragePage::car_height, {10, 960}}}};
            static const std::map<std::string, std::pair<float ModEventList::GaragePage::*, std::array<float, 2>>> fractions{
                {"car_yaw", {&ModEventList::GaragePage::car_yaw, {-360, 360}}}, {"car_distance", {&ModEventList::GaragePage::car_distance, {1, 50}}},
                {"car_eye", {&ModEventList::GaragePage::car_eye, {-10, 20}}}, {"car_fov", {&ModEventList::GaragePage::car_fov, {5, 120}}},
                {"car_spin", {&ModEventList::GaragePage::car_spin, {-360, 360}}}, {"car_swing", {&ModEventList::GaragePage::car_swing, {0, 10}}},
                {"car_swing_yaw", {&ModEventList::GaragePage::car_swing_yaw, {-360, 360}}},
                {"car_swing_near", {&ModEventList::GaragePage::car_swing_near, {0.1f, 4}}}};
            if (const auto t = texts.find(key); t != texts.end()) g.*(t->second) = v;
            else if (const auto i = numbers.find(key); i != numbers.end()) whole(g.*(i->second.first), i->second.second[0], i->second.second[1]);
            else if (const auto f = fractions.find(key); f != fractions.end()) fraction(g.*(f->second.first), f->second.second[0], f->second.second[1]);
            else warn(n, key + " is not read");
            break;
        }
        case Block::Car: {
            PendingCar& p = *car;
            const auto bad = [&](const std::string& why) {
                if (p.why.empty()) p.why = why;
            };
            if (key == "car") {
                p.c.label = to_lower(v);
                if (!valid_label(p.c.label)) bad("the car " + v + " is not a label");
            } else if (key == "paint") {
                const std::optional<int> k = number(v);
                if (!k || *k < 0) bad("paint = " + v + ": a number from 0");
                else p.c.paint = *k;
            } else if (key == "course") {
                p.c.course = to_lower(v);
                if (!valid_label(p.c.course)) bad("the course " + v + " is not a label");
            } else if (key == "time") {
                if (const std::optional<long long> ms = parse_lap_time(v)) p.c.target_ms = *ms;
                else bad("time = " + v + ": m:ss.xx or seconds");
            } else if (key == "open")
                p.c.open = to_lower(v) == "start" ? std::string() : v;
            else
                warn(n, key + " is not read");
            break;
        }
        case Block::Chapter:
            if (key == "name") out.chapters.back().name = v;
            else if (key == "id") out.chapters.back().id = v;
            else if (key == "rank") out.chapters.back().rank = v;
            else if (key == "step") {
                const std::optional<int> k = number(v);
                if (!k || *k < 0 || *k > 99) warn(n, "step = " + v + ": 0 .. 99");
                else out.chapters.back().step = *k;
            }
            else if (key == "label") out.chapters.back().label = v;
            break;
        case Block::Kind: {
            ModEventList::Kind& k = out.kinds.back();
            if (key == "id") k.id = to_lower(v);
            else if (key == "icon") k.icon = v;
            else if (key == "logo") k.logo = v;
            else warn(n, key + " is not read");
            break;
        }
        case Block::EventPage: {
            ModEventList::EventPage& g = *out.event_page;
            using P = ModEventList::EventPage;
            static const std::map<std::string, std::string P::*> texts{
                {"title", &P::title}, {"change_car", &P::change_car}, {"practice", &P::practice}, {"go", &P::go},
                {"help_change_car", &P::help_change_car}, {"help_practice", &P::help_practice}, {"goal_win", &P::goal_win},
                {"goal_series", &P::goal_series}, {"goal_lap", &P::goal_lap}, {"goal_average", &P::goal_average},
                {"goal_time", &P::goal_time}, {"goal_points", &P::goal_points}, {"goal_overtake", &P::goal_overtake},
                {"retry_warning", &P::retry_warning}, {"route_pictures", &P::route_pictures}};
            static const std::map<std::string, int P::*> numbers{
                {"route_x", &P::route_x}, {"route_y", &P::route_y}, {"route_width", &P::route_width}, {"route_height", &P::route_height},
                {"car_x", &P::car_x}, {"car_y", &P::car_y}, {"car_width", &P::car_width}, {"car_height", &P::car_height},
                {"name_x", &P::name_x}, {"name_y", &P::name_y}, {"logo_x", &P::logo_x}, {"logo_y", &P::logo_y},
                {"text_x", &P::text_x}, {"text_y", &P::text_y}, {"text_width", &P::text_width}, {"items_x", &P::items_x},
                {"items_y", &P::items_y}, {"item_step", &P::item_step}, {"badge_width", &P::badge_width}, {"badge_height", &P::badge_height}};
            static const std::map<std::string, std::pair<float P::*, std::array<float, 2>>> fractions{
                {"car_yaw", {&P::car_yaw, {-360, 360}}}, {"car_distance", {&P::car_distance, {1, 50}}},
                {"car_eye", {&P::car_eye, {-10, 20}}}, {"car_fov", {&P::car_fov, {5, 120}}}, {"backdrop_dim", {&P::backdrop_dim, {0, 1}}}};
            if (const auto t = texts.find(key); t != texts.end()) g.*(t->second) = v;
            else if (const auto i = numbers.find(key); i != numbers.end()) {
                const std::optional<int> k = number(v);
                if (!k || *k < -1280 || *k > 1280) warn(n, key + " = " + v + ": a number of pixels");
                else g.*(i->second) = *k;
            } else if (const auto f = fractions.find(key); f != fractions.end()) {
                char* end = nullptr;
                const float x = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || x < f->second.second[0] || x > f->second.second[1]) warn(n, key + " = " + v + ": a number");
                else g.*(f->second.first) = x;
            } else warn(n, key + " is not read");
            break;
        }
        case Block::IntroPage: {
            ModEventList::IntroPage& g = *out.intro_page;
            using P = ModEventList::IntroPage;
            static const std::map<std::string, std::string P::*> texts{
                {"title", &P::title}, {"start", &P::start}, {"laps", &P::laps}, {"weather", &P::weather}, {"weather_value", &P::weather_value}, {"unlimited", &P::unlimited},
                {"round_of", &P::round_of}, {"final_round", &P::final_round}, {"start_round", &P::start_round}};
            static const std::map<std::string, int P::*> numbers{
                {"logo_x", &P::logo_x}, {"logo_y", &P::logo_y}, {"title_x", &P::title_x}, {"title_y", &P::title_y},
                {"area_x", &P::area_x}, {"area_y", &P::area_y}, {"area_step", &P::area_step}, {"laps_x", &P::laps_x},
                {"laps_y", &P::laps_y}, {"weather_x", &P::weather_x}, {"weather_y", &P::weather_y}, {"start_x", &P::start_x},
                {"start_y", &P::start_y}};
            if (const auto t = texts.find(key); t != texts.end()) g.*(t->second) = v;
            else if (const auto i = numbers.find(key); i != numbers.end()) {
                const std::optional<int> k = number(v);
                if (!k || *k < -1280 || *k > 1280) warn(n, key + " = " + v + ": a number of pixels");
                else g.*(i->second) = *k;
            } else warn(n, key + " is not read");
            break;
        }
        case Block::ChaptersPage:
        case Block::ChapterPage: {
            const auto whole = [&](int& to) {
                const std::optional<int> k = number(v);
                if (!k || *k < -1280 || *k > 1280) warn(n, key + " = " + v + ": a number of pixels");
                else to = *k;
            };
            if (block == Block::ChaptersPage) {
                ModEventList::ChaptersPage& g = *out.chapters_page;
                static const std::map<std::string, std::string ModEventList::ChaptersPage::*> texts{
                    {"title", &ModEventList::ChaptersPage::title}, {"mark", &ModEventList::ChaptersPage::mark},
                    {"help_title", &ModEventList::ChaptersPage::help_title}, {"help", &ModEventList::ChaptersPage::help},
                    {"help_locked", &ModEventList::ChaptersPage::help_locked}, {"welcome", &ModEventList::ChaptersPage::welcome}};
                static const std::map<std::string, int ModEventList::ChaptersPage::*> numbers{
                    {"x", &ModEventList::ChaptersPage::x}, {"y", &ModEventList::ChaptersPage::y}, {"step", &ModEventList::ChaptersPage::step},
                    {"rank_dx", &ModEventList::ChaptersPage::rank_dx}, {"rank_dy", &ModEventList::ChaptersPage::rank_dy},
                    {"mark_x", &ModEventList::ChaptersPage::mark_x}, {"mark_y", &ModEventList::ChaptersPage::mark_y},
                    {"welcome_y", &ModEventList::ChaptersPage::welcome_y}, {"welcome_step", &ModEventList::ChaptersPage::welcome_step}};
                if (const auto t = texts.find(key); t != texts.end()) g.*(t->second) = v;
                else if (const auto i = numbers.find(key); i != numbers.end()) whole(g.*(i->second));
                else if (key == "welcome_time") {
                    char* end = nullptr;
                    const float f = std::strtof(v.c_str(), &end);
                    if (end == v.c_str() || f < 0 || f > 60) warn(n, key + " = " + v + ": seconds, 0 .. 60");
                    else g.welcome_time = f;
                } else warn(n, key + " is not read");
            } else {
                ModEventList::ChapterPage& g = *out.chapter_page;
                static const std::map<std::string, std::string ModEventList::ChapterPage::*> texts{
                    {"title", &ModEventList::ChapterPage::title}, {"done_mark", &ModEventList::ChapterPage::done_mark},
                    {"not_raced", &ModEventList::ChapterPage::not_raced}, {"won", &ModEventList::ChapterPage::won},
                    {"note_open", &ModEventList::ChapterPage::note_open}, {"note_won", &ModEventList::ChapterPage::note_won},
                    {"locked", &ModEventList::ChapterPage::locked}};
                static const std::map<std::string, int ModEventList::ChapterPage::*> numbers{
                    {"box_x", &ModEventList::ChapterPage::box_x}, {"box_y", &ModEventList::ChapterPage::box_y},
                    {"box_width", &ModEventList::ChapterPage::box_width}, {"box_height", &ModEventList::ChapterPage::box_height},
                    {"label_x", &ModEventList::ChapterPage::label_x}, {"label_y", &ModEventList::ChapterPage::label_y},
                    {"note_x", &ModEventList::ChapterPage::note_x}, {"note_y", &ModEventList::ChapterPage::note_y},
                    {"icons_x", &ModEventList::ChapterPage::icons_x}, {"icons_y", &ModEventList::ChapterPage::icons_y},
                    {"icon_step", &ModEventList::ChapterPage::icon_step}, {"icon_size", &ModEventList::ChapterPage::icon_size}};
                if (const auto t = texts.find(key); t != texts.end()) g.*(t->second) = v;
                else if (const auto i = numbers.find(key); i != numbers.end()) whole(g.*(i->second));
                else warn(n, key + " is not read");
            }
            break;
        }
        case Block::Event: {
            Pending& p = *event;
            ModEvent& e = p.e;
            const auto bad = [&](const std::string& why) {
                if (!p.bad) p.bad = true, p.why = why;
            };
            if (key == "id") e.id = v;
            else if (key == "name") e.name = v;
            else if (key == "kind") e.kind = to_lower(v);
            else if (key == "where") e.where = v;
            else if (key == "area") e.area = v;
            else if (key == "backdrop") e.backdrop = v;
            else if (key == "utc") {
                char* end = nullptr;
                const float h = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || h < -14 || h > 14) warn(n, "utc = " + v + ": hours from UTC, -14 .. 14");
                else e.utc = h;
            }
            else if (key == "course") {
                e.course = to_lower(v);
                if (!valid_label(e.course)) bad("the course " + v + " is not a label (lower-case letters, digits, _)");
            } else if (key == "laps") {
                const std::optional<int> laps = number(v);
                if (!laps || *laps < 1 || *laps > 99) bad("laps = " + v + ": 1 .. 99");
                else e.laps = *laps;
            } else if (key == "goal") {
                const std::string g = to_lower(v);
                if (g == "win") e.goal = ModEvent::Goal::Win;
                else if (g == "lap") e.goal = ModEvent::Goal::Lap;
                else if (g == "average") e.goal = ModEvent::Goal::Average;
                else if (g == "time") e.goal = ModEvent::Goal::Time;
                else if (g == "points") e.goal = ModEvent::Goal::Points;
                else if (g == "overtake") e.goal = ModEvent::Goal::Overtake;
                else bad("the goal " + v + " is not one the game runs (win, lap, average, time, points, overtake)");
            } else if (key == "traffic" || key == "traffic_corner") {
                char* end = nullptr;
                const float x = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || !std::isfinite(x) || x <= 0 || (key == "traffic" ? x > 400 : x > 1)) bad(key + " = " + v + (key == "traffic" ? ": km/h, 1 .. 400" : ": 0 .. 1"));
                else (key == "traffic" ? e.traffic_kmh : e.traffic_corner) = x;
            } else if (key == "cars" || key == "max_cars") {
                const std::optional<int> k = number(v);
                if (!k || *k < 1 || *k > 999) bad(key + " = " + v + ": a number from 1");
                else (key == "cars" ? e.cars : e.max_cars) = *k;
            } else if (key == "points") {
                const std::optional<int> k = number(v);
                if (!k || *k < 1) bad("points = " + v + ": a number from 1");
                else e.points = *k;
            } else if (key == "race") {
                const std::vector<std::string_view> parts = gt3r::split(v, ',');
                ModEventRace r;
                r.course = to_lower(trim(parts.empty() ? std::string_view() : parts[0]));
                r.laps = 0;
                if (!valid_label(r.course)) bad("race = " + v + ": the course is not a label");
                else if (parts.size() > 2) bad("race = " + v + ": a course and its laps");
                else if (parts.size() == 2) {
                    const std::optional<int> laps = number(std::string(trim(parts[1])));
                    if (!laps || *laps < 1 || *laps > 99) bad("race = " + v + ": laps 1 .. 99");
                    else r.laps = *laps;
                }
                e.more.push_back(std::move(r));
            } else if (key == "time") {
                if (const std::optional<long long> ms = parse_lap_time(v)) e.time_ms = *ms;
                else bad("time = " + v + ": m:ss.xx or seconds");
            } else if (key == "base_time") {
                if (const std::optional<long long> ms = parse_lap_time(v)) e.base_ms = *ms;
                else bad("base_time = " + v + ": m:ss.xx or seconds");
            } else if (key == "kudos") {
                char* end = nullptr;
                const float k = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || k < 0) bad("kudos = " + v + ": a number, 0 or more");
                else e.kudos = k;
            } else if (key == "special") {
                char* end = nullptr;
                const float k = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || !(k > 0)) bad("special = " + v + ": the Kudos to win, above 0");
                else e.special = k;
            } else if (key == "special_reward") {
                e.special_reward = v;
            } else if (key == "special_car") {
                e.special_car = to_lower(v);
            } else if (key == "special_hours") {
                int a = -1, b = -1;
                if (std::sscanf(v.c_str(), "%d-%d", &a, &b) != 2 || a < 0 || a > 2400 || b < 0 || b > 2400 || a % 100 > 59 || b % 100 > 59)
                    bad("special_hours = " + v + ": hhmm-hhmm");
                else e.special_from = a, e.special_to = b;
            } else if (key == "opponents") {
                e.opponents.clear();
                for (std::string_view item : gt3r::split(v, ',')) {
                    const std::string t(trim(item));
                    if (t.empty()) continue;
                    ModEventCar c;
                    const size_t colon = t.find(':');
                    c.label = to_lower(trim(std::string_view(t).substr(0, colon)));
                    if (colon != std::string::npos) {
                        const std::optional<int> paint = number(std::string(trim(std::string_view(t).substr(colon + 1))));
                        if (!paint || *paint < 0) bad("the opponent " + t + ": a paint is a number from 0");
                        else c.paint = *paint;
                    }
                    if (!valid_label(c.label)) bad("the opponent " + t + " is not a car label");
                    e.opponents.push_back(std::move(c));
                }
            } else if (key == "place") {
                const std::string p2 = to_lower(v);
                if (p2 == "last") e.place = -1;
                else if (p2 == "pole" || p2 == "first") e.place = 0;
                else if (const std::optional<int> k = number(p2); k && *k >= 1) e.place = *k - 1;
                else bad("place = " + v + ": pole, last or 1 ..");
            } else
                warn(n, key + " is not read");
            break;
        }
        case Block::None:
        case Block::SetupPage: {
            ModEventList::SetupPage& g = *out.setup_page;
            using P = ModEventList::SetupPage;
            static const std::map<std::string, std::string P::*> texts{
                {"title", &P::title}, {"allowed", &P::allowed}, {"par", &P::par}, {"target", &P::target}, {"unit", &P::unit}, {"go", &P::go},
                {"joker", &P::joker}, {"play_joker", &P::play_joker}, {"joker_played", &P::joker_played}, {"head_start", &P::head_start}, {"unit_one", &P::unit_one}, {"target_cars", &P::target_cars}, {"cars_unit", &P::cars_unit}, {"target_place", &P::target_place}, {"place_suffixes", &P::place_suffixes}, {"target_points", &P::target_points}, {"points_unit", &P::points_unit}, {"watch", &P::watch}, {"vs", &P::vs}, {"cpf_box", &P::cpf_box}, {"less", &P::less}, {"more", &P::more},
                {"digits", &P::digits}, {"joker_picture", &P::joker_picture}};
            static const std::map<std::string, int P::*> numbers{
                {"logo_x", &P::logo_x}, {"logo_y", &P::logo_y}, {"title_x", &P::title_x}, {"title_y", &P::title_y}, {"badge_x", &P::badge_x},
                {"badge_y", &P::badge_y}, {"cpf_x", &P::cpf_x}, {"cpf_y", &P::cpf_y}, {"vs_x", &P::vs_x}, {"vs_y", &P::vs_y},
                {"car_x", &P::car_x}, {"car_y", &P::car_y}, {"car_width", &P::car_width}, {"car_height", &P::car_height},
                {"watch_x", &P::watch_x}, {"watch_y", &P::watch_y}, {"watch_width", &P::watch_width}, {"watch_height", &P::watch_height},
                {"watch_cx", &P::watch_cx}, {"allowed_y", &P::allowed_y}, {"par_y", &P::par_y}, {"centre_x", &P::centre_x},
                {"target_y", &P::target_y}, {"digits_y", &P::digits_y}, {"unit_y", &P::unit_y}, {"less_x", &P::less_x}, {"less_y", &P::less_y},
                {"more_x", &P::more_x}, {"more_y", &P::more_y}, {"joker_x", &P::joker_x}, {"joker_y", &P::joker_y}, {"go_x", &P::go_x},
                {"go_y", &P::go_y}, {"jokers_x", &P::jokers_x}, {"jokers_y", &P::jokers_y}, {"jokers_step", &P::jokers_step}, {"head_most", &P::head_most}};
            static const std::map<std::string, std::pair<float P::*, std::array<float, 2>>> fractions{
                {"par_per_cpf", {&P::par_per_cpf, {0, 1}}}, {"place_suffix_y", {&P::place_suffix_y, {-1280, 1280}}}, {"opp_cpf_x", {&P::opp_cpf_x, {-1280, 1280}}},
                {"opp_step_x", {&P::opp_step_x, {-200, 200}}}, {"opp_y", {&P::opp_y, {-1280, 1280}}}, {"opp_step_y", {&P::opp_step_y, {0, 200}}},
                {"opp_lift", {&P::opp_lift, {-200, 200}}}, {"opp_badge_height", {&P::opp_badge_height, {1, 200}}}, {"opp_gap", {&P::opp_gap, {-200, 200}}},
                {"opp_cpf_scale", {&P::opp_cpf_scale, {0.05f, 5}}}, {"step", {&P::step, {0.01f, 60}}}, {"digits_scale", {&P::digits_scale, {0.05f, 20}}},
                {"car_yaw", {&P::car_yaw, {-360, 360}}}, {"watch_grey", {&P::watch_grey, {0, 1}}}, {"unit_scale", {&P::unit_scale, {0, 20}}},
                {"target_r", {&P::target_r, {0, 1}}}, {"target_g", {&P::target_g, {0, 1}}}, {"target_b", {&P::target_b, {0, 1}}},
                {"joker_dim", {&P::joker_dim, {0, 1}}}};
            if (const auto t = texts.find(key); t != texts.end()) g.*(t->second) = v;
            else if (const auto i = numbers.find(key); i != numbers.end()) {
                const std::optional<int> k = number(v);
                if (!k || *k < -1280 || *k > 1280) warn(n, key + " = " + v + ": a number of pixels");
                else g.*(i->second) = *k;
            } else if (const auto f = fractions.find(key); f != fractions.end()) {
                char* end = nullptr;
                const float x = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || x < f->second.second[0] || x > f->second.second[1]) warn(n, key + " = " + v + ": a number");
                else g.*(f->second.first) = x;
            } else warn(n, key + " is not read");
            break;
        }
        case Block::CarCpf: {
            char* end = nullptr;
            const float c = std::strtof(v.c_str(), &end);
            if (end == v.c_str() || c < 0.1f || c > 100) warn(n, key + " = " + v + ": a CPF, 0.1 .. 100");
            else out.car_cpf[key] = c;
            break;
        }
        case Block::OptionsPage: {
            ModEventList::OptionsPage& g = *out.options_page;
            using P = ModEventList::OptionsPage;
            static const std::map<std::string, std::string P::*> texts{
                {"title", &P::title}, {"picture", &P::picture}, {"scenery", &P::scenery}, {"scenery_lists", &P::scenery_lists},
                {"scenery_all", &P::scenery_all}, {"hud", &P::hud}, {"hud_gt4", &P::hud_gt4}, {"hud_own", &P::hud_own}, {"hud_gt4_grey", &P::hud_gt4_grey}, {"back", &P::back},
                {"help_title", &P::help_title}, {"help_scenery", &P::help_scenery}, {"help_hud", &P::help_hud}, {"help_back", &P::help_back}};
            static const std::map<std::string, int P::*> numbers{
                {"table_x", &P::table_x}, {"table_y", &P::table_y}, {"table_width", &P::table_width}, {"row_height", &P::row_height},
                {"text_x", &P::text_x}, {"help_x", &P::help_x}, {"help_y", &P::help_y}, {"help_width", &P::help_width}};
            if (const auto t = texts.find(key); t != texts.end()) g.*(t->second) = v;
            else if (const auto i = numbers.find(key); i != numbers.end()) {
                const std::optional<int> k = number(v);
                if (!k || *k < -1280 || *k > 1280) warn(n, key + " = " + v + ": a number of pixels");
                else g.*(i->second) = *k;
            } else if (key == "dim") {
                char* end = nullptr;
                const float d = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || d < 0 || d > 1) warn(n, "dim = " + v + ": 0 .. 1");
                else g.dim = d;
            } else if (key == "text_y") {
                char* end = nullptr;
                const float d = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || d > 100) warn(n, "text_y = " + v + ": page pixels, below 100");
                else g.text_y = d;
            } else if (key == "row_scale") {
                char* end = nullptr;
                const float d = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || d < 0.1f || d > 4) warn(n, "row_scale = " + v + ": 0.1 .. 4");
                else g.row_scale = d;
            } else warn(n, key + " is not read");
            break;
        }
        case Block::ResultsPage: {
            ModEventList::ResultsPage& g = *out.results_page;
            using P = ModEventList::ResultsPage;
            static const std::map<std::string, std::string P::*> texts{
                {"title", &P::title}, {"previous", &P::previous}, {"skill", &P::skill}, {"style", &P::style}, {"penalty", &P::penalty},
                {"lost", &P::lost}, {"total", &P::total}, {"next", &P::next}, {"joker_gained", &P::joker_gained},
                {"jokers_gained", &P::jokers_gained}, {"chapter_won", &P::chapter_won}, {"chapter_next", &P::chapter_next},
                {"chapter_last", &P::chapter_last}};
            static const std::map<std::string, int P::*> numbers{{"count_x", &P::count_x}, {"count_y", &P::count_y}, {"next_x", &P::next_x},
                                                                 {"next_y", &P::next_y}, {"word_gap", &P::word_gap}};
            static const std::map<std::string, float P::*> fractions{{"rate", &P::rate}, {"most", &P::most}, {"figure_scale", &P::figure_scale},
                                                                     {"mark_scale", &P::mark_scale}};
            if (const auto t = texts.find(key); t != texts.end()) g.*(t->second) = v;
            else if (const auto i = numbers.find(key); i != numbers.end()) {
                const std::optional<int> k = number(v);
                if (!k || *k < -1280 || *k > 1280) warn(n, key + " = " + v + ": a number of pixels");
                else g.*(i->second) = *k;
            } else if (const auto f = fractions.find(key); f != fractions.end()) {
                char* end = nullptr;
                const float x = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || x <= 0 || x > 1000) warn(n, key + " = " + v + ": a number above 0");
                else g.*(f->second) = x;
            } else warn(n, key + " is not read");
            break;
        }
        case Block::SpecialPage: {
            ModEventList::SpecialPage& g = *out.special_page;
            using P = ModEventList::SpecialPage;
            static const std::map<std::string, std::string P::*> texts{
                {"title", &P::title}, {"heading", &P::heading}, {"car", &P::car}, {"time", &P::time}, {"none", &P::none}, {"hours", &P::hours},
                {"race", &P::race}, {"target", &P::target}, {"kudos", &P::kudos}, {"gained", &P::gained}, {"not_valid", &P::not_valid},
                {"passed", &P::passed}, {"failed", &P::failed}, {"achieved", &P::achieved}, {"not_achieved", &P::not_achieved},
                {"reward_title", &P::reward_title}, {"new_car", &P::new_car}, {"backdrop", &P::backdrop}, {"reward_backdrop", &P::reward_backdrop}};
            static const std::map<std::string, int P::*> numbers{
                {"heading_x", &P::heading_x}, {"heading_y", &P::heading_y}, {"car_x", &P::car_x}, {"time_x", &P::time_x}, {"words_y", &P::words_y},
                {"values_y", &P::values_y}, {"target_x", &P::target_x}, {"target_y", &P::target_y}, {"result_target_x", &P::result_target_x},
                {"result_gained_x", &P::result_gained_x}, {"result_y", &P::result_y}, {"verdict_x", &P::verdict_x}, {"verdict_y", &P::verdict_y},
                {"stamp_x", &P::stamp_x}, {"stamp_y", &P::stamp_y}, {"reward_text_x", &P::reward_text_x}, {"reward_text_y", &P::reward_text_y},
                {"car_x0", &P::car_x0}, {"car_y0", &P::car_y0}, {"car_width", &P::car_width}, {"car_height", &P::car_height}};
            static const std::map<std::string, float P::*> fractions{{"words_scale", &P::words_scale}, {"values_scale", &P::values_scale},
                                                                     {"stamp_scale", &P::stamp_scale}, {"stamp_angle", &P::stamp_angle},
                                                                     {"car_yaw", &P::car_yaw}};
            if (const auto t = texts.find(key); t != texts.end()) g.*(t->second) = v;
            else if (const auto i = numbers.find(key); i != numbers.end()) {
                const std::optional<int> k = number(v);
                if (!k || *k < -1280 || *k > 1280) warn(n, key + " = " + v + ": a number of pixels");
                else g.*(i->second) = *k;
            } else if (const auto f = fractions.find(key); f != fractions.end()) {
                char* end = nullptr;
                const float x = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || !std::isfinite(x) || x < -360 || x > 360) warn(n, key + " = " + v + ": a number");
                else g.*(f->second) = x;
            } else warn(n, key + " is not read");
            break;
        }
        case Block::RaceHud: {
            ModRaceHud& g = *out.race_hud;
            using P = ModRaceHud;
            static const std::map<std::string, std::string P::*> texts{
                {"dial", &P::dial}, {"font", &P::font}, {"figures_font", &P::figures_font}, {"odometer_font", &P::odometer_font},
                {"count_3", &P::count_3}, {"count_2", &P::count_2}, {"count_1", &P::count_1}, {"count_go", &P::count_go}, {"split_logo", &P::split_logo},
                {"this_lap", &P::this_lap}, {"target", &P::target}, {"fastest", &P::fastest}, {"kudos", &P::kudos}, {"lap", &P::lap}, {"penalty", &P::penalty},
                {"unit", &P::unit}, {"gears", &P::gears}, {"reverse", &P::reverse}, {"neutral", &P::neutral}, {"none", &P::none},
                {"pause_title", &P::pause_title}, {"pause_options", &P::pause_options}, {"pause_reset", &P::pause_reset}, {"pause_quit", &P::pause_quit},
                {"pause_camera", &P::pause_camera}, {"pause_sound", &P::pause_sound}, {"pause_music", &P::pause_music}, {"pause_back", &P::pause_back},
                {"camera_title", &P::camera_title}, {"sound_title", &P::sound_title}, {"music_title", &P::music_title}, {"view", &P::view}, {"views", &P::views},
                {"music_volume", &P::music_volume}, {"effects_volume", &P::effects_volume}, {"muted", &P::muted}, {"sound_stereo", &P::sound_stereo},
                {"sound_mono", &P::sound_mono}, {"song_next", &P::song_next}, {"song_previous", &P::song_previous},
                {"place_suffixes", &P::place_suffixes}, {"fastest_lap", &P::fastest_lap}, {"your_best", &P::your_best}, {"overtaken", &P::overtaken}, {"finish", &P::finish}, {"out_of_time", &P::out_of_time}};
            static const std::map<std::string, float P::*> numbers{
                {"dial_x", &P::dial_x}, {"dial_y", &P::dial_y}, {"pivot_x", &P::pivot_x}, {"pivot_y", &P::pivot_y},
                {"needle_from", &P::needle_from}, {"needle_sweep", &P::needle_sweep}, {"needle_top", &P::needle_top},
                {"needle_length", &P::needle_length}, {"needle_tail", &P::needle_tail}, {"needle_width", &P::needle_width},
                {"red_value", &P::red_value}, {"label_x", &P::label_x}, {"this_lap_y", &P::this_lap_y}, {"lap_time_y", &P::lap_time_y},
                {"right_x", &P::right_x}, {"target_y", &P::target_y}, {"target_value_y", &P::target_value_y}, {"fastest_y", &P::fastest_y}, {"kudos_y", &P::kudos_y}, {"kudos_value_y", &P::kudos_value_y}, {"kudos_flash", &P::kudos_flash},
                {"fastest_value_y", &P::fastest_value_y}, {"lap_x", &P::lap_x}, {"lap_y", &P::lap_y}, {"odometer_x", &P::odometer_x},
                {"odometer_y", &P::odometer_y}, {"odometer_step", &P::odometer_step}, {"gear_x", &P::gear_x}, {"gear_y", &P::gear_y},
                {"speed_right", &P::speed_right}, {"speed_y", &P::speed_y}, {"message_x", &P::message_x}, {"message_y", &P::message_y},
                {"message_step", &P::message_step}, {"message_scale", &P::message_scale}, {"count_x", &P::count_x}, {"count_y", &P::count_y},
                {"count_r", &P::count_r}, {"count_g", &P::count_g}, {"count_b", &P::count_b}, {"shadow", &P::shadow}, {"shadow_alpha", &P::shadow_alpha}, {"pause_title_y", &P::pause_title_y}, {"pause_y", &P::pause_y},
                {"pause_step", &P::pause_step}, {"pause_scale", &P::pause_scale}, {"grey", &P::grey}, {"mile_m", &P::mile_m}, {"speed_k", &P::speed_k},
                {"split_x", &P::split_x}, {"split_y", &P::split_y}, {"split_hold", &P::split_hold}, {"split_blinks", &P::split_blinks},
                {"split_period", &P::split_period}, {"split_on", &P::split_on}, {"split_red_r", &P::split_red_r}, {"split_red_g", &P::split_red_g},
                {"split_red_b", &P::split_red_b}, {"split_blue_r", &P::split_blue_r}, {"split_blue_g", &P::split_blue_g}, {"split_blue_b", &P::split_blue_b},
                {"logo_x", &P::logo_x}, {"logo_y", &P::logo_y}, {"logo_delay", &P::logo_delay}, {"logo_in", &P::logo_in}, {"logo_full", &P::logo_full},
                {"logo_out", &P::logo_out}, {"map", &P::map}, {"map_x", &P::map_x}, {"map_bottom", &P::map_bottom},
                {"map_scale", &P::map_scale}, {"map_line", &P::map_line}, {"map_alpha", &P::map_alpha}, {"map_mark_w", &P::map_mark_w},
                {"map_mark_h", &P::map_mark_h}, {"map_mark_alpha", &P::map_mark_alpha}, {"map_start_r", &P::map_start_r},
                {"map_start_g", &P::map_start_g}, {"map_start_b", &P::map_start_b}, {"map_split_r", &P::map_split_r},
                {"map_split_g", &P::map_split_g}, {"map_split_b", &P::map_split_b}, {"map_car", &P::map_car}, {"map_car_k", &P::map_car_k},
                {"map_car_alpha", &P::map_car_alpha}, {"countdown_x", &P::countdown_x}, {"countdown_y", &P::countdown_y},
                {"countdown_digit", &P::countdown_digit}, {"countdown_mark", &P::countdown_mark}, {"countdown_r", &P::countdown_r},
                {"countdown_g", &P::countdown_g}, {"countdown_b", &P::countdown_b},
                {"countdown_red_below", &P::countdown_red_below}, {"countdown_red_r", &P::countdown_red_r}, {"countdown_red_g", &P::countdown_red_g},
                {"countdown_red_b", &P::countdown_red_b}, {"finish_y", &P::finish_y}, {"place", &P::place}, {"place_x", &P::place_x}, {"place_y", &P::place_y},
                {"place_kx", &P::place_kx}, {"place_ky", &P::place_ky}, {"place_suffix_dx", &P::place_suffix_dx}, {"place_suffix_y", &P::place_suffix_y},
                {"place_box_x", &P::place_box_x}, {"place_box_y", &P::place_box_y}, {"place_box_h", &P::place_box_h}, {"place_box_pad", &P::place_box_pad},
                {"place_box_alpha", &P::place_box_alpha}, {"map_x_place", &P::map_x_place}, {"overtaken_value_y", &P::overtaken_value_y}, {"finish_hold", &P::finish_hold}};
            if (const auto t = texts.find(key); t != texts.end()) g.*(t->second) = v;
            else if (const auto f = numbers.find(key); f != numbers.end()) {
                char* end = nullptr;
                const float x = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || !std::isfinite(x) || std::fabs(x) > 100000) warn(n, key + " = " + v + ": a number");
                else g.*(f->second) = x;
            } else warn(n, key + " is not read");
            break;
        }
        case Block::OutcomePage: {
            ModEventList::OutcomePage& g = *out.outcome_page;
            using P = ModEventList::OutcomePage;
            static const std::map<std::string, std::string P::*> texts{
                {"title", &P::title}, {"car", &P::car}, {"lap", &P::lap}, {"time", &P::time}, {"target", &P::target}, {"won", &P::won},
                {"failed", &P::failed}, {"abandoned", &P::abandoned}, {"remaining", &P::remaining},
                {"remaining_line", &P::remaining_line}, {"overtaken", &P::overtaken}, {"cars_line", &P::cars_line}, {"cars_unit", &P::cars_unit},
                {"round_result", &P::round_result}, {"final_result", &P::final_result}, {"after_round", &P::after_round},
                {"final_standings", &P::final_standings}, {"rounds_label", &P::rounds_label}, {"total", &P::total}, {"pts", &P::pts},
                {"points_line", &P::points_line}, {"race_title", &P::race_title}, {"pos", &P::pos}, {"race_time", &P::race_time}, {"place_line", &P::place_line}, {"place_suffixes", &P::place_suffixes}};
            static const std::map<std::string, int P::*> numbers{
                {"label_y", &P::label_y}, {"car_x", &P::car_x}, {"time_x", &P::time_x}, {"box_y", &P::box_y}, {"box_height", &P::box_height},
                {"car_box_x", &P::car_box_x}, {"car_box_width", &P::car_box_width}, {"time_box_x", &P::time_box_x},
                {"time_box_width", &P::time_box_width}, {"badge_x", &P::badge_x}, {"badge_y", &P::badge_y}, {"badge_height", &P::badge_height},
                {"value_y", &P::value_y}, {"value_x", &P::value_x}, {"centre_x", &P::centre_x}, {"target_y", &P::target_y},
                {"verdict_y", &P::verdict_y}, {"race_label_y", &P::race_label_y}, {"race_box_y", &P::race_box_y},
                {"race_box_height", &P::race_box_height}, {"pos_box_x", &P::pos_box_x}, {"pos_box_width", &P::pos_box_width}, {"pos_x", &P::pos_x},
                {"pos_label_x", &P::pos_label_x}, {"race_car_box_x", &P::race_car_box_x}, {"race_car_box_width", &P::race_car_box_width},
                {"race_car_x", &P::race_car_x}, {"race_time_x", &P::race_time_x}};
            static const std::map<std::string, float P::*> fractions{{"label_scale", &P::label_scale}, {"value_scale", &P::value_scale},
                                                                     {"target_scale", &P::target_scale}, {"verdict_scale", &P::verdict_scale},
                                                                     {"box_alpha", &P::box_alpha}, {"race_row_step", &P::race_row_step},
                                                                     {"race_line", &P::race_line}, {"round_dx", &P::round_dx},
                                                                     {"pts_box_x", &P::pts_box_x}, {"pts_box_width", &P::pts_box_width}, {"pts_x", &P::pts_x},
                                                                     {"standings_dx", &P::standings_dx}, {"rounds_label_dy", &P::rounds_label_dy},
                                                                     {"round_box_x", &P::round_box_x}, {"round_box_width", &P::round_box_width},
                                                                     {"round_box_step", &P::round_box_step}, {"total_box_x", &P::total_box_x},
                                                                     {"total_box_width", &P::total_box_width}, {"round_value_scale", &P::round_value_scale}};
            if (const auto t = texts.find(key); t != texts.end()) g.*(t->second) = v;
            else if (const auto i = numbers.find(key); i != numbers.end()) {
                const std::optional<int> k = number(v);
                if (!k || *k < -1280 || *k > 1280) warn(n, key + " = " + v + ": a number of pixels");
                else g.*(i->second) = *k;
            } else if (const auto f = fractions.find(key); f != fractions.end()) {
                char* end = nullptr;
                const float x = std::strtof(v.c_str(), &end);
                const bool pixels = key != "round_value_scale" && (key.rfind("race_", 0) == 0 || key.rfind("round_", 0) == 0 || key.rfind("pts_", 0) == 0 ||
                                                                   key.rfind("total_", 0) == 0 || key == "standings_dx" || key == "rounds_label_dy");
                const float most = pixels ? 1000.0f : 20.0f; // (the places in pixels, below 0 too)
                if (end == v.c_str() || x < (pixels ? -most : 0) || x > most) warn(n, key + " = " + v + (pixels ? ": a number, -1000 .. 1000" : ": a number, 0 .. 20"));
                else g.*(f->second) = x;
            } else warn(n, key + " is not read");
            break;
        }
        case Block::Kudos: {
            using K = ModEventList::Kudos;
            static const std::map<std::string, float K::*> fractions{
                {"par_per_cpf", &K::par_per_cpf}, {"per_result", &K::per_result}, {"per_target", &K::per_target},
                {"under_par", &K::under_par}, {"under_par_step", &K::under_par_step}, {"hotlap", &K::hotlap}, {"challenge", &K::challenge},
                {"timed_from", &K::timed_from}, {"timed_to", &K::timed_to}, {"step_from", &K::step_from}, {"step_to", &K::step_to},
                {"lost", &K::lost}, {"abandoned", &K::abandoned}, {"kind_base", &K::kind_base}, {"per_slide", &K::per_slide},
                {"per_slide_point", &K::per_slide_point}, {"per_penalty", &K::per_penalty}, {"per_heavy", &K::per_heavy},
                {"clean", &K::clean}, {"clean_race", &K::clean_race}, {"slide_speed", &K::slide_speed}, {"full_speed", &K::full_speed},
                {"slide_angle", &K::slide_angle}, {"slide_rate", &K::slide_rate}, {"wall_hit", &K::wall_hit}, {"hard_wall", &K::hard_wall},
                {"car_hit", &K::car_hit}, {"hit_gap", &K::hit_gap}, {"handicap", &K::handicap}, {"per_place", &K::per_place},
                {"per_points", &K::per_points}, {"per_margin", &K::per_margin}, {"margin_scale", &K::margin_scale},
                {"duel_from", &K::duel_from}, {"duel_to", &K::duel_to}, {"race_from", &K::race_from}, {"race_to", &K::race_to}};
            static const std::map<std::string, int K::*> wholes{{"timed_laps", &K::timed_laps}, {"steps", &K::steps}, {"wall_points", &K::wall_points},
                                                                {"hard_points", &K::hard_points}, {"car_points", &K::car_points},
                                                                {"duel_laps", &K::duel_laps}, {"race_laps", &K::race_laps}};
            if (const auto f = fractions.find(key); f != fractions.end()) {
                char* end = nullptr;
                const float x = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || x < -100000 || x > 100000) warn(n, key + " = " + v + ": a number");
                else (*out.kudos).*(f->second) = x;
            } else if (const auto w = wholes.find(key); w != wholes.end()) {
                const std::optional<int> k = number(v);
                if (!k || *k < 1 || *k > 1000) warn(n, key + " = " + v + ": 1 .. 1000");
                else (*out.kudos).*(w->second) = *k;
            } else if (key == "jokers_every" || key == "jokers_first" || key == "jokers_max") {
                char* end = nullptr;
                const float x = std::strtof(v.c_str(), &end);
                if (end == v.c_str() || x < 0 || x > 1000000 || (key != "jokers_every" && (x > 99 || x != std::floor(x))))
                    warn(n, key + " = " + v + (key == "jokers_every" ? ": a number of Kudos" : ": 0 .. 99"));
                else if (key == "jokers_every") out.kudos->jokers_every = x;
                else (key == "jokers_first" ? out.kudos->jokers_first : out.kudos->jokers_max) = int(x);
            } else if (key == "pop_picture") out.kudos->pop_picture = v;
            else if (key == "pop_slide") out.kudos->pop_slide = v;
            else if (key == "pop_hit") out.kudos->pop_hit = v;
            else if (key == "slide_levels") {
                std::vector<float> levels;
                bool ok = true;
                for (std::string_view part : gt3r::split(v, ',')) {
                    const std::string t(trim(part));
                    char* end = nullptr;
                    const float x = std::strtof(t.c_str(), &end);
                    if (t.empty() || end == t.c_str() || *end || x <= 0 || (!levels.empty() && x <= levels.back())) ok = false;
                    else levels.push_back(x);
                }
                if (!ok || levels.empty() || levels.size() > 20) warn(n, "slide_levels = " + v + ": rising numbers above 0");
                else out.kudos->slide_levels = std::move(levels);
            } else warn(n, key + " is not read");
            break;
        }
        case Block::Other: break;
        }
    }
    close_event();
    close_car();
    // A chapter's id: its place unless given.
    for (size_t i = 0; i < out.chapters.size(); ++i)
        if (out.chapters[i].id.empty()) out.chapters[i].id = std::to_string(i + 1);
    // A chapter's name: the list's for the one before any [chapter]; a chapter without events goes.
    for (size_t i = 0; i < out.chapters.size(); ++i)
        if (out.chapters[i].name.empty()) out.chapters[i].name = out.chapters.size() == 1 ? out.title : "Chapter " + std::to_string(i + 1);
    out.chapters.erase(std::remove_if(out.chapters.begin(), out.chapters.end(), [](const ModEventChapter& c) { return c.events.empty(); }), out.chapters.end());
    // A home page's items: those with a label and somewhere to go; a home page without any goes.
    if (out.home) {
        auto& items = out.home->items;
        const size_t before = items.size();
        items.erase(std::remove_if(items.begin(), items.end(), [](const ModEventList::HomeItem& i) { return i.label.empty() || i.opens.empty(); }), items.end());
        if (items.size() != before) warn(0, std::to_string(before - items.size()) + " home item(s) without a label or `opens` left out");
        if (items.empty()) out.home.reset();
    }
    // A car opened by a chapter the list does not hold, or by an event's special race it does not hold: open at the start.
    for (ModCarChallenge& c : out.cars) {
        if (c.open.empty() || std::any_of(out.chapters.begin(), out.chapters.end(), [&](const ModEventChapter& ch) { return ch.id == c.open; })) continue;
        bool special = false;
        for (const ModEventChapter& ch : out.chapters)
            for (const ModEvent& e : ch.events) special = special || (e.id == c.open && e.special > 0);
        if (!special) c.open.clear();
    }
    if (out.chapters.empty() && out.cars.empty()) {
        warn(0, "no event the game can run");
        return std::nullopt;
    }
    return out;
}

std::vector<ModEventList> read_mod_events(const std::function<std::vector<std::string>(const std::string&)>& list,
                                          const std::function<std::optional<std::string>(const std::string&)>& read,
                                          std::vector<std::string>* warnings) {
    std::vector<std::string> files = list("events/");
    if (files.empty()) files = list("events");
    std::sort(files.begin(), files.end());
    files.erase(std::unique(files.begin(), files.end()), files.end());
    std::vector<ModEventList> out;
    for (const std::string& f : files) {
        if (f.size() <= 4 || to_lower(f.substr(f.size() - 4)) != ".ini") continue;
        const std::string path = "events/" + f;
        const std::optional<std::string> text = read(path);
        if (!text) continue;
        if (std::optional<ModEventList> l = parse_mod_events(*text, path, warnings)) out.push_back(std::move(*l));
    }
    return out;
}

} // namespace gt4r::db
