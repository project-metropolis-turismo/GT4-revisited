#pragma once

// Mod quick events: lists of events a mod adds to Quick race (docs/PLAYING.md "Mods' events"; not formats/db/mod_events.h's
// Gran Turismo mode events, in a mod's own events/ folder). A mod's files/events/ folder holds one text file
// per list, events/<name>.ini, its chapters and their events in order:
//
//   [events]
//   title = Street Racing           ; the list's name in Quick race
//   title_menu = yes                ; optional: an entry of that name on the game's title menu, under Gran Turismo Mode,
//                                   ; which opens the list's front page (default no)
//   front_picture = front/title.png ; optional: the front page's picture, a PNG in the mod's files (640 x 480 or so)
//   front_music = front/menu.wav    ; optional: its music, a WAV, FLAC, Ogg or MP3 in the mod's files, looping at its own
//                                   ; loop points
//   menu_music = front/list.wav     ; optional: the music of the list's own pages, opened from the front page (as front_music)
//   front_text = PRESS START        ; optional: a line on the front page, pulsing, in front_font (or the app's letters)
//   front_font = front/font.ini     ; optional: a picture font for it (app/screen_mod_front.cpp: [font] picture, height;
//                                   ; [glyphs] code = x, y, width)
//   front_text_y = 380              ; optional: the line's top on the 640 x 480 page (default 380)
//   front_text_blink = 1.33, 0.67, 0.25 ; optional: shown and hidden that many seconds in turn (default: a soft pulse),
//                                   ; the cycle that far in (seconds) as the page opens
//   front_text_after = 0.75         ; optional: the line not before that many seconds after the page opens (default:
//                                   ; once the page has brightened in)
//   front_text_grey = 0.75          ; optional: the line's brightness, 0 .. 1 (default 1, white)
//   front_text_shadow = 3, 3, 0.7   ; optional: a black copy of the line that many pixels right and down, that opaque
//
//   [home]                          ; optional: a home page, opened by Start on the front page (app/screen_mod_home.cpp)
//   picture = front/home.png        ; its picture (640 x 480), darkened by `dim` (0 .. 1, default 0)
//   title = Home                    ; optional: the tab at its top left
//   item_font = front/font.ini      ; the items' picture font, drawn at item_scale (default the font's own)
//   item_x = 330, item_y = 200      ; (each its own line) the first item's left and top; item_step between them
//   help_font = front/help.ini      ; the help text's font, centred on help_x, from help_y, lines within help_width
//   kudos_mark = front/kinds/kudos.png ; optional: the Kudos count at the chapters' pages' top left: this picture at
//   kudos_font = front/digits.ini   ; kudos_x, kudos_y (its own size), the count in kudos_font after it, one decimal
//   kudos_x = 31, kudos_y = 47      ; (each its own line; kudos_scale its size, default the font's own)
//   car_badges = front/badges       ; optional: a folder of cars' names as pictures, <car label>.png (white on clear):
//                                   ; drawn for a car in the garage's slots and over an event's car; a car with none
//                                   ; has its name written
//   help_delay = 0.5, help_fade = 0.5 ; optional: a new help text (the cursor moved) shown after that many seconds, then
//                                   ; brightened in over that many (default 0, 0: at once)
//   help_shadow = 2, 2, 0.5         ; optional: a black copy of the help text that many pixels right and down, that opaque
//   loading = NOW LOADING...        ; optional: the words on the black page before an event's race, in item_font, grey,
//   loading_right = 603, loading_y = 410 ; (each its own line) their right end and top (default: none)
//   item_color = 192, 192, 192      ; optional: the items' colour, 0 .. 255 (default: white under the cursor, grey else)
//   item_shadow = 2, 2, 0.85        ; optional: a black copy of each item that many pixels right and down, that opaque
//   cursor_rate = 30                ; optional: the item under the cursor drawn anew that many times a second (default 30)
//   cursor_stretch = 2, 13, -3, 8   ; optional: the item under the cursor stretched about its centre each time, wider by
//                                   ; between the first two (pixels), taller by between the last two (default 0: still)
//   cursor_backing = 0, 0, 0, 0.36  ; optional: a copy of it in that colour and opacity just behind it, as stretched,
//                                   ; with the shadow
//   cursor_layer = 128, 0, 0, 0.8, -60, 59, -25, 24 ; optional, any number: copies of it behind it, the first the
//                                   ; farthest, each its own colour (or `item`, the items') and opacity, stretched about
//                                   ; its centre each time by its own sizes, picked between (width) and (height) as above
//   [home_item]                     ; one per item, in order
//   label = STREET RACING
//   opens = events                  ; events (the list's chapters), garage (its garage), options (its options page,
//                                   ; [options_page]), back (the front page)
//   help_title = Street Racing      ; optional: the help text's first line, yellow
//   help = Race the career's ...    ; the help text, wrapped
//
//   [garage]                        ; optional: the player races the list's events in the cars of its garage
//   slots = 3                       ; how many cars it holds
//
//   [garage_page]                   ; optional: the garage's own page (app/screen_mod_garage.cpp), opened by a home item
//                                   ; `opens = garage`: its slots in a panel under a gold line, the car of the slot under
//                                   ; the cursor drawn turning beside them, Back under them; drawn as the home page draws
//   title = Your Garage             ; optional: the tab at its top left
//   slots_title = GARAGE SLOTS      ; optional: the gold line over the panel
//   slots_x = 350, slots_y = 147    ; (each its own line) the panel's left and top; slots_width wide, slot_step a slot
//   label_x = 360, label_dy = 5     ; the slots' labels' left, and how far below their slot's top
//   badge_width = 128, badge_height = 20 ; (each its own line) a car's badge in its slot (centred on it): that size
//   empty = Empty                   ; an empty slot's label
//   back = BACK, back_y = 357       ; (each its own line) the item under the slots, back to the home page
//   car_x = 0, car_y = 110          ; (each its own line) the car's picture's place on the page: car_width x car_height
//   car_yaw = 40                    ; the car turned that many degrees from facing the camera (its right side shown)
//   car_distance = 5.5, car_eye = 1.2, car_fov = 30 ; the camera's distance (m), height (m) and view (degrees, high)
//   car_spin = 0                    ; degrees a second it keeps turning (0: still once in)
//   car_swing = 1, car_swing_yaw = -25, car_swing_near = 0.8 ; a car coming in: from that many degrees more and that
//                                   ; much of the distance to its place, over that many seconds, slowing down
//   help_car = ..., help_empty = ..., help_back = ... ; the help text by the cursor (help_car_title ... their first lines)
//
//   [kind]                          ; optional, any number: a kind of event's pictures on the chapters' pages
//   id = hotlap                     ; the events' `kind`
//   icon = front/kinds/hl.png       ; in a chapter's strip of events
//   logo = front/kinds/hotlap.png   ; over the event in its box
//
//   [chapters_page]                 ; optional: the list's chapters as a page of their own (app/screen_mod_chapters.cpp),
//                                   ; opened by a home item `opens = events`: each chapter's label (its [chapter] `label`,
//                                   ; else its name) and over it its `rank` in gold, the one under the cursor at (x, y), the
//                                   ; next ones `step` higher each; drawn as the home page draws
//   title =, mark = front/mark.png  ; optional: the tab; a picture at (mark_x, mark_y) from each label, gold
//   x = 101, y = 298, step = 120, rank_dx = 4, rank_dy = -18, mark_x = 30, mark_y = -34 ; (each its own line)
//   help_title =, help =, help_locked = ; optional: the help text on an open chapter, and on one not open yet
//   welcome = Welcome | to the city ; optional: words shown alone, centred on the page from welcome_y, a line every
//                                   ; welcome_step (default 198, 40; `|` between lines),
//                                   ; each time the page opens, until any button (or for welcome_time seconds, when above
//                                   ; 0), before the chapters come in; each line shaken as a greeting
//                                   ; (app/mod_menu_draw.h draw_greeting)
//
//   [chapter_page]                  ; optional: a chapter's page: its events as a strip of icons ([kind] icon), the one under
//                                   ; the cursor's logo, `where` and state in a box over them, the chapter's label and a note
//   title =, done_mark = front/tick.png ; optional: the tab; a picture over a won event's icon
//   box_x = 121, box_y = 131, box_width = 399, box_height = 148 ; (each its own line) the box
//   label_x = 65, label_y = 307     ; the chapter's label; the note right-aligned on note_x, from note_y
//   icons_x = 67, icons_y = 342, icon_step = 54, icon_size = 41 ; the strip
//   not_raced =, won =              ; an event's state
//   locked = Kudos Needed           ; an event not open yet (the Kudos it needs after it; its icon dimmed)
//   note_open =, note_won =         ; the note while the chapter is open, and once it is won
//
//   [event_page]                    ; optional: an event's own page (from its chapter's page): the car it is raced in (the
//                                   ; garage's driven car), its name, the kind's logo, the goal in words (or the help of the
//                                   ; item under the cursor), and the items: change_car (the garage's page), practice (the
//                                   ; race alone, not counted), go (the race)
//   title =                         ; optional: the tab
//   change_car =, practice =, go =  ; the items' labels; help_change_car =, help_practice = their help
//   goal_win =, goal_series =, goal_lap =, goal_average =, goal_time =, goal_points =, goal_overtake = ; the goal's words ({laps}, {time},
//                                   ; {points}, {races}, {cars} put in; default: ours)
//   car_x =, car_y =, car_width =, car_height =, name_x =, name_y = ; (each its own line) the car's picture and its name
//   badge_width =, badge_height =   ; the car's badge at name_x, name_y: that size (default 256 x 64); without one, its
//                                   ; name without its maker and year, within car_width
//   car_yaw =, car_distance =, car_eye =, car_fov = ; the car's camera, as [garage_page]'s
//   logo_x =, logo_y =, text_x =, text_y =, text_width = ; the logo and the text, centred on their x
//   items_x =, items_y =, item_step = ; the items
//   route_pictures = front/routes   ; optional: a folder of courses' shapes as pictures, <course label>.png: the event's
//                                   ; (its first race's) drawn within route_x, route_y, route_width, route_height (default
//                                   ; 228, 216, 240, 172), under the car, and on the introduction page
//   backdrop_dim = 0                ; how much an event's `backdrop` is darkened, 0 .. 1 (default 0)
//
//   [setup_page]                    ; optional: between the event's page and its introduction, for an event with a time
//                                   ; goal: the time allowed (the event's), the car's par and the player's target time,
//                                   ; Left and Right taking `step` seconds off it or putting them back (from the par up
//                                   ; to the time allowed); the race's goal is the target
//   title = Setup                   ; the line by the kind's logo (title_x, title_y; the logo at logo_x, logo_y)
//   allowed = Allowed Time, par = Par for Car, target = Target Time, unit = Secs, go = RACE, joker = NO JOKER ; words
//   play_joker = PLAY JOKER, joker_played = JOKER PLAYED ; the joker item with jokers held ([kudos] jokers_*): Cross
//                                   ; on it plays one (the race's Kudos doubled, won or lost; the joker spent with the
//                                   ; race's result). The cursor goes between the arrows (above) and the joker and go
//                                   ; items (below) with the pad; Cross on an arrow moves the target a step (held: on)
//   joker_picture, jokers_x, jokers_y, jokers_step, joker_dim ; a joker's card: a row of [kudos] jokers_max of them, the
//                                   ; held ones lit, the others at joker_dim
//   unit_scale, target_r, target_g, target_b ; the unit in the items' font at that size (0: the help font); the target
//                                   ; line's colour (0 .. 1)
//   par_per_cpf = 0.06              ; the par: the event's base_time x (1 - par_per_cpf x (the car's CPF - 1))
//   step = 0.1                      ; seconds a press takes off or puts back (held: faster)
//   car_yaw = 40                    ; the car's turn ([event_page]'s camera otherwise)
//   watch = front/kinds/watch.png, vs = .., cpf_box = .., less = .., more = .. ; optional pictures: the watch the two
//                                   ; times are in, the word between the car and it, the box of the car's CPF, the arrows
//   digits = front/digits.ini       ; the target's font (gold, digits_scale its size); the rest in [home]'s help font
//   head_start = Opponents Head Start, unit_one = Sec, head_most = 60 ; a one-on-one (one opponent, one race): the
//                                   ; opponent's head start set instead of a target, -head_most (the player's) to
//                                   ; head_most seconds; the opponent's car in the watch's place. Other races against cars:
//                                   ; the page with the joker and go items alone (with [kudos] jokers_*)
//   (and each place: car_x/_y/_width/_height, badge_x/_y, cpf_x/_y, vs_x/_y, watch_x/_y/_width/_height, allowed_y,
//   par_y, target_y, digits_y, unit_y, less_x/_y, more_x/_y, joker_x/_y, go_x/_y, centre_x for the target's lines,
//   watch_cx for the times'; default: as the game's own page)
//
//   [options_page]                  ; optional: the list's options (a home item `opens = options`), kept for the list
//                                   ; ([quickrace_mod_options] <list>#<option>): scenery (the courses' visibility lists
//                                   ; used, or all the scenery drawn: F7's switch, set while the list's pages are open) and
//                                   ; hud (GT4's; the list's own not made yet: shown, not chosen), in a table of rows (each
//                                   ; an option's words, " - " and its value), Back its last row. Up and Down move; Cross on
//                                   ; an option picks it (its value shaken): Left, Right, Up and Down then change the value,
//                                   ; Cross keeps it, Triangle puts it back. Triangle or back return.
//   picture = front/options.png     ; optional: its picture (else [home]'s), darkened by `dim`; title: the tab
//   scenery = SCENERY, scenery_lists = VISIBLE ONLY, scenery_all = ALL ; the item and its values' words
//   hud = HUD, hud_gt4 = GT4, hud_own = OWN, hud_gt4_grey = GT4 GREY (GT4's display, its blues in [race_hud] grey), back = BACK
//   help_scenery =, help_hud =, help_back = ; each item's help text (help_title: their gold line)
//   table_x = 56, table_y = 93      ; (each its own line) the table's left and top, table_width wide, row_height a row
//   table_width = 280, row_height = 24
//   text_x = 64                     ; the rows' words' left
//   row_scale = 0.8                 ; the rows' words: the items' font that much of its size
//   text_y = 6.5                    ; optional: their capitals' top that far down their row (default: the line centred);
//                                   ; the dash and the values dimmer than the words
//   help_x = 446, help_y = 258, help_width = 220 ; (each its own line) the help text's centre, top and width (else
//                                   ; [home]'s)
//
//   [results_page]                  ; optional: the page after an event's race worth Kudos (see ModEventList::ResultsPage):
//                                   ; title, previous, skill, style, penalty, lost, total, next, joker_gained,
//                                   ; jokers_gained (%d: how many), chapter_won, chapter_next, chapter_last (a chapter
//                                   ; the race made won, and the next or last one opened) (words); count_x, count_y,
//                                   ; next_x, next_y, word_gap (pixels); rate, most, figure_scale, mark_scale (each its own line)
//
//   [special_page]                  ; optional: an event's special race (its `special`): the page before its event's page
//                                   ; and the pages after its Kudos (see ModEventList::SpecialPage)
//
//   [outcome_page]                  ; optional: before it, for an event with a time goal, its race's outcome (see
//                                   ; ModEventList::OutcomePage): title, car, lap, time, target, won, failed, abandoned
//                                   ; (words); its places and sizes (pixels; scales)
//
//   [race_hud]                      ; optional: the list's own race display (see ModRaceHud): its pictures and fonts,
//                                   ; words and places (each its own line)
//
//   [car_cpf]                       ; optional: each car's CPF (its performance, 1 .. ; 1 without one): <car label> = 1.2
//
//   [kudos]                         ; optional: an event's race is worth Kudos (see ModEventList::Kudos): par_per_cpf,
//                                   ; per_result, per_target, under_par, under_par_step, kind_base, hotlap, timed_from,
//                                   ; timed_to, timed_laps, step_from, step_to, steps, per_slide, per_slide_point,
//                                   ; per_penalty, per_heavy, clean, clean_race, lost, abandoned; races against other cars:
//                                   ; handicap, per_place, per_points, per_margin, margin_scale, duel_from, duel_to,
//                                   ; duel_laps, race_from, race_to, race_laps; how the race counts
//                                   ; slides and hits (race/style_count.h): slide_speed, full_speed, slide_angle,
//                                   ; slide_rate, slide_levels (a list), wall_hit, hard_wall, car_hit, hit_gap,
//                                   ; wall_points, hard_points, car_points; shown in the race: pop_picture (a PNG), pop_slide,
//                                   ; pop_hit (words); jokers: jokers_first, jokers_every, jokers_max (each its own line)
//
//   [intro_page]                    ; optional: the page go opens before the race (with an [event_page]): the kind's logo
//                                   ; and the title under it at the top left, the event's `area`, its laps and the weather,
//                                   ; the course's shape ([event_page] route_pictures) and the start item, which starts the
//                                   ; race; once it is over, the event's page again
//   title = Introduction            ; optional: the line under the logo, at title_x, title_y
//   start = START RACE              ; the item
//   laps = Laps -, weather = Weather -, weather_value = Clear ; (each its own line) the lines' words, a space, their values in gold
//   logo_x =, logo_y =, title_x =, title_y =, area_x =, area_y =, area_step =, laps_x =, laps_y =, weather_x =,
//   weather_y =, start_x =, start_y = ; (each its own line) where each goes (default: as the game's own page)
//
//   [car]                           ; a car challenge: the car won by a lap under a time on a course, as many laps as it takes
//   car = <car>                     ; the car's label
//   course = msr_fishermans_03
//   time = 0:25.00                  ; the lap to beat: m:ss.xx, or seconds
//   open = start                    ; when the challenge opens: start, the id of the chapter whose events must all be won,
//                                   ; or the id of the event whose special race must be won
//
//   [chapter]
//   id = ch01                       ; optional (default: its place, 1 ..), what a car's open names
//   name = Training
//   rank = Training                 ; optional: the chapters page's gold line over its label ([chapters_page])
//   label = Chapter 1               ; optional: its label on the chapters' pages (default: its name)
//   step = 0                        ; optional: its place in the career, 0 the first ([kudos]; default its place here)
//
//   [event]
//   id = training_04                ; optional: what the game keeps the event's result under (default: its place, "1.4")
//   name = Pacific Heights sprint   ; optional (default: the course's name)
//   course = msr_pacific_16         ; a course label, the disc's or a mod's
//   laps = 3                        ; optional, 1 .. 99 (default 3)
//   race = msr_financial_32, 4      ; optional, repeats: a further race of the event, its course and laps (default: the
//                                   ; event's laps). An event of several races is a series, run one race after another
//   goal = win                      ; optional: win (finish first; the default), lap (a lap under the time), average (the
//                                   ; laps' average under it) or time (the race finished within it: the run ends there);
//                                   ; overtake (`cars` overtaken within the time, its cars traffic);
//                                   ; points (at least `points` over the races). Over several races: win is the most points,
//                                   ; time the races' total within the time; lap and average are a single race's
//   time = 1:13.00                  ; the goal's time (lap, average, time): m:ss.xx, or seconds
//   points = 14                     ; the goal's points (points): a race gives 10, 6, 4, 3, 2 and 1 to its first six
//   cars = 7                        ; the overtaking goal's cars (goal = overtake: at least that many overtaken before the
//   max_cars = 18                   ; time is up, laps without end; max_cars the most the setup page's target goes to)
//   kind = hotlap                   ; optional: its [kind] (its pictures on the chapters' pages)
//   where = Pacific Heights         ; optional: where it is raced, as its chapter's page says (default: its name)
//   area = San Francisco, | Pacific Heights ; optional: the place on the introduction page (`|` between lines)
//   base_time = 0:39.00             ; optional: the time the car's par is worked out from ([setup_page])
//   kudos = 240                     ; optional: the Kudos the player must have won in the chapter to race it (default 0)
//   backdrop = front/maps/pacific.png ; optional: the picture of its own pages (event, introduction) instead of [home]'s
//   utc = -8                        ; optional: its place's hours from UTC (the time there, under the flythrough before
//                                   ; the race)
//   opponents = <car>:2, <car>:0    ; each opponent's car label and paint (its index, from 0), in grid order
//   place = last                    ; optional: the player's start place, pole, last or 1 .. (default last)
//   traffic = 65                    ; optional: the opponents are slower traffic, never faster than this (km/h), their
//                                   ; bends taken at traffic_corner (default 0.85) of their speed
//   special = 75                    ; optional: a special race on it: the Kudos its race must win (once), shown before
//                                   ; its page and judged after its Kudos
//   special_reward = car <car>      ; optional: what the special race gives: a car to the showroom (its car challenge,
//                                   ; whose `open` names this event, opens)
//   special_car = <car>             ; optional: the car the special race must be raced in
//   special_hours = 2000-2400       ; optional: the time there (utc, else the player's clock) it must be raced in: hhmm-hhmm
//
// [car], [chapter] and [event] repeat; an [event] before any [chapter] goes into a chapter named after the list. A car whose
// opening chapter is not in the list (a list of a few routes) opens at the start. Keys and the goal are read in any case; a
// value may end with a " ; comment".

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gt4r::db {

struct ModEventCar {
    std::string label;
    int paint = 0;
};

struct ModEventRace {
    std::string course;
    int laps = 3;
};

struct ModEvent {
    enum class Goal { Win, Lap, Average, Time, Points, Overtake };
    std::string id, name, course; // `course` and `laps`: its first race
    int laps = 3;
    std::vector<ModEventRace> more; // the races after the first (a series)
    Goal goal = Goal::Win;
    long long time_ms = 0; // the goal's time (Lap, Average, Time)
    int points = 0;        // the goal's points (Points)
    // The overtaking goal's cars (Overtake): at least `cars` overtaken before its time is up (laps without end), the setup
    // page's target from `cars` up to `max_cars` (0: cars + 10); `target_cars` the player's target (0: `cars`).
    int cars = 0, max_cars = 0, target_cars = 0;
    // A race to win against several cars (one race): the player's target place (the setup page's, from 1; 0: the first).
    int target_place = 0;
    // A series of the points goal: the player's target points (the setup page's, from `points` to the most; 0: `points`).
    int target_points = 0;
    float traffic_kmh = 0, traffic_corner = 0.85f; // the opponents as traffic (0: racing)
    std::vector<ModEventCar> opponents;
    int place = -1; // the player's start place: 0 the pole, -1 the back
    std::string kind, where; // its kind ([kind]'s id: its pictures) and where it is raced, as its chapter's page says
    std::string area, backdrop; // the place on its introduction page (`|` between lines); its pages' picture ("": [home]'s)
    float utc = 99;             // its place's hours from UTC, for the time there (99: none)
    long long base_ms = 0;      // the time its par is worked out from (0: none)
    int step = 0;               // its chapter's step ([chapter] step, else the chapter's place from 0)
    float kudos = 0;            // the Kudos won in its chapter it needs
    // A special race on it (special_*): the Kudos its race must win (0: none), its reward, the car and the hours (hhmm, the
    // time there; -1: any) it must be raced in.
    float special = 0;
    std::string special_reward, special_car;
    int special_from = -1, special_to = -1;
};

struct ModCarChallenge {
    std::string label, course;
    int paint = 0;
    long long target_ms = 0; // the lap to beat
    std::string open;        // the chapter id whose events open it, or the event id whose special race does ("": at the start)
};

struct ModEventChapter {
    std::string id, name;
    int step = -1; // its place in the career, 0 the first ([kudos]; -1: its place in the list)
    std::string rank, label; // the chapters page's: a gold line over its label ("": none; the label "": its name)
    std::vector<ModEvent> events;
};

// A list's own race display ([race_hud]), drawn over a mod event's race in place of the game's when the list's options
// ask for it (<list>#hud = own): the lap's time and the target and fastest under their labels, the lap count, a dial whose
// needle shows the engine's revolutions (the car's red line put at `red_value` of its scale), the car's odometer rolling
// under it, the gear and the speed; the start's count and the race's messages in the middle. Places in the 640 x 480 page.
struct ModRaceHud {
    std::string dial, font, figures_font, odometer_font, count_3, count_2, count_1, count_go;
    // At each split point and the lap's line: the lap's time held split_hold seconds; after a first lap the gap to the
    // fastest lap there ("+1.234" in split_red, "-1.234" in split_blue, in the labels' font, centred on split_x at
    // split_y), shown split_on of each split_period seconds split_blinks times; the picture split_logo (its left at
    // logo_x, its top at logo_y) from logo_delay seconds, fading in logo_in, held logo_full, fading out logo_out.
    std::string split_logo;
    float split_x = 328, split_y = 127, split_hold = 4, split_blinks = 4, split_period = 1, split_on = 0.47f;
    float split_red_r = 0.67f, split_red_g = 0.2f, split_red_b = 0.21f, split_blue_r = 0.19f, split_blue_g = 0.17f, split_blue_b = 0.7f;
    float logo_x = 213, logo_y = 424, logo_delay = 0.45f, logo_in = 0.5f, logo_full = 1.6f, logo_out = 0.5f;
    // The course's map (map = 0: none): the road's middle line seen from above (x right, z down), map_scale pixels a metre,
    // its bounds' left at map_x and their bottom at map_bottom; the line map_line wide in the texts' grey at map_alpha; the
    // start line's mark (map_start_*) and each split point's (map_split_*), map_mark_w x map_mark_h; each car a square
    // map_car wide in its paint's first colour times map_car_k at map_car_alpha, the player's over the others (a ghost too).
    float map = 1, map_x = 32.3f, map_bottom = 415.2f, map_scale = 0.15f, map_line = 2, map_alpha = 0.22f;
    float map_mark_w = 3.2f, map_mark_h = 2.6f, map_mark_alpha = 0.85f;
    float map_start_r = 0.67f, map_start_g = 0.37f, map_start_b = 0.41f, map_split_r = 0.75f, map_split_g = 0.75f, map_split_b = 0.45f;
    float map_car = 4.6f, map_car_k = 0.85f, map_car_alpha = 0.7f;
    // A race against the clock (a time goal): the time left above the dial (m:ss.t, under a minute s.t) in the labels' font in
    // countdown_r/g/b, centred on countdown_x as if each figure were countdown_digit wide and each mark countdown_mark (its
    // left still where those widths put it), its top at countdown_y; at the top right once a lap is done, `fastest_lap`
    // (the run's fastest lap) and `your_best` (the event's best lap ever) in place of the target and the fastest.
    std::string fastest_lap = "Fastest Lap", your_best = "Your Best";
    // A race against other cars (not traffic): the player's place over the map's place, in a box black at place_box_alpha
    // (left place_box_x, top place_box_y, place_box_h tall, its right place_box_pad past the words): the number in the labels'
    // font place_kx x place_ky its size at (place_x, place_y), its suffix (place_suffixes: 1st, 2nd, 3rd, the rest) at its
    // size place_suffix_dx after it at place_suffix_y; the map's left then at map_x_place. Against one car, the split gaps
    // are to it (behind red "-x", ahead blue "+x", from the first lap); at the top right the race's fastest lap (any
    // car's) and the player's best.
    float place = 1, place_x = 20.6f, place_y = 385, place_kx = 1.42f, place_ky = 1.96f, place_suffix_dx = 2.7f, place_suffix_y = 392.8f;
    float place_box_x = 16.5f, place_box_y = 379.6f, place_box_h = 46.4f, place_box_pad = 3.8f, place_box_alpha = 0.6f, map_x_place = 97.8f;
    std::string place_suffixes = "st, nd, rd, th";
    // An overtaking goal: no lap time and no lap count; at the top right `overtaken` and under it the cars overtaken over the
    // target ("3/7", at overtaken_value_y).
    std::string overtaken = "Overtaken";
    float overtaken_value_y = 55.6f;
    float countdown_x = 565.2f, countdown_y = 287.5f, countdown_digit = 20.5f, countdown_mark = 11.7f;
    float countdown_r = 0.73f, countdown_g = 0.69f, countdown_b = 0.38f;
    // under countdown_red_below seconds left, in countdown_red_r/g/b
    float countdown_red_below = 5, countdown_red_r = 0.65f, countdown_red_g = 0.33f, countdown_red_b = 0.25f;
    // A race alone or against the clock, once the car is past the line: `finish` (the time up: `out_of_time`) in the labels' font centred on
    // message_x at finish_y, for finish_hold seconds.
    std::string finish = "FINISH!", out_of_time = "OUT OF TIME!";
    float finish_y = 159.5f, finish_hold = 5;
    std::string this_lap = "This Lap", target = "Target", fastest = "Best", lap = "LAP %d/%d", penalty = "Penalty", unit = "MPH";
    // The race's Kudos so far (its style and penalties as [kudos] counts them, a joker's doubled) under this word at the
    // left, kudos_y and kudos_value_y; the value brighter for kudos_flash seconds as it changes ("": not shown).
    std::string kudos = "Kudos";
    float kudos_y = 92, kudos_value_y = 112, kudos_flash = 1.2f;
    std::string gears = "1,2,3,4,5,6,7", reverse = "R", neutral = "N", none = "-:--.---";
    // The race's pause in the list's menus' look: its title and items (the items' font at pause_scale of its size, centred
    // on message_x), grey, white, the unavailable dimmed.
    std::string pause_title = "PAUSED", pause_options = "OPTIONS", pause_reset = "", pause_quit = "QUIT RACE";
    float pause_title_y = 129.6f, pause_y = 166.6f, pause_step = 23.4f, pause_scale = 0.695f;
    // The pause's options (its OPTIONS item; pause_camera "": the game's own pause instead): the camera, sound and music
    // pages and back; each page under its title. The camera's: the next view (`view`, then the view's name: views, a list
    // for the in-car, chase, roof, bumper, far chase and other views). The sound's: the music's and effects' volumes
    // (0 .. 16, Left and Right; `muted` at 0), the output (sound_stereo / sound_mono). The music's: the next and the
    // previous song.
    std::string pause_camera = "CAMERA", pause_sound = "SOUND", pause_music = "MUSIC", pause_back = "BACK";
    std::string camera_title = "CAMERA OPTIONS", sound_title = "SOUND OPTIONS", music_title = "MUSIC OPTIONS";
    std::string view = "VIEW -", views = "IN CAR, CHASE, ROOF, BUMPER, FAR CHASE, OTHER";
    std::string music_volume = "MUSIC", effects_volume = "EFFECTS", muted = "MUTED", sound_stereo = "SOUND MODE - STEREO", sound_mono = "SOUND MODE - MONO";
    std::string song_next = "NEXT SONG", song_previous = "PREVIOUS SONG";
    float dial_x = 482, dial_y = 316, pivot_x = 68.5f, pivot_y = 68.5f, needle_from = 145.2f, needle_sweep = 251.3f, needle_top = 80;
    float needle_length = 68, needle_tail = 16, needle_width = 4.5f, red_value = 62;
    float label_x = 19, this_lap_y = 32, lap_time_y = 51, right_x = 637, target_y = 32, target_value_y = 51, fastest_y = 92;
    float fastest_value_y = 112, lap_x = 19, lap_y = 432, odometer_x = 518, odometer_y = 395, odometer_step = 10.6f;
    float gear_x = 532, gear_y = 409, speed_right = 598, speed_y = 434, message_x = 329, message_y = 112, message_step = 25;
    float message_scale = 1.35f, count_x = 329, count_y = 191, count_r = 0.75f, count_g = 0.75f, count_b = 0.5f, shadow = 1.5f, shadow_alpha = 0.6f;
    float grey = 0.75f, mile_m = 1609.344f, speed_k = 2.2369363f; // (the texts' grey; the odometer's unit; m/s to the unit)
};

struct ModEventList {
    std::string file;  // its path (events/<name>.ini)
    std::string title;
    bool title_menu = false;          // an entry on the title menu
    std::string front_picture, front_music; // the front page's, paths in the mod's files ("": none)
    std::string menu_music;                 // the list's pages', opened from the front page ("": the front page's goes on)
    std::string front_text, front_font;     // the front page's line and its font ("": none, the app's letters)
    int front_text_y = 380;
    float front_text_on = 0, front_text_off = 0, front_text_lead = 0; // front_text_blink (on 0: the soft pulse)
    float front_text_after = -1;                                       // (-1: once the page is in)
    float front_text_grey = 1;                                         // front_text_grey
    float front_text_shadow_x = 0, front_text_shadow_y = 0, front_text_shadow_a = 0; // front_text_shadow (opacity 0: none)
    struct HomeItem {
        std::string label, opens, help_title, help;
    };
    // A copy of the item under the cursor ([home] cursor_layer, cursor_backing).
    struct HomeLayer {
        float r = 0, g = 0, b = 0, a = 1; // 0 .. 1
        bool item_color = false;          // the items' colour instead
        int w_lo = 0, w_hi = 0, h_lo = 0, h_hi = 0;
    };
    struct Home {
        std::string picture, title, item_font, help_font, car_badges, kudos_mark, kudos_font;
        int kudos_x = 31, kudos_y = 47;
        float kudos_scale = 0;
        std::string loading; // the words on the black page before an event's race ("": none), right-aligned
        int loading_right = 603, loading_y = 410;
        float dim = 0, item_scale = 0; // (item_scale 0: the font's own)
        std::optional<HomeLayer> item_color; // (none: white under the cursor, grey else)
        float shadow_x = 0, shadow_y = 0, shadow_a = 0, cursor_rate = 30;
        float help_delay = 0, help_fade = 0, help_shadow_x = 0, help_shadow_y = 0, help_shadow_a = 0;
        HomeLayer stretch;                    // the item's own stretch (its colour unused)
        std::optional<HomeLayer> backing;     // just behind it, as stretched
        std::vector<HomeLayer> layers;        // behind it, the first the farthest
        int item_x = 330, item_y = 200, item_step = 25, help_x = 167, help_y = 150, help_width = 260;
        std::vector<HomeItem> items;
    };
    std::optional<Home> home; // [home] and its [home_item]s
    struct GaragePage {
        std::string title = "Your Garage", slots_title = "GARAGE SLOTS", empty = "Empty", back = "BACK";
        int slots_x = 350, slots_y = 147, slots_width = 240, slot_step = 30, label_x = 360, label_dy = 5, back_y = 357, badge_width = 128, badge_height = 20;
        int car_x = 0, car_y = 110, car_width = 340, car_height = 260;
        float car_yaw = 40, car_distance = 5.5f, car_eye = 1.2f, car_fov = 30, car_spin = 0;
        float car_swing = 1, car_swing_yaw = -25, car_swing_near = 0.8f;
        std::string help_car_title, help_car, help_empty_title, help_empty, help_back_title, help_back;
    };
    std::optional<GaragePage> garage_page; // [garage_page]
    // A kind of event's pictures on the chapters' pages ([kind]): its icon in a chapter's strip, its logo over the event.
    struct Kind {
        std::string id, icon, logo;
    };
    std::vector<Kind> kinds;
    // The chapters page ([chapters_page]) and a chapter's page ([chapter_page]), opened by a home item `opens = events`.
    struct ChaptersPage {
        std::string title, mark; // the tab ("": none); a picture by each chapter's label ("": none)
        int x = 101, y = 298, step = 120, rank_dx = 4, rank_dy = -18, mark_x = 30, mark_y = -34;
        std::string help_title, help, help_locked, welcome;
        int welcome_y = 198, welcome_step = 40;
        float welcome_time = 0; // (0: until a button)
    };
    std::optional<ChaptersPage> chapters_page;
    struct ChapterPage {
        std::string title, done_mark; // the tab ("": none); a picture over a won event's icon ("": none)
        int box_x = 121, box_y = 131, box_width = 399, box_height = 148;
        int label_x = 65, label_y = 307, note_x = 577, note_y = 297;
        int icons_x = 67, icons_y = 342, icon_step = 54, icon_size = 41;
        std::string not_raced = "Not raced yet", won = "Won", note_open, note_won, locked = "Kudos Needed";
    };
    std::optional<ChapterPage> chapter_page;
    // An event's own page ([event_page]), opened from its chapter's page: the car it is raced in, its kind's logo, its goal
    // (or the help of the item under the cursor) and Change car, Practice, Continue.
    struct EventPage {
        std::string title, change_car = "CHANGE CAR", practice = "PRACTICE", go = "CONTINUE";
        std::string help_change_car, help_practice;
        // The goal's text by goal ({laps}, {time}, {points}, {races} put in); "": ours (app/screen_mod_chapters.cpp).
        std::string goal_win, goal_series, goal_lap, goal_average, goal_time, goal_points, goal_overtake;
        // An event already raced for Kudos: a page of its own before the event's ("": none): these lines centred, the
        // event's Kudos (the mark and the figure) under them. Lines split at [CR]; from [RED] red, [NORM] back to grey.
        std::string retry_warning;
        int car_x = 40, car_y = 200, car_width = 260, car_height = 160, name_x = 40, name_y = 150, badge_width = 256, badge_height = 64;
        int logo_x = 465, logo_y = 138, text_x = 450, text_y = 180, text_width = 300;
        int items_x = 322, items_y = 318, item_step = 25;
        float car_yaw = 40, car_distance = 5.5f, car_eye = 1.2f, car_fov = 30;
        std::string route_pictures; // a folder of <course label>.png ("": none)
        int route_x = 228, route_y = 216, route_width = 240, route_height = 172;
        float backdrop_dim = 0;
    };
    std::optional<EventPage> event_page;
    // The page before an event's race ([intro_page]), opened by its event page's go.
    struct IntroPage {
        std::string title = "Introduction", start = "START RACE", laps = "Laps -", weather = "Weather -", weather_value = "Clear";
        std::string unlimited = "Unlimited"; // (the laps of an overtaking goal: without end)
        // A series of races (a championship): its round in place of the title (round_of: "%d" the round, then the rounds;
        // the last one final_round), start_round in place of `start`.
        std::string round_of = "Round %d of %d", final_round = "Final Round", start_round = "START ROUND";
        int logo_x = 32, logo_y = 60, title_x = 66, title_y = 86, area_x = 33, area_y = 296, area_step = 23;
        int laps_x = 98, laps_y = 348, weather_x = 98, weather_y = 374, start_x = 318, start_y = 368;
    };
    std::optional<IntroPage> intro_page;
    // The page where the player sets the time to beat ([setup_page]).
    struct SetupPage {
        std::string title = "Setup", allowed = "Allowed Time", par = "Par for Car", target = "Target Time", unit = "Secs", go = "RACE",
                    joker = "NO JOKER", play_joker = "PLAY JOKER", joker_played = "JOKER PLAYED";
        // A one-on-one's (one opponent, one race): the opponent's head start instead of the target time, from -head_most
        // (the player's) to head_most seconds a step of one, its unit `unit_one` at one second.
        std::string head_start = "Opponents Head Start", unit_one = "Sec";
        // An overtaking goal's: the target cars (from the event's cars to its max_cars, a step of one) under target_cars,
        // their unit cars_unit; no watch, no "vs".
        std::string target_cars = "Target Cars", cars_unit = "Car(s)";
        int head_most = 60;
        // A race to win against several cars (one race): the target place (from 1 to the opponents', the last but one at
        // first) under target_place, its figure then its suffix (place_suffixes) at place_suffix_y after it, the two
        // centred; the opponents by the "vs": each badge opp_badge_height tall right-aligned opp_gap before its CPF in the
        // CPF box at opp_cpf_scale, the boxes' left from opp_cpf_x (opp_step_x further right a row), the rows opp_step_y
        // apart from opp_y (opp_lift higher for each row past three).
        std::string target_place = "Target Position", place_suffixes = "st, nd, rd, th";
        // A series of the points goal: the target points (from the event's to 10 a race, one a step) under target_points,
        // their unit points_unit.
        std::string target_points = "Target Points", points_unit = "Points";
        float place_suffix_y = 356, opp_cpf_x = 487, opp_step_x = 16, opp_y = 178, opp_step_y = 31, opp_lift = 10.5f, opp_badge_height = 21;
        float opp_gap = 7.5f, opp_cpf_scale = 0.5f;
        std::string watch, vs, cpf_box, less, more, digits, joker_picture;
        float par_per_cpf = 0.06f, step = 0.1f, digits_scale = 0, car_yaw = 40, watch_grey = 1; // (watch_grey: the watch's tint)
        // The unit in the items' font at this size (0: the help font's); the target's line's colour; the jokers' cards
        // not held at this brightness.
        float unit_scale = 0, target_r = 0.78f, target_g = 0.78f, target_b = 0.78f, joker_dim = 0.15f;
        int logo_x = 32, logo_y = 60, title_x = 134, title_y = 86, badge_x = 22, badge_y = 140, cpf_x = 153, cpf_y = 205;
        int vs_x = 290, vs_y = 200, car_x = 40, car_y = 215, car_width = 200, car_height = 140;
        int watch_x = 330, watch_y = 92, watch_width = 256, watch_height = 256, watch_cx = 482, allowed_y = 166, par_y = 224;
        int centre_x = 324, target_y = 302, digits_y = 333, unit_y = 386, less_x = 140, less_y = 330, more_x = 434, more_y = 330;
        int joker_x = 128, joker_y = 403, go_x = 416, go_y = 403;
        int jokers_x = 33, jokers_y = 87, jokers_step = 17; // (the row of the most jokers' cards, the held ones lit)
    };
    std::optional<SetupPage> setup_page;
    // The list's options ([options_page]).
    struct OptionsPage {
        std::string title = "Options", picture, scenery = "SCENERY", scenery_lists = "VISIBLE ONLY", scenery_all = "ALL", hud = "HUD", hud_gt4 = "GT4",
                    hud_own = "OWN", hud_gt4_grey = "GT4 GREY", back = "BACK", help_title, help_scenery, help_hud, help_back;
        float dim = -1; // (below 0: [home]'s)
        int table_x = 56, table_y = 93, table_width = 280, row_height = 24, text_x = 64;
        int help_x = -1, help_y = -1, help_width = -1; // (below 0: [home]'s)
        float row_scale = 0.8f;
        float text_y = -1; // the words' capitals' top in their row (page pixels from its top; below 0: the font's line centred)
    };
    std::optional<OptionsPage> options_page;
    // The page after an event's race worth Kudos ([results_page]): the chapter's count at the top left going from before the
    // race to after it, the event's last Kudos taken off first (`previous`), then its race's parts added in turn (`skill`,
    // `style`, `penalty`; a race lost or not finished: `lost`), `total` once all are counted, each word before the mark and
    // its figure at (count_x, count_y); under it `next` and the Kudos still wanted for the chapter's next event not open, the
    // mark at (next_x, next_y). The figures count `rate` Kudos a second (faster when a part would take over `most` seconds),
    // in [home]'s kudos_font that much larger (`figure_scale`), the mark `mark_scale` of its size.
    struct ResultsPage {
        std::string title = "Kudos", previous = "Previous", skill = "Skill", style = "Style", penalty = "Penalty", lost = "Lost",
                    total = "Total", next = "Next race in", joker_gained = "Joker gained",
                    jokers_gained = "%d jokers gained"; // (the jokers a race brought, under the rows)
        // A chapter the race made won (each of its events won): its line, then whether a chapter after it opened or it was
        // the next to last (the last one opened), once the figures are counted ("": not said).
        std::string chapter_won = "Chapter won", chapter_next = "The next chapter is open", chapter_last = "The last chapter is open";
        int count_x = 303, count_y = 237, next_x = 435, next_y = 351, word_gap = 14;
        float rate = 8, most = 4, figure_scale = 1.5f, mark_scale = 0.8f;
    };
    std::optional<ResultsPage> results_page;
    // An event's special race ([special_page]). Before its event's page: the tab (`title`), `heading` centred, the car and
    // the time it must be raced in under their words (`none` without; the hours as `hours`, their figures hh.mm), the
    // Kudos to win (`race` over `target`, right-aligned before the mark, the figure after it), `not_valid` under them when
    // the car driven or the time there is not the special's. After the race's Kudos: the target on the left, the race's
    // Kudos on the right (`kudos` over `gained`), `passed` or `failed` stamped over them, `achieved` or `not_achieved` under
    // them; then, passed, `reward_title`'s page: the car won standing and `new_car`. Places in the 640 x 480 page.
    struct SpecialPage {
        std::string title = "Special Race!", heading = "SPECIAL RACE!", car = "Car Restriction", time = "Time Restriction", none = "NONE",
                    hours = "%.2f - %.2f", race = "RACE", target = "TARGET", kudos = "KUDOS", gained = "GAINED", not_valid = "NOT VALID",
                    passed = "PASSED!", failed = "FAILED", achieved = "Target Achieved!", not_achieved = "Target Not Achieved!",
                    reward_title = "Special Race Reward!", new_car = "There is a new car in the showroom!", backdrop, reward_backdrop;
        int heading_x = 329, heading_y = 150, car_x = 196, time_x = 461, words_y = 194, values_y = 228, target_x = 323, target_y = 322,
            result_target_x = 170, result_gained_x = 466, result_y = 258, verdict_x = 329, verdict_y = 360, stamp_x = 477, stamp_y = 262,
            reward_text_x = 435, reward_text_y = 180, car_x0 = 20, car_y0 = 200, car_width = 360, car_height = 200;
        float words_scale = 1.15f, values_scale = 0.8f, stamp_scale = 2.4f, stamp_angle = -38, car_yaw = -35;
    };
    std::optional<SpecialPage> special_page;
    // The page before it for an event with a time goal ([outcome_page]): the kind's logo and the title (the setup page's
    // places), the car's badge and the time made in boxes under their labels (`lap` for a lap's goal, `time` else), the
    // target and the verdict under them; Cross goes on to the Kudos.
    struct OutcomePage {
        std::string title = "Result", car = "Car", lap = "Best Lap", time = "Time", target = "Target - ", won = "Target beaten",
                    failed = "Target missed", abandoned = "Not finished";
        // A race against the clock (the time goal): the time left (s.t) under `remaining` and after `remaining_line`.
        std::string remaining = "Time Left", remaining_line = "Time Left - ";
        // An overtaking goal: the cars overtaken under `overtaken`; the target after cars_line, then a space and cars_unit.
        std::string overtaken = "Cars Overtaken", cars_line = "Target - ", cars_unit = "Cars";
        int label_y = 223, car_x = 155, time_x = 455, box_y = 241, box_height = 27, car_box_x = 130, car_box_width = 272;
        int time_box_x = 406, time_box_width = 112, badge_x = 143, badge_y = 247, badge_height = 16, value_y = 245, value_x = 472;
        int centre_x = 327, target_y = 356, verdict_y = 381;
        // A race against other cars (one race to win; its title race_title): a row a car in finishing order, its place (right-aligned on pos_x;
        // place_suffixes), badge (left on race_car_x) and time (the winner's, the others' "+" the gap to it), under `pos`,
        // `car` and `race_time` from race_label_y; the rows race_row_step apart from race_box_y, a line race_line tall under
        // each but the last (the table half a row higher for each row past two); the target place after place_line.
        std::string race_title = "Results", pos = "Pos", race_time = "Race Time", place_line = "Target Position - ", place_suffixes = "st, nd, rd, th";
        int race_label_y = 196, race_box_y = 214, race_box_height = 29, pos_box_x = 136, pos_box_width = 62, pos_x = 186, pos_label_x = 141;
        int race_car_box_x = 200, race_car_box_width = 203, race_car_x = 207, race_time_x = 467;
        float race_row_step = 32.1f, race_line = 2.8f;
        // A series' rounds (a championship): each round's table under round_result (final_result for the last; "%d" the
        // round), the race table round_dx further left with the points (pts) in a box at pts_box_x, pts_box_width wide
        // (centred on pts_x); then the standings under after_round ("%d" the round, then the rounds; final_standings at the
        // end): each car's points a round (rounds_label over them, rounds_label_dy from the labels; "-" a round not run) and the total, the table
        // standings_dx left of the race table's, the rounds' boxes round_box_width wide round_box_step apart (the last at
        // round_box_x), the total's at total_box_x, total_box_width wide; the target points after points_line, the
        // verdict at the end.
        std::string round_result = "Round %d Result", final_result = "Final Round Result", after_round = "after Round %d of %d",
                    final_standings = "Final Standings", rounds_label = "Rounds", total = "Total", pts = "Pts", points_line = "Target Points - ";
        float round_dx = -28.5f, pts_box_x = 490.6f, pts_box_width = 54.4f, pts_x = 523, standings_dx = -4.5f, rounds_label_dy = -16.4f;
        float round_box_x = 433.5f, round_box_width = 32.6f, round_box_step = 35, total_box_x = 465.4f, total_box_width = 54.6f;
        float round_value_scale = 0.75f;
        float label_scale = 0.61f, value_scale = 0.9f, target_scale = 0.8f, verdict_scale = 0.7f, box_alpha = 0.6f;
    };
    std::optional<OutcomePage> outcome_page;
    std::optional<ModRaceHud> race_hud; // ([race_hud])
    std::map<std::string, float> car_cpf; // [car_cpf]: by car label
    // How an event's race is worth Kudos ([kudos]): a time S scored 0 at the time allowed, 1 at the car's par (its base time
    // x (1 - par_per_cpf x (CPF - 1))), from 1 up to 2 under the par (the most `under_par` x CPF / (1 + under_par_step x
    // step / 24) seconds a minute of the base time under it), each cut to a tenth; a race won is per_result x S(its time:
    // the best lap, the laps' average, the race's) + per_target x S(the player's target), times the kind's (lap and
    // average goals: kind_base + `hotlap`; the time goal: kind_base + from `timed_from` to `timed_to` over 1 ..
    // `timed_laps` laps), times the step's (step_from + (step - 1) x (step_to - step_from) / steps), each cut to a tenth:
    // its skill. Its style: per_slide a slide + per_slide_point each of their points, and its penalty: per_penalty each
    // penalty point + per_heavy each heavy one (none: `clean`, or `clean_race` against other cars), each times the car's
    // CPF and the step's, cut to a tenth; the three added. A race finished but lost: `lost`; one not finished:
    // `abandoned`. An event's Kudos are its last race's.
    struct Kudos {
        float par_per_cpf = 0.06f, per_result = 50, per_target = 50, under_par = 5, under_par_step = 4;
        // (an overtaking goal: per_result x S(cars overtaken) + per_target x S(the target), S 1 at the event's cars up to 2 at
        // its max_cars, times kind_base + `challenge`)
        float challenge = 0.5f;
        float kind_base = 1, hotlap = 0.5f, timed_from = 0.2f, timed_to = 0.5f, step_from = 1, step_to = 2, lost = -25, abandoned = -50;
        float per_slide = 1, per_slide_point = 1, per_penalty = -0.5f, per_heavy = -10, clean = 10, clean_race = 20;
        int timed_laps = 15, steps = 25;
        // A race against other cars (the win goal, the points goal), by the cars' match G = (1 +- d^2) / 2, d the opponents'
        // mean CPF less the player's over `handicap`: alone with one opponent, per_margin x (1 +- the root of the winning
        // margin over margin_scale tenths of a second) x 2G; with more, per_place x (opponents - place) / opponents x 2G for
        // its place and again for the first place; a series to points, per_points x (points - goal) / (races x 10 - goal) x G.
    // (One opponent: the margin with the opponent's head start added, KudosRace::head_start_s, negative a margin's root
    // taken off.)
        // Times the kind's: kind_base + from duel_from to duel_to over 1 .. duel_laps laps (one opponent; its laps times its
        // races), from race_from to race_to over 1 .. race_laps (more: its laps times its opponents).
        float handicap = 4, per_place = 50, per_points = 50, per_margin = 50, margin_scale = 60;
        float duel_from = 0.1f, duel_to = 0.2f, race_from = 0.4f, race_to = 1.0f;
        int duel_laps = 10, race_laps = 12;
        // How the race counts them (race/style_count.h: its rules, each the same name here; slide_levels a list).
        float slide_speed = 8.94f, full_speed = 44.7f, slide_angle = 0.05f, slide_rate = 4, wall_hit = 1, hard_wall = 8, car_hit = 0.1f, hit_gap = 0.5f;
        std::vector<float> slide_levels{0.5f, 2, 6, 11, 17};
        int wall_points = 1, hard_points = 2, car_points = 4;
        // Shown in the race as it happens: a picture large and see-through in the middle, words over it as a slide climbs a
        // level, other words as a hit counts ("": none).
        std::string pop_picture, pop_slide, pop_hit;
        // Jokers: `jokers_first` held at the start, one more each time the Kudos of all the chapters pass the next
        // `jokers_every` (the next counted only as one is given), `jokers_max` held at most; one played on a race doubles its
        // Kudos, won or lost (0 every: none).
        float jokers_every = 0;
        int jokers_first = 0, jokers_max = 0;
    };
    std::optional<Kudos> kudos;
    int garage_slots = 0; // 0: no garage (the player picks any car)
    std::vector<ModCarChallenge> cars;
    std::vector<ModEventChapter> chapters;
};

// A series (an event of several races, or of the points goal): run race after race, won or lost once the rest cannot change it.
inline int series_races(const ModEvent& e) { return 1 + int(e.more.size()); }
bool is_series(const ModEvent& e);
// A special race's hours (special_hours) hold at `now` (seconds since 1970): the time at the event's place (its utc, else
// the player's own clock) in them; true without hours.
bool special_hours_hold(const ModEvent& e, long long now);
// The points of a race's place (0 the first): 10, 6, 4, 3, 2, 1, then none.
int series_points(int place);
// Where a series of the Win or Points goal stands: `points` by entry (0 the player), `left` races to go, `cars` in each race.
enum class SeriesState { Open, Won, Lost };
SeriesState series_state(const ModEvent& e, const std::vector<int>& points, int left, int cars);

// A lap time as a list writes it, "m:ss.xx" or seconds ("25.3"), in ms; nullopt when it is not one.
std::optional<long long> parse_lap_time(const std::string& text);

// An event's race's Kudos ([kudos]): `allowed_ms` its time allowed (its own), `target_ms` the player's target (0: the
// time allowed), `result_ms` the race's time as its goal reads it (the best lap, the laps' average, the race's), `cpf` the
// car's, `finished` and `won` how it went.
struct KudosRace {
    long long allowed_ms = 0, target_ms = 0, result_ms = 0;
    float cpf = 1;
    bool finished = false, won = false;
    int slides = 0, slide_points = 0, penalty_points = 0, heavy_penalties = 0; // (the race's style and penalties)
    // A race against other cars: the player's place (0 the first), the opponents and their mean CPF, the winning margin
    // (tenths of a second; 0 not won), a series' points.
    int place = 0, opponents = 0, margin_tenths = 0, points = 0;
    int overtakes = 0, target_cars = 0; // an overtaking goal's: the cars overtaken, the player's target
    int target_place = 1; // a race to win: the player's target place (from 1)
    int target_points = 0; // a series of the points goal: the player's target points (0: the event's)
    int head_start_s = 0; // the opponent's head start (seconds, the setup page's; below 0 the player's): added to the margin
    float opponents_cpf = 1;
};
// A race's Kudos ([kudos]) and their parts (a race lost or not finished: all in `total`).
struct KudosParts {
    float skill = 0, style = 0, penalty = 0, total = 0;
};
KudosParts event_kudos_parts(const ModEventList::Kudos& k, const ModEvent& e, const KudosRace& race);
// A race's Kudos with a joker played on it: every part doubled.
KudosParts with_joker(const KudosParts& p);
// A list's jokers: those held and the Kudos that bring the next (0: not counted yet, the rules' first then).
struct Jokers {
    int held = 0;
    float next = 0;
};
// The jokers `total` Kudos (all the chapters') bring by the rules: given while the total is past the next and fewer than the
// most are held, the next moved on each time; how many were given.
int give_jokers(const ModEventList::Kudos& k, Jokers& j, float total);
// Kept as "<held> <next>" ([quickrace_mod_events] <list>#jokers).
Jokers parse_jokers(const ModEventList::Kudos& k, const std::string& kept);
std::string jokers_text(const Jokers& j);
float event_kudos(const ModEventList::Kudos& k, const ModEvent& e, const KudosRace& race);

// A list file's text. Events that cannot be run (no course, an unknown goal, a bad value) are left out, each with a line in
// `warnings`; nullopt (and a line) when the file holds no event at all.
std::optional<ModEventList> parse_mod_events(std::string_view text, const std::string& file, std::vector<std::string>* warnings = nullptr);

// Every list in events/ (`list` names a folder's files, `read` a file's bytes as text), sorted by file name.
std::vector<ModEventList> read_mod_events(const std::function<std::vector<std::string>(const std::string&)>& list,
                                          const std::function<std::optional<std::string>(const std::string&)>& read,
                                          std::vector<std::string>* warnings = nullptr);

} // namespace gt4r::db
