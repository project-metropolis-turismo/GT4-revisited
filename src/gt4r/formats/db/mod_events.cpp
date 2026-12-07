#include "gt4r/formats/db/mod_events.h"

#include "base/config.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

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

std::optional<ModEventList> parse_mod_events(std::string_view text, const std::string& file, std::vector<std::string>* warnings) {
    const auto warn = [&](int line, const std::string& m) {
        if (warnings) warnings->push_back(file + (line > 0 ? ":" + std::to_string(line) : std::string()) + ": " + m);
    };
    ModEventList out;
    out.file = file, out.title = stem(file);

    // The lines in order: [events], [chapter] and [event] start a block each; keys belong to the last one.
    enum class Block { None, List, Garage, Car, Chapter, Event, Other } block = Block::None;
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
        if (!p.bad && p.e.goal != ModEvent::Goal::Win && p.e.time_ms <= 0) p.bad = true, p.why = "a goal with no time";
        if (p.bad) warn(p.line, "event left out: " + p.why);
        else {
            ModEventChapter& c = chapter();
            ++chapter_events;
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
            break;
        case Block::Garage:
            if (key == "slots") {
                const std::optional<int> k = number(v);
                if (!k || *k < 1 || *k > 99) warn(n, "slots = " + v + ": 1 .. 99");
                else out.garage_slots = *k;
            } else
                warn(n, key + " is not read");
            break;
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
            break;
        case Block::Event: {
            Pending& p = *event;
            ModEvent& e = p.e;
            const auto bad = [&](const std::string& why) {
                if (!p.bad) p.bad = true, p.why = why;
            };
            if (key == "id") e.id = v;
            else if (key == "name") e.name = v;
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
                else bad("the goal " + v + " is not one the game runs (win, lap, average, time)");
            } else if (key == "time") {
                if (const std::optional<long long> ms = parse_lap_time(v)) e.time_ms = *ms;
                else bad("time = " + v + ": m:ss.xx or seconds");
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
    // A car opened by a chapter the list does not hold: open at the start.
    for (ModCarChallenge& c : out.cars)
        if (!c.open.empty() && std::none_of(out.chapters.begin(), out.chapters.end(), [&](const ModEventChapter& ch) { return ch.id == c.open; })) c.open.clear();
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
