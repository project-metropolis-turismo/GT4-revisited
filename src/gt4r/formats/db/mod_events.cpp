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

std::optional<ModEventList> parse_mod_events(std::string_view text, const std::string& file, std::vector<std::string>* warnings) {
    const auto warn = [&](int line, const std::string& m) {
        if (warnings) warnings->push_back(file + (line > 0 ? ":" + std::to_string(line) : std::string()) + ": " + m);
    };
    ModEventList out;
    out.file = file, out.title = stem(file);

    // The lines in order: [events], [chapter] and [event] start a block each; keys belong to the last one.
    enum class Block { None, List, Chapter, Event, Other } block = Block::None;
    struct Pending {
        ModEvent e;
        int line = 0;
        bool bad = false;
        std::string why;
    };
    std::optional<Pending> event;
    int n = 0, chapter_events = 0;
    const auto chapter = [&]() -> ModEventChapter& {
        if (out.chapters.empty()) out.chapters.push_back({});
        return out.chapters.back();
    };
    const auto close_event = [&] {
        if (!event) return;
        Pending& p = *event;
        if (!p.bad && p.e.course.empty()) p.bad = true, p.why = "no course";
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
            if (name == "events") block = Block::List;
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
        case Block::Chapter:
            if (key == "name") out.chapters.back().name = v;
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
                if (to_lower(v) == "win") e.goal = ModEvent::Goal::Win;
                else bad("the goal " + v + " is not one the game runs (win)");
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
    // A chapter's name: the list's for the one before any [chapter]; a chapter without events goes.
    for (size_t i = 0; i < out.chapters.size(); ++i)
        if (out.chapters[i].name.empty()) out.chapters[i].name = out.chapters.size() == 1 ? out.title : "Chapter " + std::to_string(i + 1);
    out.chapters.erase(std::remove_if(out.chapters.begin(), out.chapters.end(), [](const ModEventChapter& c) { return c.events.empty(); }), out.chapters.end());
    if (out.chapters.empty()) {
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
