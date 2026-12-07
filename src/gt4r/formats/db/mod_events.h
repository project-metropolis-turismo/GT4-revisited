#pragma once

// Mod events: lists of events a mod adds (docs/PLAYING.md "Mods' events"). A mod's files/events/ folder holds one text file
// per list, events/<name>.ini, its chapters and their events in order:
//
//   [events]
//   title = Street Racing           ; the list's name in Quick race
//
//   [garage]                        ; optional: the player races the list's events in the cars of its garage
//   slots = 3                       ; how many cars it holds
//
//   [car]                           ; a car challenge: the car won by a lap under a time on a course, as many laps as it takes
//   car = <car>                     ; the car's label
//   course = msr_fishermans_03
//   time = 0:25.00                  ; the lap to beat: m:ss.xx, or seconds
//   open = start                    ; when the challenge opens: start, or the id of the chapter whose events must all be won
//
//   [chapter]
//   id = ch01                       ; optional (default: its place, 1 ..), what a car's open names
//   name = Training
//
//   [event]
//   id = training_04                ; optional: what the game keeps the event's result under (default: its place, "1.4")
//   name = Pacific Heights sprint   ; optional (default: the course's name)
//   course = msr_pacific_16         ; a course label, the disc's or a mod's
//   laps = 3                        ; optional, 1 .. 99 (default 3)
//   goal = win                      ; optional: win (finish first; the default), lap (a lap under the time), average (the
//                                   ; laps' average under it) or time (the race finished within it: the run ends there)
//   time = 1:13.00                  ; the goal's time (lap, average, time): m:ss.xx, or seconds
//   opponents = <car>:2, <car>:0    ; each opponent's car label and paint (its index, from 0), in grid order
//   place = last                    ; optional: the player's start place, pole, last or 1 .. (default last)
//
// [car], [chapter] and [event] repeat; an [event] before any [chapter] goes into a chapter named after the list. A car whose
// opening chapter is not in the list (a list of a few routes) opens at the start. Keys and the goal are read in any case; a
// value may end with a " ; comment".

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
    enum class Goal { Win, Lap, Average, Time };
    std::string id, name, course;
    int laps = 3;
    Goal goal = Goal::Win;
    long long time_ms = 0; // the goal's time (Lap, Average, Time)
    std::vector<ModEventCar> opponents;
    int place = -1; // the player's start place: 0 the pole, -1 the back
};

struct ModCarChallenge {
    std::string label, course;
    int paint = 0;
    long long target_ms = 0; // the lap to beat
    std::string open;        // the chapter id whose events open it ("": at the start)
};

struct ModEventChapter {
    std::string id, name;
    std::vector<ModEvent> events;
};

struct ModEventList {
    std::string file;  // its path (events/<name>.ini)
    std::string title;
    int garage_slots = 0; // 0: no garage (the player picks any car)
    std::vector<ModCarChallenge> cars;
    std::vector<ModEventChapter> chapters;
};

// A lap time as a list writes it, "m:ss.xx" or seconds ("25.3"), in ms; nullopt when it is not one.
std::optional<long long> parse_lap_time(const std::string& text);

// A list file's text. Events that cannot be run (no course, an unknown goal, a bad value) are left out, each with a line in
// `warnings`; nullopt (and a line) when the file holds no event at all.
std::optional<ModEventList> parse_mod_events(std::string_view text, const std::string& file, std::vector<std::string>* warnings = nullptr);

// Every list in events/ (`list` names a folder's files, `read` a file's bytes as text), sorted by file name.
std::vector<ModEventList> read_mod_events(const std::function<std::vector<std::string>(const std::string&)>& list,
                                          const std::function<std::optional<std::string>(const std::string&)>& read,
                                          std::vector<std::string>* warnings = nullptr);

} // namespace gt4r::db
