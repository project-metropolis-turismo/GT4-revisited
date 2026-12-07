#pragma once

// Mod events: lists of events a mod adds (docs/PLAYING.md "Mods' events"). A mod's files/events/ folder holds one text file
// per list, events/<name>.ini, its chapters and their events in order:
//
//   [events]
//   title = Street Racing           ; the list's name in Quick race
//
//   [chapter]
//   name = Training
//
//   [event]
//   id = training_04                ; optional: what the game keeps the event's result under (default: its place, "1.4")
//   name = Pacific Heights sprint   ; optional (default: the course's name)
//   course = msr_pacific_16         ; a course label, the disc's or a mod's
//   laps = 3                        ; optional, 1 .. 99 (default 3)
//   goal = win                      ; optional: win = finish first (the only goal so far)
//   opponents = <car>:2, <car>:0    ; each opponent's car label and paint (its index, from 0), in grid order
//   place = last                    ; optional: the player's start place, pole, last or 1 .. (default last)
//
// [chapter] and [event] repeat; an [event] before any [chapter] goes into a chapter named after the list. Keys and the goal
// are read in any case; a value may end with a " ; comment".

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gt4r::db {

struct ModEventCar {
    std::string label;
    int paint = 0;
};

struct ModEvent {
    enum class Goal { Win };
    std::string id, name, course;
    int laps = 3;
    Goal goal = Goal::Win;
    std::vector<ModEventCar> opponents;
    int place = -1; // the player's start place: 0 the pole, -1 the back
};

struct ModEventChapter {
    std::string name;
    std::vector<ModEvent> events;
};

struct ModEventList {
    std::string file;  // its path (events/<name>.ini)
    std::string title;
    std::vector<ModEventChapter> chapters;
};

// A list file's text. Events that cannot be run (no course, an unknown goal, a bad value) are left out, each with a line in
// `warnings`; nullopt (and a line) when the file holds no event at all.
std::optional<ModEventList> parse_mod_events(std::string_view text, const std::string& file, std::vector<std::string>* warnings = nullptr);

// Every list in events/ (`list` names a folder's files, `read` a file's bytes as text), sorted by file name.
std::vector<ModEventList> read_mod_events(const std::function<std::vector<std::string>(const std::string&)>& list,
                                          const std::function<std::optional<std::string>(const std::string&)>& read,
                                          std::vector<std::string>* warnings = nullptr);

} // namespace gt4r::db
