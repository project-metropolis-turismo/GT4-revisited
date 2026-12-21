// Mod events (formats/db/mod_events.*): a list file's chapters and events, what is left out, and the events/ folder read.

#include <cmath>
#include "test_framework.h"

#include "gt4r/formats/db/mod_quick_events.h"

#include <map>

using namespace gt4r;

TEST(mod_events_file) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[events]\n"
        "title = Street Racing\n"
        "\n"
        "[chapter]\n"
        "name = Training\n"
        "[event]\n"
        "id = training_01\n"
        "name = Opening sprint   ; the first one\n"
        "course = msr_pacific_16\n"
        "laps = 2\n"
        "goal = WIN\n"
        "opponents = ka_01:2, kb_02\n"
        "place = pole\n"
        "[event]\n"
        "course = msr_shibuya_06\n"
        "place = 3\n"
        "[chapter]\n"
        "name = Beginner\n"
        "[event]\n"
        "course = msr_trafalgar_01\n",
        "events/street.ini", &warnings);
    CHECK(l);
    if (!l) return;
    CHECK(warnings.empty());
    CHECK(l->file == "events/street.ini" && l->title == "Street Racing");
    CHECK(l->chapters.size() == 2);
    if (l->chapters.size() != 2) return;
    CHECK(l->chapters[0].name == "Training" && l->chapters[0].events.size() == 2);
    CHECK(l->chapters[1].name == "Beginner" && l->chapters[1].events.size() == 1);
    const db::ModEvent& a = l->chapters[0].events[0];
    CHECK(a.id == "training_01" && a.name == "Opening sprint" && a.course == "msr_pacific_16" && a.laps == 2);
    CHECK(a.goal == db::ModEvent::Goal::Win && a.place == 0);
    CHECK(a.opponents.size() == 2 && a.opponents[0].label == "ka_01" && a.opponents[0].paint == 2);
    CHECK(a.opponents[1].label == "kb_02" && a.opponents[1].paint == 0);
    // The defaults: the id its place in the list, 3 laps, the back of the grid.
    const db::ModEvent& b = l->chapters[0].events[1];
    CHECK(b.id == "1.2" && b.name.empty() && b.laps == 3 && b.place == 2 && b.opponents.empty());
    CHECK(l->chapters[1].events[0].id == "2.1" && l->chapters[1].events[0].place == -1);
}

TEST(mod_events_left_out) {
    std::vector<std::string> warnings;
    // Events without a course, with an unknown goal or a bad value go, each with a warning; the others stay.
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[event]\nname = no course\n"
        "[event]\ncourse = msr_a\ngoal = drift\n"
        "[event]\ncourse = msr_a\nlaps = 0\n"
        "[event]\ncourse = Msr A\n"
        "[event]\ncourse = msr_a\nopponents = ka_01:red\n"
        "[event]\ncourse = msr_a\nplace = middle\n"
        "[event]\ncourse = msr_ok\n",
        "events/mixed.ini", &warnings);
    CHECK(l);
    if (!l) return;
    CHECK(warnings.size() == 6);
    CHECK(l->chapters.size() == 1 && l->chapters[0].name == "mixed"); // (no [chapter]: the list's name, here the file's)
    CHECK(l->chapters[0].events.size() == 1 && l->chapters[0].events[0].course == "msr_ok");
    // A file with nothing to run.
    warnings.clear();
    CHECK(!db::parse_mod_events("[events]\ntitle = Empty\n[chapter]\nname = x\n", "events/empty.ini", &warnings));
    CHECK(warnings.size() == 1);
}

TEST(mod_events_folder) {
    const std::map<std::string, std::string> files = {
        {"events/b.ini", "[event]\ncourse = msr_b\n"},
        {"events/a.ini", "[events]\ntitle = A\n[event]\ncourse = msr_a\n"},
        {"events/readme.txt", "not a list"},
    };
    std::vector<std::string> warnings;
    const std::vector<db::ModEventList> lists = db::read_mod_events(
        [&](const std::string& dir) {
            std::vector<std::string> out;
            if (dir == "events/")
                for (const auto& [path, text] : files) out.push_back(path.substr(7));
            return out;
        },
        [&](const std::string& path) -> std::optional<std::string> {
            const auto it = files.find(path);
            return it == files.end() ? std::nullopt : std::optional<std::string>(it->second);
        },
        &warnings);
    CHECK(lists.size() == 2 && warnings.empty());
    if (lists.size() != 2) return;
    CHECK(lists[0].file == "events/a.ini" && lists[0].title == "A");
    CHECK(lists[1].file == "events/b.ini" && lists[1].title == "b");
}

TEST(mod_events_garage) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[events]\ntitle = Career\n"
        "[garage]\nslots = 3\n"
        "[car]\ncar = ka_01\ncourse = msr_fishermans_03\ntime = 0:25.00\nopen = start\n"
        "[car]\ncar = kb_02\npaint = 2\ncourse = msr_pacific_01\ntime = 1:02.5\nopen = ch01\n"
        "[car]\ncar = kc_03\ncourse = msr_pacific_01\ntime = 75.25\nopen = ch09   ; a chapter the list does not hold\n"
        "[car]\ncar = kd_04\ncourse = msr_pacific_01\ntime = 1:75\n"
        "[car]\ncourse = msr_pacific_01\ntime = 30\n"
        "[chapter]\nid = ch01\nname = Training\n[event]\ncourse = msr_a\n",
        "events/career.ini", &warnings);
    CHECK(l);
    if (!l) return;
    CHECK(warnings.size() == 2); // (kd_04's time, the car without a car)
    CHECK(l->garage_slots == 3 && l->cars.size() == 3);
    if (l->cars.size() != 3) return;
    CHECK(l->cars[0].label == "ka_01" && l->cars[0].course == "msr_fishermans_03" && l->cars[0].target_ms == 25000 && l->cars[0].open.empty());
    CHECK(l->cars[1].paint == 2 && l->cars[1].target_ms == 62500 && l->cars[1].open == "ch01");
    CHECK(l->cars[2].target_ms == 75250 && l->cars[2].open.empty());
    CHECK(l->chapters.size() == 1 && l->chapters[0].id == "ch01");
    // A list of car challenges alone is a list.
    CHECK(db::parse_mod_events("[car]\ncar = ka_01\ncourse = msr_a\ntime = 20\n", "events/cars.ini", nullptr));
}

TEST(mod_events_garage_page) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[garage]\nslots = 6\n[garage_page]\ntitle = Your Garage\nempty = Empty\nslots_y = 147\nslot_step = 30\ncar_yaw = 35\n"
        "car_swing = 1.2\nhelp_car = Drive it.\nhelp_empty_title = Empty\ncar_fov = 500\nnowhere = 1\nbadge_width = 120\n"
        "[home]\npicture = front/home.png\ncar_badges = front/badges\n[home_item]\nlabel = Garage\nopens = garage\n[event]\ncourse = msr_a\n",
        "events/g.ini", &warnings);
    CHECK(l && l->garage_slots == 6 && l->garage_page);
    if (l && l->garage_page) {
        const db::ModEventList::GaragePage& g = *l->garage_page;
        CHECK(g.title == "Your Garage" && g.empty == "Empty" && g.slots_y == 147 && g.slot_step == 30);
        CHECK(g.car_yaw == 35 && g.car_swing > 1.19f && g.help_car == "Drive it." && g.help_empty_title == "Empty");
        CHECK(g.car_fov == 30); // (500: out of range, the default kept)
        CHECK(g.badge_width == 120 && g.badge_height == 20);
    }
    CHECK(l && l->home && l->home->car_badges == "front/badges");
    CHECK(warnings.size() == 2); // car_fov, nowhere
}

TEST(mod_events_chapter_pages) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[kind]\nid = Hotlap\nicon = front/kinds/hl.png\nlogo = front/kinds/hotlap.png\n"
        "[chapters_page]\nmark = front/mark.png\ny = 300\nstep = 110\nhelp = Pick one.\nwelcome = Hello | there\nwelcome_time = 1.5\n"
        "[chapter_page]\ndone_mark = front/tick.png\nicons_x = 70\nnote_open = A | B\nwide = 1\n"
        "[chapter]\nid = c1\nname = 1. Training\nrank = Training\nlabel = Chapter 1\n"
        "[event]\nid = e1\ncourse = msr_a\nkind = HOTLAP\nwhere = Some Street\n",
        "events/c.ini", &warnings);
    CHECK(l && l->kinds.size() == 1 && l->chapters_page && l->chapter_page && l->chapters.size() == 1);
    if (l && l->kinds.size() == 1) CHECK(l->kinds[0].id == "hotlap" && l->kinds[0].icon == "front/kinds/hl.png" && l->kinds[0].logo == "front/kinds/hotlap.png");
    if (l && l->chapters_page) CHECK(l->chapters_page->mark == "front/mark.png" && l->chapters_page->y == 300 && l->chapters_page->step == 110 && l->chapters_page->help == "Pick one." && l->chapters_page->welcome == "Hello | there" && l->chapters_page->welcome_time == 1.5f && l->chapters_page->welcome_y == 198);
    if (l && l->chapter_page) CHECK(l->chapter_page->done_mark == "front/tick.png" && l->chapter_page->icons_x == 70 && l->chapter_page->note_open == "A | B");
    if (l && l->chapters.size() == 1 && l->chapters[0].events.size() == 1) {
        CHECK(l->chapters[0].rank == "Training" && l->chapters[0].label == "Chapter 1");
        CHECK(l->chapters[0].events[0].kind == "hotlap" && l->chapters[0].events[0].where == "Some Street");
    }
    CHECK(warnings.size() == 1); // wide
}

TEST(mod_events_event_page) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[event_page]\ntitle = Event\ngo = RACE\nhelp_practice = Alone.\ngoal_lap = Under {time}.\ncar_x = 30\ncar_yaw = 25\n"
        "items_y = 320\ncar_fov = 500\nnope = 1\nbadge_height = 48\nroute_pictures = front/routes\nroute_x = 200\nbackdrop_dim = 0.2\n"
        "[intro_page]\nstart = GO\nlaps = Laps:\nlaps_y = 350\nwide = 1\n"
        "[event]\nid = e1\ncourse = msr_a\narea = San Francisco, | Pacific Heights\nbackdrop = front/maps/pacific.png\n",
        "events/p.ini", &warnings);
    CHECK(l && l->event_page);
    if (l && l->event_page) {
        const db::ModEventList::EventPage& p = *l->event_page;
        CHECK(p.title == "Event" && p.go == "RACE" && p.practice == "PRACTICE" && p.help_practice == "Alone." && p.goal_lap == "Under {time}.");
        CHECK(p.car_x == 30 && p.car_yaw == 25 && p.items_y == 320 && p.car_fov == 30);
        CHECK(p.badge_width == 256 && p.badge_height == 48);
        CHECK(p.route_pictures == "front/routes" && p.route_x == 200 && p.route_width == 240 && p.backdrop_dim > 0.19f);
    }
    CHECK(l && l->intro_page);
    if (l && l->intro_page)
        CHECK(l->intro_page->start == "GO" && l->intro_page->laps == "Laps:" && l->intro_page->laps_y == 350 && l->intro_page->weather == "Weather -"
              && l->intro_page->title == "Introduction");
    if (l && l->chapters.size() == 1 && l->chapters[0].events.size() == 1)
        CHECK(l->chapters[0].events[0].area == "San Francisco, | Pacific Heights" && l->chapters[0].events[0].backdrop == "front/maps/pacific.png");
    CHECK(warnings.size() == 3); // car_fov, nope, wide
}

TEST(mod_events_kudos_and_setup) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[home]\npicture = front/home.png\nkudos_mark = front/k.png\nkudos_font = front/digits.ini\nkudos_x = 30\n"
        "[home_item]\nlabel = Go\nopens = events\n"
        "[setup_page]\nallowed = Allowed\npar_per_cpf = 0.0610465\nstep = 0.5\nwatch = front/w.png\nwatch_cx = 480\ncar_yaw = 30\nnope = 1\n"
        "[car_cpf]\nmiata_18rs_98 = 1.2\nbad_car = x\n"
        "[chapter_page]\nlocked = Needs\n"
        "[event]\nid = e1\ncourse = msr_a\ngoal = lap\ntime = 0:49.20\nbase_time = 0:39.00\nkudos = 240\n",
        "events/k.ini", &warnings);
    CHECK(l && l->home && l->setup_page && l->chapter_page);
    if (l && l->home) CHECK(l->home->kudos_mark == "front/k.png" && l->home->kudos_font == "front/digits.ini" && l->home->kudos_x == 30 && l->home->kudos_y == 47);
    if (l && l->setup_page) {
        const db::ModEventList::SetupPage& g = *l->setup_page;
        CHECK(g.allowed == "Allowed" && g.par == "Par for Car" && g.par_per_cpf > 0.061f && g.par_per_cpf < 0.0611f && g.step == 0.5f);
        CHECK(g.watch == "front/w.png" && g.watch_cx == 480 && g.car_yaw == 30);
    }
    if (l) CHECK(l->car_cpf.size() == 1 && l->car_cpf.count("miata_18rs_98") && l->car_cpf.at("miata_18rs_98") > 1.19f);
    if (l && l->chapter_page) CHECK(l->chapter_page->locked == "Needs");
    if (l && l->chapters.size() == 1 && l->chapters[0].events.size() == 1) {
        const db::ModEvent& e = l->chapters[0].events[0];
        CHECK(e.time_ms == 49200 && e.base_ms == 39000 && e.kudos == 240);
    }
    CHECK(warnings.size() == 2); // nope, bad_car
}

TEST(mod_events_kudos_formula) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[kudos]\npar_per_cpf = 0.0610465\nsteps = 25\nwide = 1\n[chapter]\nid = c1\nstep = 0\n"
        "[event]\nid = e1\ncourse = msr_a\ngoal = lap\ntime = 0:49.20\nbase_time = 0:39.00\n"
        "[event]\nid = e2\ncourse = msr_a\ngoal = time\ntime = 1:31.00\nbase_time = 1:13.00\nlaps = 3\n",
        "events/k.ini", &warnings);
    CHECK(l && l->kudos && l->chapters.size() == 1 && l->chapters[0].events.size() == 2);
    CHECK(warnings.size() == 1); // wide
    if (!l || !l->kudos || l->chapters.empty() || l->chapters[0].events.size() != 2) return;
    const db::ModEventList::Kudos& k = *l->kudos;
    const db::ModEvent& hot = l->chapters[0].events[0];
    CHECK(hot.step == 0);
    // A 43.0 lap on a 44.2 target, 49.2 allowed, the par 38.5 (CPF 1.2): S 0.5 and 0.4, 45 x 1.5 x 0.96; clean: 10 x 1.2 x 0.96.
    db::KudosRace r{49200, 44200, 43000, 1.2f, true, true};
    CHECK(std::fabs(db::event_kudos(k, hot, r) - 76.2f) < 0.01f); // (64.7 in single floats, as the game)
    // The game's own race (its results page): a 45.373 best lap on the 49.2 target, 6 slides worth 9, 8 penalty points:
    // skill 15 x 1.5 x 0.96 = 21.6, style 15 x 1.2 x 0.96 = 17.2, penalty -4 x 1.2 x 0.96 = -4.6, 34.2 in all.
    db::KudosRace g{49200, 49200, 45373, 1.2f, true, true, 6, 9, 8, 0};
    const db::KudosParts p = db::event_kudos_parts(k, hot, g);
    CHECK(std::fabs(p.skill - 21.6f) < 0.01f && std::fabs(p.style - 17.2f) < 0.01f && std::fabs(p.penalty + 4.6f) < 0.01f);
    CHECK(std::fabs(p.total - 34.2f) < 0.01f);
    // Far under the par both: 2 each, 200 x 1.44, and clean.
    r.target_ms = r.result_ms = 20000;
    CHECK(std::fabs(db::event_kudos(k, hot, r) - (288.0f + 11.5f)) < 0.01f);
    r.won = false;
    CHECK(db::event_kudos(k, hot, r) == -25.0f);
    r.finished = false;
    CHECK(db::event_kudos(k, hot, r) == -50.0f);
    // A timed run of 3 laps: the kind's 1 + 0.2 + 2 x 0.3 / 14.
    const db::ModEvent& timed = l->chapters[0].events[1];
    db::KudosRace t{91000, 91000, 73000, 1.0f, true, true};
    // (its result at the par: 1; its target at the time allowed: 0; 50 x 1.243 x 0.96 = 59.6; clean 10 x 0.96 = 9.5 in single floats)
    CHECK(std::fabs(db::event_kudos(k, timed, t) - 69.1f) < 0.01f);
}

TEST(mod_events_options_page) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[home]\npicture = front/home.png\n[home_item]\nlabel = OPTIONS\nopens = options\n"
        "[options_page]\npicture = front/options.png\ndim = 0.2\nscenery_all = EVERYTHING\nhelp_hud = Soon.\nhud_gt4_grey = GREY\ntable_x = 300\nrow_scale = 0.75\nnope = 1\n"
        "[event]\ncourse = msr_a\n",
        "events/o.ini", &warnings);
    CHECK(l && l->home && l->home->items.size() == 1 && l->options_page);
    if (l && l->home && !l->home->items.empty()) CHECK(l->home->items[0].opens == "options");
    if (l && l->options_page) {
        const db::ModEventList::OptionsPage& g = *l->options_page;
        CHECK(g.picture == "front/options.png" && g.dim > 0.19f && g.scenery_all == "EVERYTHING" && g.scenery == "SCENERY" && g.help_hud == "Soon.");
        CHECK(g.table_x == 300 && g.row_height == 24 && g.row_scale > 0.74f && g.row_scale < 0.76f && g.help_x == -1 && g.hud_own == "OWN" && g.hud_gt4_grey == "GREY");
    }
    CHECK(warnings.size() == 1); // nope
}

TEST(mod_events_lap_time) {
    CHECK(db::parse_lap_time("0:25.00") == 25000);
    CHECK(db::parse_lap_time("1:02.345") == 62345);
    CHECK(db::parse_lap_time("25.3") == 25300);
    CHECK(!db::parse_lap_time("1:60"));
    CHECK(!db::parse_lap_time("abc"));
    CHECK(!db::parse_lap_time("0"));
}

TEST(mod_events_goals) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[event]\ncourse = msr_a\ngoal = lap\ntime = 0:39.5\nlaps = 3\n"
        "[event]\ncourse = msr_a\ngoal = Average\ntime = 26\n"
        "[event]\ncourse = msr_a\ngoal = time\ntime = 1:13.00\nopponents = ka_01:0\ntraffic = 65\ntraffic_corner = 0.8\n"
        "[event]\ncourse = msr_a\ngoal = lap\n",
        "events/goals.ini", &warnings);
    CHECK(l);
    if (!l) return;
    CHECK(warnings.size() == 1); // (the lap goal without a time)
    CHECK(l->chapters.size() == 1 && l->chapters[0].events.size() == 3);
    if (l->chapters[0].events.size() != 3) return;
    const auto& e = l->chapters[0].events;
    CHECK(e[0].goal == db::ModEvent::Goal::Lap && e[0].time_ms == 39500 && e[0].laps == 3);
    CHECK(e[1].goal == db::ModEvent::Goal::Average && e[1].time_ms == 26000);
    CHECK(e[2].goal == db::ModEvent::Goal::Time && e[2].time_ms == 73000 && e[2].opponents.size() == 1);
    CHECK(e[2].traffic_kmh == 65.0f && e[2].traffic_corner == 0.8f && e[0].traffic_kmh == 0.0f);
}

TEST(mod_events_series) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[event]\ncourse = msr_a\nrace = msr_b, 4\nrace = msr_c\nlaps = 2\ngoal = points\npoints = 14\n"
        "[event]\ncourse = msr_a\nrace = msr_b\ngoal = time\ntime = 4:33\n"
        "[event]\ncourse = msr_a\nrace = msr_b\nrace = msr_c\nopponents = ka_01:0\n"
        "[event]\ncourse = msr_a\nrace = msr_b\ngoal = lap\ntime = 30\n"
        "[event]\ncourse = msr_a\ngoal = points\n"
        "[event]\ncourse = msr_a\nrace = msr_b, 0\n",
        "events/series.ini", &warnings);
    CHECK(l);
    if (!l) return;
    CHECK(warnings.size() == 3); // (a lap goal over races, points without points, 0 laps)
    CHECK(l->chapters.size() == 1 && l->chapters[0].events.size() == 3);
    if (l->chapters[0].events.size() != 3) return;
    const auto& e = l->chapters[0].events;
    CHECK(e[0].goal == db::ModEvent::Goal::Points && e[0].points == 14 && e[0].laps == 2 && db::series_races(e[0]) == 3);
    CHECK(e[0].more.size() == 2 && e[0].more[0].course == "msr_b" && e[0].more[0].laps == 4 && e[0].more[1].laps == 2);
    CHECK(e[1].goal == db::ModEvent::Goal::Time && e[1].time_ms == 273000 && db::is_series(e[1]));
    CHECK(e[2].goal == db::ModEvent::Goal::Win && db::series_races(e[2]) == 3);
    // The points and the standings.
    CHECK(db::series_points(0) == 10 && db::series_points(5) == 1 && db::series_points(6) == 0);
    using S = db::SeriesState;
    CHECK(db::series_state(e[0], {14, 20}, 1, 6) == S::Won);   // (the points reached)
    CHECK(db::series_state(e[0], {3, 20}, 1, 6) == S::Lost);   // (13 at best)
    CHECK(db::series_state(e[0], {4, 20}, 1, 6) == S::Open);
    db::ModEvent t = e[0]; // (the player's target points, not the event's)
    t.target_points = 20;
    CHECK(db::series_state(t, {14, 20}, 1, 6) == S::Open && db::series_state(t, {20, 0}, 1, 6) == S::Won);
    // The most points, one on one over three races: two wins decide it.
    CHECK(db::series_state(e[2], {20, 12}, 1, 2) == S::Won);
    CHECK(db::series_state(e[2], {16, 16}, 1, 2) == S::Open);
    CHECK(db::series_state(e[2], {12, 20}, 1, 2) == S::Lost);
    CHECK(db::series_state(e[2], {26, 22}, 0, 2) == S::Won);
    CHECK(db::series_state(e[2], {22, 22}, 0, 2) == S::Lost); // (a tie is not a win)
}

TEST(mod_events_front_page) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[events]\ntitle = Street Racing\ntitle_menu = yes\nfront_picture = front/title.png\nfront_music = front/menu.wav\nmenu_music = front/list.wav\n"
        "front_text = PRESS START BUTTON\nfront_font = front/font.ini\nfront_text_y = 378\nfront_text_blink = 1.33, 0.67, 0.25\nfront_text_after = 0.75\nfront_text_grey = 0.75\nfront_text_shadow = 3, 3, 0.7\n"
        "[event]\ncourse = msr_a\n",
        "events/front.ini", &warnings);
    CHECK(l && warnings.empty());
    if (!l) return;
    CHECK(l->title_menu && l->front_picture == "front/title.png" && l->front_music == "front/menu.wav" && l->menu_music == "front/list.wav");
    CHECK(l->front_text == "PRESS START BUTTON" && l->front_font == "front/font.ini" && l->front_text_y == 378);
    CHECK(l->front_text_on > 1.32f && l->front_text_on < 1.34f && l->front_text_off > 0.66f && l->front_text_off < 0.68f);
    CHECK(l->front_text_lead > 0.24f && l->front_text_lead < 0.26f && l->front_text_after > 0.74f && l->front_text_after < 0.76f);
    CHECK(l->front_text_grey > 0.74f && l->front_text_grey < 0.76f && l->front_text_shadow_x == 3 && l->front_text_shadow_y == 3);
    CHECK(l->front_text_shadow_a > 0.69f && l->front_text_shadow_a < 0.71f);
    const std::optional<db::ModEventList> h = db::parse_mod_events(
        "[home]\npicture = front/home.png\ndim = 0.65\nitem_scale = 0.7\nitem_y = 201\n"
        "item_color = 192, 192, 192\nitem_shadow = 2, 2, 0.85\ncursor_stretch = 2, 13, -3, 8\n"
        "cursor_backing = 0, 0, 0, 0.36\ncursor_layer = 128, 0, 0, 0.8, -60, 59, -25, 24\n"
        "cursor_layer = item, 0.1, -100, 99, -75, 74\ncursor_layer = 1, 2, 3\ncursor_stretch = 5, 1, 0, 0\n"
        "help_delay = 0.5\nhelp_fade = 0.5\nhelp_shadow = 2, 2, 0.5\n"
        "[home_item]\nlabel = STREET RACING\nopens = events\nhelp = The career.\n"
        "[home_item]\nlabel = NOWHERE\nopens = moon\n"
        "[home_item]\nlabel = QUIT\nopens = back\n[event]\ncourse = msr_a\n",
        "events/h.ini", &warnings);
    CHECK(h && h->home && h->home->items.size() == 2 && h->home->dim > 0.64f && h->home->item_y == 201);
    if (h && h->home) CHECK(h->home->items[0].opens == "events" && h->home->items[1].label == "QUIT");
    if (h && h->home) {
        const db::ModEventList::Home& m = *h->home;
        CHECK(m.item_color && m.item_color->r > 0.75f && m.item_color->r < 0.76f && m.shadow_x == 2 && m.shadow_a > 0.84f);
        CHECK(m.stretch.w_lo == 2 && m.stretch.w_hi == 13 && m.stretch.h_lo == -3 && m.stretch.h_hi == 8);
        CHECK(m.backing && m.backing->a > 0.35f && m.backing->r == 0);
        CHECK(m.help_delay == 0.5f && m.help_fade == 0.5f && m.help_shadow_x == 2 && m.help_shadow_a == 0.5f);
        CHECK(m.layers.size() == 2 && m.layers[0].r > 0.5f && m.layers[0].w_lo == -60 && m.layers[0].h_hi == 24);
        if (m.layers.size() == 2) CHECK(m.layers[1].item_color && m.layers[1].a > 0.09f && m.layers[1].w_hi == 99 && m.layers[1].h_lo == -75);
    }
    warnings.clear();
    const std::optional<db::ModEventList> m = db::parse_mod_events("[events]\ntitle_menu = maybe\n[event]\ncourse = msr_a\n", "events/x.ini", &warnings);
    CHECK(m && !m->title_menu && warnings.size() == 1);
}

TEST(mod_events_kudos_style_rules) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[kudos]\nslide_levels = 1, 3, 7\nslide_rate = 2.5\ncar_points = 5\nwall_hit = 1.5\npop_picture = front/k.png\npop_slide = Yes!\n"
        "[kudos]\nslide_levels = 3, 1\n[event]\ncourse = msr_a\n",
        "events/s.ini", &warnings);
    CHECK(l && l->kudos);
    if (!l || !l->kudos) return;
    CHECK(l->kudos->slide_levels.size() == 3 && l->kudos->slide_levels[2] == 7.0f && l->kudos->slide_rate == 2.5f);
    CHECK(l->kudos->car_points == 5 && l->kudos->wall_hit == 1.5f && l->kudos->hard_points == 2);
    CHECK(l->kudos->pop_picture == "front/k.png" && l->kudos->pop_slide == "Yes!" && l->kudos->pop_hit.empty());
    CHECK(warnings.size() == 1); // the falling levels
}

TEST(mod_events_utc) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[event]\ncourse = msr_a\nutc = -8\n[event]\ncourse = msr_b\nutc = 5.5\n[event]\ncourse = msr_c\nutc = 40\n", "events/u.ini", &warnings);
    CHECK(l && l->chapters.size() == 1 && l->chapters[0].events.size() == 3);
    if (!l || l->chapters.empty() || l->chapters[0].events.size() != 3) return;
    CHECK(l->chapters[0].events[0].utc == -8.0f && l->chapters[0].events[1].utc == 5.5f && l->chapters[0].events[2].utc == 99.0f);
    CHECK(warnings.size() == 1); // 40
}

TEST(mod_events_overtake) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[event]\nid = c1\ncourse = msr_a\ngoal = overtake\ncars = 7\nmax_cars = 18\ntime = 2:10\nlaps = 99\nopponents = ka_01:0, ka_01:1\ntraffic = 65\n"
        "[event]\nid = c2\ncourse = msr_a\ngoal = overtake\ntime = 2:10\nopponents = ka_01:0\n"  // (no cars: left out)
        "[event]\nid = c3\ncourse = msr_a\ngoal = overtake\ncars = 5\ntime = 1:00\nopponents = ka_01:0\n", // (max_cars: cars + 10)
        "events/ch.ini", &warnings);
    CHECK(l && warnings.size() == 1);
    if (!l || l->chapters.empty() || l->chapters[0].events.size() != 2) return;
    const db::ModEvent& e = l->chapters[0].events[0];
    CHECK(e.goal == db::ModEvent::Goal::Overtake && e.cars == 7 && e.max_cars == 18 && e.time_ms == 130000 && e.laps == 99);
    CHECK(l->chapters[0].events[1].max_cars == 15);
    // Kudos: S 1 at the event's cars, 2 at its most; 50 S(made) + 50 S(target), times 1 + 0.5 (step 1: times 1).
    const db::ModEventList::Kudos k;
    db::ModEvent m = e;
    m.step = 1;
    db::KudosRace r;
    r.finished = r.won = true, r.cpf = 1, r.overtakes = 18, r.target_cars = 7;
    CHECK(std::fabs(db::event_kudos_parts(k, m, r).skill - 225.0f) < 0.01f);
    r.overtakes = 15; // (1 + 8/11 cut to 1.7)
    CHECK(std::fabs(db::event_kudos_parts(k, m, r).skill - 202.5f) < 0.01f);
}

TEST(mod_events_kudos_races) {
    const db::ModEventList::Kudos k; // (the game's own figures, the defaults)
    db::ModEvent e;
    e.goal = db::ModEvent::Goal::Win, e.laps = 3, e.step = 0;
    // A street race of 3 opponents won, even cars (G 0.5): 50 + 50, times 1 + 0.4 + 8 x 0.6 / 11, times 0.96; clean 20 x 0.96.
    db::KudosRace r;
    r.finished = r.won = true, r.cpf = 1, r.opponents = 3, r.opponents_cpf = 1, r.place = 0;
    db::KudosParts p = db::event_kudos_parts(k, e, r);
    CHECK(std::fabs(p.skill - 176.2f) < 0.01f && std::fabs(p.penalty - 19.1f) < 0.01f && std::fabs(p.total - 195.3f) < 0.01f);
    // Third of four: its place scores a third.
    r.place = 2;
    CHECK(std::fabs(db::event_kudos_parts(k, e, r).skill - 114.5f) < 0.01f);
    // The target third, not first: its part scores a third too (the place's and the target's, each 50 x 1/3).
    r.target_place = 3;
    CHECK(std::fabs(db::event_kudos_parts(k, e, r).skill - 52.9f) < 0.2f);
    r.target_place = 1;
    // Stronger opponents (CPF 2 against 1.2): G 0.52, the first place's score still cut to 1.
    r.place = 0, r.cpf = 1.2f, r.opponents_cpf = 2;
    CHECK(db::event_kudos_parts(k, e, r).skill > 176.0f);
    // One on one won by 6 s (60 tenths: the root 1): 50 x 2 x 2G, times 1 + 0.1 + 4 x 0.1 / 9 (5 laps).
    e.laps = 5;
    r.cpf = 1, r.opponents = 1, r.opponents_cpf = 1, r.margin_tenths = 60;
    CHECK(std::fabs(db::event_kudos_parts(k, e, r).skill - 109.8f) < 0.01f);
    // The same after giving the opponent a 6 s head start and crossing the line together: the head start counts as margin.
    r.margin_tenths = 0, r.head_start_s = 6;
    CHECK(std::fabs(db::event_kudos_parts(k, e, r).skill - 109.8f) < 0.01f);
    // A 6 s head start taken (the player's) and a 6 s win: no margin left, the root 0.
    r.margin_tenths = 60, r.head_start_s = -6;
    CHECK(db::event_kudos_parts(k, e, r).skill < 109.8f / 2 + 0.1f);
    r.head_start_s = 0;
    // A series of two races to 12 points, 16 made, 5 opponents: (16 - 12) / (20 - 12) x 0.5 = 0.2, x 50, times 2.0 (6 laps
    // x 5 opponents: the most), times 0.96.
    e.goal = db::ModEvent::Goal::Points, e.laps = 3, e.points = 12;
    e.more.push_back({"msr_b", 3});
    r.opponents = 5, r.points = 16;
    CHECK(std::fabs(db::event_kudos_parts(k, e, r).skill - 19.1f) < 0.01f);
    // The target 16 points, not 12: its part scores 0.2 too (twice the first figure).
    r.target_points = 16;
    CHECK(std::fabs(db::event_kudos_parts(k, e, r).skill - 38.4f) < 0.2f);
    r.target_points = 0;
    // Lost: the lost figure.
    r.won = false;
    CHECK(db::event_kudos(k, e, r) == -25.0f);
}

TEST(mod_events_results_page) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[results_page]\ntitle = Result\nskill = + SKILL\ncount_x = 300\nrate = 10\nmark_scale = 0\nnope = 1\nchapter_won = DONE\n[event]\ncourse = msr_a\n",
        "events/r.ini", &warnings);
    CHECK(l && l->results_page);
    if (!l || !l->results_page) return;
    const db::ModEventList::ResultsPage& p = *l->results_page;
    CHECK(p.title == "Result" && p.skill == "+ SKILL" && p.style == "Style" && p.count_x == 300 && p.next_y == 351 && p.rate == 10.0f);
    CHECK(p.mark_scale == 0.8f);
    CHECK(p.chapter_won == "DONE" && p.chapter_next == "The next chapter is open");
    CHECK(warnings.size() == 2); // mark_scale 0, nope
}

TEST(mod_events_jokers) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[kudos]\njokers_every = 1000\njokers_first = 0\njokers_max = 5\njokers_max = 2.5\n[setup_page]\nplay_joker = PLAY\n"
        "[event]\ncourse = msr_a\n",
        "events/j.ini", &warnings);
    CHECK(l && l->kudos && l->setup_page);
    if (!l || !l->kudos || !l->setup_page) return;
    const db::ModEventList::Kudos& k = *l->kudos;
    CHECK(k.jokers_every == 1000.0f && k.jokers_first == 0 && k.jokers_max == 5);
    CHECK(l->setup_page->play_joker == "PLAY" && l->setup_page->joker_played == "JOKER PLAYED");
    CHECK(warnings.size() == 1); // jokers_max 2.5
    // None kept: the first held, the next at the first step; 2,500 Kudos bring two, the next at 3,000.
    db::Jokers j = db::parse_jokers(k, "");
    CHECK(j.held == 0 && j.next == 0);
    CHECK(db::give_jokers(k, j, 999) == 0 && j.next == 1000.0f);
    CHECK(db::give_jokers(k, j, 2500) == 2 && j.held == 2 && j.next == 3000.0f);
    // At the most held the next stays where it is: one spent, the next race brings it back.
    j.held = 5;
    CHECK(db::give_jokers(k, j, 3500) == 0 && j.next == 3000.0f);
    --j.held;
    CHECK(db::give_jokers(k, j, 3500) == 1 && j.held == 5 && j.next == 4000.0f);
    // Kept and read back.
    const db::Jokers back = db::parse_jokers(k, db::jokers_text(j));
    CHECK(back.held == 5 && back.next == 4000.0f);
    // A joker doubles every part, a loss too.
    const db::KudosParts p = db::with_joker({21.6f, 17.2f, -4.6f, 34.2f});
    CHECK(p.skill == 43.2f && p.style == 34.4f && p.penalty == -9.2f && p.total == 68.4f);
    CHECK(db::with_joker({0, 0, 0, -25}).total == -50.0f);
}

TEST(mod_events_outcome_and_setup_keys) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[outcome_page]\ntitle = Result\nfailed = Missed\nlabel_y = 230\nvalue_scale = 1.1\nbox_alpha = 30\nplace_line = Target Position -\nrace_box_y = 210\nrace_row_step = 33\n"
        "[setup_page]\nunit_scale = 0.75\njokers_step = 17\njoker_dim = 0.12\njoker_picture = front/kinds/joker.png\nhead_start = Head\nhead_most = 30\ntarget_place = TP\nopp_step_y = 33\n"
        "[event]\ncourse = msr_a\n",
        "events/o.ini", &warnings);
    CHECK(l && l->outcome_page && l->setup_page);
    if (!l || !l->outcome_page || !l->setup_page) return;
    CHECK(l->outcome_page->title == "Result" && l->outcome_page->failed == "Missed" && l->outcome_page->won == "Target beaten");
    CHECK(l->outcome_page->label_y == 230 && l->outcome_page->value_scale == 1.1f && l->outcome_page->box_alpha == 0.6f);
    CHECK(l->outcome_page->place_line == "Target Position -" && l->outcome_page->race_box_y == 210 && l->outcome_page->race_row_step == 33.0f);
    CHECK(l->outcome_page->pos == "Pos" && l->outcome_page->place_suffixes == "st, nd, rd, th");
    CHECK(l->setup_page->unit_scale == 0.75f && l->setup_page->jokers_step == 17 && l->setup_page->joker_dim == 0.12f);
    CHECK(l->setup_page->joker_picture == "front/kinds/joker.png");
    CHECK(l->setup_page->head_start == "Head" && l->setup_page->head_most == 30 && l->setup_page->unit_one == "Sec");
    CHECK(l->setup_page->target_place == "TP" && l->setup_page->opp_step_y == 33.0f && l->setup_page->opp_cpf_x == 487.0f);
    CHECK(warnings.size() == 1); // box_alpha 30
}

TEST(mod_events_race_hud) {
    std::vector<std::string> warnings;
    const std::optional<db::ModEventList> l = db::parse_mod_events(
        "[race_hud]\ndial = front/hud/dial.png\nlap = LAP %dof%d\ngears = 1ST, 2ND\ndial_x = 482\npivot_x = 68.5\nred_value = x\nnope = 1\n"
        "pause_title = ALL STOP\npause_reset = RESET\npause_y = 170\nkudos = K\nkudos_y = 90\nsplit_logo = front/hud/l.png\nsplit_y = 130\nlogo_full = 2\nmap_scale = 0.2\nmap = 0\nyour_best = YB\nfinish = DONE\ncountdown_x = 560\npause_music = I.C.E.\nsong_next = SEEK NEXT\nplace_x = 21\nplace_suffixes = ST, ND, RD, TH\n"
        "[event]\ncourse = msr_a\n",
        "events/h.ini", &warnings);
    CHECK(l && l->race_hud);
    if (!l || !l->race_hud) return;
    const db::ModRaceHud& h = *l->race_hud;
    CHECK(h.dial == "front/hud/dial.png" && h.lap == "LAP %dof%d" && h.gears == "1ST, 2ND");
    CHECK(h.dial_x == 482.0f && h.pivot_x == 68.5f && h.red_value == 62.0f);
    CHECK(h.pause_title == "ALL STOP" && h.pause_reset == "RESET" && h.pause_quit == "QUIT RACE" && h.pause_y == 170.0f);
    CHECK(h.kudos == "K" && h.kudos_y == 90.0f && h.kudos_value_y == 112.0f);
    CHECK(h.split_logo == "front/hud/l.png" && h.split_y == 130.0f && h.logo_full == 2.0f && h.split_hold == 4.0f);
    CHECK(h.map_scale == 0.2f && h.map == 0.0f && h.map_x == 32.3f);
    CHECK(h.your_best == "YB" && h.finish == "DONE" && h.countdown_x == 560.0f && h.fastest_lap == "Fastest Lap" && h.finish_hold == 5.0f);
    CHECK(h.pause_music == "I.C.E." && h.song_next == "SEEK NEXT" && h.pause_camera == "CAMERA" && h.muted == "MUTED");
    CHECK(h.place_x == 21.0f && h.place_suffixes == "ST, ND, RD, TH" && h.map_x_place == 97.8f && h.place == 1.0f);
    CHECK(warnings.size() == 2); // red_value x, nope
}
