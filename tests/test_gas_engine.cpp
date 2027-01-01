// The full engine of a live engine sound (ours): the gas in the pipes, its parts from a mod's file, the thread that keeps
// ahead of the loudspeaker, and the live sound with it. A made-up engine: no disc, no audio device.

#include "test_framework.h"

#include "gt4r/audio/car_sound.h"
#include "gt4r/audio/engine_synth/gas_player.h"
#include "gt4r/audio/live_engine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <thread>
#include <vector>

using namespace gt4r;
using namespace gt4r::audio;
using namespace gt4r::audio::engine_synth;

namespace {

const char* const kPlain = R"(live engine sound 1
angles = 0 540 180 360
displacement = 2
level = 0.15
level_rpm = 7000
)";
const char* const kParts = R"(gas_cylinder = 0.086 0.086 0.145 10
gas_fires = 0 540 180 360
gas_exhaust_valves = 50 12 0.009 0.029 0.00065
gas_intake_valves = 10 50 0.009 0.033 0.00085
gas_exhaust_cam = 240 0.1 200 1 100 7 0 9
gas_valve_flow = 0 0 0.1 0.45 0.35 1
gas_spark = 1000 10 6000 34
gas_port = 0.08 0.032 0.04
gas_tubes = 0.038 0.3 0.28 0.26 0.3
gas_exhaust_1 = cone 0.08 0.078 0.05
gas_exhaust_2 = catalyst 0.12 0.1
gas_exhaust_3 = pipe 1 0.05
gas_exhaust_4 = box 0.004
gas_exhaust_5 = perforated 0.3 0.05 0.12
gas_exhaust_6 = pipe 0.4 0.05
gas_intake = 0.33 0.04 0.002 0.06 0.006
gas_idle = 0.03 -10
gas_rush = 0.7
gas_idle_uneven = 6 0.12
gas_uneven = 0.8 0.01
gas_level = 0.2
gas_volume = 1.5
gas_intake_volume = 0.4
)";

double rms(const std::vector<float>& x, size_t from = 0) {
    double sum = 0;
    for (size_t k = from; k < x.size(); ++k) sum += double(x[k]) * x[k];
    return std::sqrt(sum / double(x.size() - from));
}

std::vector<float> steady(GasEngine& e, double rpm, double throttle, int n, bool fuel = true) {
    std::vector<float> x(size_t(n), 0.0f);
    e.run(x.data(), nullptr, n, rpm, throttle, fuel);
    return x;
}

} // namespace

TEST(gas_engine_runs) {
    GasEngine e;
    e.set_revs(4000, 1);
    steady(e, 4000, 1, 12000);
    const std::vector<float> open = steady(e, 4000, 1, 12000);
    const double torque = e.torque();
    // A two-liter four gives its 150 to 220 Nm in the cylinders, and is some 110 to 140 dB loud a meter from an open pipe.
    CHECK(torque > 120 && torque < 260);
    CHECK(rms(open) > 6 && rms(open) < 200);
    CHECK(std::all_of(open.begin(), open.end(), [](float v) { return std::isfinite(v); }));
    // With the throttle shut and the fuel cut the engine is pushed, and far quieter.
    steady(e, 4000, 0, 12000, false);
    const std::vector<float> shut = steady(e, 4000, 0, 12000, false);
    CHECK(e.torque() < 0 && rms(shut) < 0.4 * rms(open));
    // The idle is smooth: where a cylinder's pressure comes near the pipe's, nothing jumps, nor where a sample takes another step.
    for (const GasDetail detail : {GasDetail::Full, GasDetail::Light}) {
        e.build(GasPlayer::at_detail({}, detail));
        std::vector<float> idle(48000);
        e.set_revs(900, 0.03);
        e.run(idle.data(), nullptr, 48000, 900, 0.03, true, true);
        e.run(idle.data(), nullptr, 48000, 900, 0.03, true, true);
        float most = 0;
        for (size_t k = 2; k < idle.size(); ++k) most = std::max(most, std::fabs(idle[k] - 2 * idle[k - 1] + idle[k - 2]));
        CHECK(rms(idle) > 0.3 && most < 0.115 * rms(idle));
    }
}

TEST(gas_engine_alike_on_every_processor) {
    // The wide passes and the plain ones: the same sound but for the last digits.
    const RowWork* wide = row_work_avx2();
    if (!wide || &best_row_work() != wide) return;
    GasEngine a, b;
    a.use(row_work_base()), b.use(*wide);
    a.set_revs(3000, 1), b.set_revs(3000, 1);
    const std::vector<float> x = steady(a, 3300, 1, 6000), y = steady(b, 3300, 1, 6000);
    std::vector<float> off(x.size());
    for (size_t k = 0; k < x.size(); ++k) off[k] = x[k] - y[k];
    CHECK(rms(off) < 0.02 * rms(x));
}

TEST(gas_engine_perforated_walls) {
    // A still pipe with a shell round some of its slices: gas goes over until both sides are level, and none is lost. What lies
    // beside the stretch stays as it is, and one slice at a time gives what several do.
    auto row = std::make_unique<Row>();
    for (const RowWork* work : {&row_work_base(), &best_row_work()}) {
        Row& x = *row;
        x.gamma = 1.33f, x.clear(), x.count = 40;
        for (int i = 0; i < 40; ++i) x.density[i] = 0.5f, x.inverse[i] = 2, x.energy[i] = (i == 12 ? 160000.0f : 101325.0f) / 0.33f, x.wall[i] = 101325.0f / (0.5f * 287.0f);
        for (int i = 10; i < 13; ++i) x.seep[i] = 0.1f, x.beside[i] = 0.25f, x.shell_d[i] = 0.5f, x.shell_e[i] = 101325.0f / 0.33f;
        const float all = x.density[12] + x.shell_d[12] / 0.25f;
        for (int n = 0; n < 4000; ++n) work->shells(x, 10, 13, 1e-5f);
        CHECK(std::abs(x.density[12] + x.shell_d[12] / 0.25f - all) < 2e-3f * all && x.density[12] < 0.49f);
        CHECK(std::abs(x.energy[12] - x.shell_e[12]) < 1e-3f * x.energy[12] && std::abs(x.energy[10] * 0.33f - 101325.0f) < 50);
        CHECK(std::abs(x.inverse[12] * x.density[12] - 1) < 1e-5f && x.density[13] == 0.5f && x.density[19] == 0.5f && x.energy[14] == 101325.0f / 0.33f);
    }
}

TEST(gas_engine_rush) {
    // The rush of the gas: much at full throttle, little at the idle.
    EngineParts p;
    p.exhaust = {{EngineParts::Piece::Cone, 0.08, 0.078, 0.05}, {EngineParts::Piece::Pipe, 1, 0.05, 0}, {EngineParts::Piece::Perforated, 0.3, 0.05, 0.12},
                 {EngineParts::Piece::Box, 0.004, 0, 0}, {EngineParts::Piece::Pipe, 0.4, 0.042, 0}};
    EngineParts q = p;
    q.rush = 1;
    const auto apart = [&](double rpm, double throttle) {
        GasEngine a, b;
        a.build(p), b.build(q), a.set_revs(rpm, throttle), b.set_revs(rpm, throttle);
        steady(a, rpm, throttle, 9600), steady(b, rpm, throttle, 9600);
        const std::vector<float> x = steady(a, rpm, throttle, 9600), y = steady(b, rpm, throttle, 9600);
        std::vector<float> off(x.size());
        for (size_t k = 0; k < x.size(); ++k) off[k] = y[k] - x[k];
        return rms(off);
    };
    const double full = apart(6000, 1), idle = apart(900, 0.03);
    CHECK(full > 0.1 && full < 4 && idle < 0.1 * full);
}

TEST(gas_engine_uneven_idle) {
    // Firings that differ: an idle does not repeat itself, the full throttle stays as it was, and no burn is so short that it cracks.
    const auto corner = [](const std::vector<float>& x) {
        float most = 0;
        for (size_t k = 2; k < x.size(); ++k) most = std::max(most, std::fabs(x[k] - 2 * x[k - 1] + x[k - 2]));
        return most / rms(x);
    };
    const auto apart = [](const std::vector<float>& x, size_t cycle) { // one cycle less the next
        std::vector<float> off(x.size() - cycle);
        for (size_t k = 0; k < off.size(); ++k) off[k] = x[k + cycle] - x[k];
        return rms(off) / rms(x);
    };
    EngineParts p, q;
    q.idle_burn = 6, q.idle_charge = 0.2;
    std::vector<float> x[2][2];
    for (const bool uneven : {false, true}) {
        GasEngine e;
        e.build(uneven ? q : p);
        for (const bool full : {false, true}) {
            const double rpm = full ? 6000 : 900, open = full ? 1 : 0.02;
            std::vector<float>& to = x[uneven][full];
            to.resize(96000);
            e.set_revs(rpm, open);
            e.run(to.data(), nullptr, 48000, rpm, open, true, !full);
            e.run(to.data(), nullptr, 96000, rpm, open, true, !full);
        }
    }
    CHECK(apart(x[1][0], 6400) > 3 * apart(x[0][0], 6400));
    CHECK(corner(x[1][0]) < 2 * corner(x[0][0]) && corner(x[1][1]) < 1.3f * corner(x[0][1]));
}

TEST(gas_engine_parts_in_a_file) {
    std::string why;
    const auto plain = parse_live_engine(kPlain, &why);
    CHECK(plain && !plain->gas);
    const auto full = parse_live_engine(std::string(kPlain) + kParts, &why);
    CHECK(full && full->gas);
    if (!full || !full->gas) return;
    const EngineParts& p = *full->gas;
    CHECK(p.bore == 0.086 && p.rod == 0.145 && p.compression == 10 && p.fires[1] == 540 && p.exhaust_valve == 0.029 && p.intake_flow == 0.00085);
    CHECK(p.exhaust_cam.size() == 4 && p.exhaust_cam[1].x == 200 && p.exhaust_cam[3].y == 9 && p.valve_flow.size() == 3 && p.spark[1].y == 34);
    CHECK(p.tube_width == 0.038 && p.tube[2] == 0.26 && p.exhaust.size() == 6 && p.idle_throttle == 0.03 && p.idle_spark == -10 && p.uneven_burn == 0.8 && p.rush == 0.7 && p.idle_burn == 6 && p.idle_charge == 0.12);
    CHECK(p.exhaust[0].kind == EngineParts::Piece::Cone && p.exhaust[0].to == 0.05 && p.exhaust[3].kind == EngineParts::Piece::Box && p.exhaust[3].length == 0.004);
    CHECK(p.exhaust[4].kind == EngineParts::Piece::Perforated && p.exhaust[4].to == 0.12);
    CHECK(full->gas_level == 0.2 && full->gas_volume == 1.5 && full->gas_intake == 0.4);
    // It runs, silencer and all.
    GasEngine e;
    e.build(p);
    e.set_revs(3000, 1);
    steady(e, 3000, 1, 9000);
    const std::vector<float> x = steady(e, 3000, 1, 6000);
    CHECK(rms(x) > 0.1 && rms(x) < 200);

    // Lines that do not read, or do not make an engine.
    const auto bad = [&](const std::string& line) { return !parse_live_engine(std::string(kPlain) + line + "\n", &why) && why.find("gas_") != std::string::npos; };
    CHECK(bad("gas_cylinder = 0.086 0.086 0.145") && bad("gas_cylinder = 0.086 0.086 0.05 10") && bad("gas_cylinder = 0.086 0.086 0.145 -1"));
    CHECK(bad("gas_exhaust_cam = 240 1 200 2") && bad("gas_exhaust_cam = 200 1 240 2 0 9") && bad("gas_exhaust_cam = 240 1 200 2 10 9"));
    CHECK(bad("gas_spark = 6000 34 1000 10 900 3") && bad("gas_exhaust_1 = hose 1 0.05") && bad("gas_exhaust_1 = pipe 1") && bad("gas_exhaust_1 = box 0.004"));
    CHECK(bad("gas_exhaust_1 = perforated 0.3 0.05 0.04") && bad("gas_fires = 0 540 180 720") && bad("gas_exhaust_1 = pipe 8 0.05\ngas_exhaust_2 = pipe 8 0.05"));
    CHECK(bad("gas_exhaust_1 = pipe 1 0.05\ngas_exhaust_2 = box 0.004") && bad("gas_idle = 0.03"));
    CHECK(!parse_live_engine("live engine sound 1\nangles = 0 360\ngas_level = 1\n", &why)); // (four cylinders alone)
    // Another turbine kit than the one the file is for: the full engine has no turbo.
    CHECK(with_turbine_kit(*full, 0, 0).gas && !with_turbine_kit(*full, 0, 8).gas);
}

TEST(gas_engine_in_the_live_sound) {
    std::string why;
    const auto plain = parse_live_engine(kPlain, &why), full = parse_live_engine(std::string(kPlain) + kParts, &why);
    CHECK(plain && full);
    if (!plain || !full) return;
    CarSoundState car;
    car.idle_rpm = 900, car.rev_limit = 7000, car.torque_full = 180, car.torque_friction = 60;
    const auto play = [&](LiveEngine& live, GasDetail detail, float exhaust = 1) {
        LiveMix mix;
        mix.gas = detail, mix.exhaust = exhaust;
        live.set_mix(mix);
        std::vector<float> all, x(1600);
        for (int step = 0; step < 24; ++step) {
            car.rpm = 2000 + 100.0f * float(step), car.engine_throttle = car.throttle = 1;
            live.drive(live_drive(car));
            live.set(live_running(car), {1, 0, 0, 0});
            live.render(x.data(), 800);
            for (int k = 0; k < 800; ++k) all.push_back(x[size_t(2 * k)]);
        }
        return all;
    };
    // Off, or a file without the parts: the sound is the other one, sample by sample, whatever is asked for.
    LiveEngine a(*plain, true), b(*full, true), c(*plain, true), d(*full, true), e(*full, true);
    const std::vector<float> without = play(a, GasDetail::Off), off = play(b, GasDetail::Off), none = play(c, GasDetail::Full);
    CHECK(without == off && without == none && !c.gas_state());
    // On: another sound, whose exhaust follows its own volume.
    const std::vector<float> on = play(d, GasDetail::Full), light = play(e, GasDetail::Light);
    CHECK(on != without && on != light && rms(on, 9600) > 0.02 && rms(light, 9600) > 0.02);
    CHECK(d.gas_state() && d.gas_state()->detail == GasDetail::Full && d.gas_state()->gaps == 0 && e.gas_state()->detail == GasDetail::Light);
    // The counter's figures: the engine that runs, and the simple one's own cost when that plays.
    CHECK(d.load().engine == GasDetail::Full && d.load().asked == GasDetail::Full && d.load().breaks == 0);
    CHECK(b.load().engine == GasDetail::Off && b.load().asked == GasDetail::Off);
    play(a, GasDetail::Off), play(a, GasDetail::Off);
    CHECK(a.load().cost > 0 && a.load().cost < 1);
    using Load = LiveEngine::Load;
    CHECK(sound_load_text(Load{GasDetail::Full, GasDetail::Full, 0.352f, 0}) == "Sound CPU 35% | Full | 0 breaks");
    CHECK(sound_load_text(Load{GasDetail::Light, GasDetail::Full, 0.27f, 1}) == "Sound CPU 27% | Light (Full too slow) | 1 break");
    CHECK(sound_load_text(Load{GasDetail::Off, GasDetail::Light, 0.02f, 5}) == "Sound CPU 2% | Simple (Light too slow) | 5 breaks");
    CHECK(sound_load_text(Load{GasDetail::Off, GasDetail::Off, 0.02f, 0}) == "Sound CPU 2% | Simple");
    CHECK(sound_load_text(std::nullopt) == "Sound: the game's own");
    play(d, GasDetail::Full, 0);
    CHECK(rms(play(d, GasDetail::Full, 0)) < 1e-6);

    // The reverb: none of the open road's (0.125), and in a tunnel what it adds to that; left with none, it comes back empty.
    const auto echoed = [&](std::initializer_list<s16> depths) {
        LiveEngine live(*full, true);
        std::vector<float> all;
        for (const s16 depth : depths) {
            live.set_reverb(gt3r::SpuReverb::StudioC, depth);
            const std::vector<float> x = play(live, GasDetail::Full);
            all.insert(all.end(), x.begin(), x.end());
        }
        return all;
    };
    const std::vector<float> dry = echoed({0, 0, 0}), road = echoed({4095, 4095, 4095}), tunnel = echoed({16383, 4095, 4095});
    CHECK(dry == road && dry != tunnel);
    CHECK(std::equal(dry.end() - 19200, dry.end(), tunnel.end() - 19200));

    // The throttle plate stays open through a cut of the fuel, and shuts in a gear change.
    car.rpm = 6900, car.engine_throttle = 0.8f, car.fuel_cut = true;
    GasPlayer::Drive g = live_drive(car);
    CHECK(!g.fuel && std::abs(g.plate - 0.8) < 1e-6 && g.rpm == 6900 && g.idle == 900);
    car.fuel_cut = false, car.clutch = 3;
    g = live_drive(car);
    CHECK(!g.fuel && g.plate == 0);
}

TEST(gas_engine_ahead_on_its_thread) {
    EngineParts parts;
    parts.exhaust = {{EngineParts::Piece::Cone, 0.08, 0.078, 0.05}, {EngineParts::Piece::Pipe, 0.5, 0.05, 0}};
    parts.slice = 0.04, parts.intake_slice = 0.05; // (a coarse engine, so that a slow machine keeps up)
    GasPlayer player(parts, false);
    std::vector<float> x(128), y(128);
    CHECK(!player.heard());
    player.read(x.data(), y.data(), 128);
    CHECK(rms(x) == 0 && player.state().gaps == 0);
    player.set({3000, 1, 900, true}, 800);
    player.set_detail(GasDetail::Full);
    CHECK(player.heard());
    // The sound comes once enough is in hand.
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    double most = 0;
    while (most < 0.02 && std::chrono::steady_clock::now() < until) {
        player.read(x.data(), y.data(), 128);
        most = std::max(most, rms(x));
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(most >= 0.02);
    // Asked for more at once than is ever in hand, the sound runs out each time: the engine goes to the light one, then
    // gives up, and a change of the setting starts it anew.
    std::vector<float> much(16384), beside(16384);
    bool light = false;
    while (player.heard() && std::chrono::steady_clock::now() < until) {
        player.read(x.data(), y.data(), 128);
        if (rms(x) < 1e-3) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        else player.read(much.data(), beside.data(), int(much.size()));
        light = light || player.state().detail == GasDetail::Light;
    }
    CHECK(light && !player.heard() && player.state().gave_up && player.state().gaps >= 10);
    player.set_detail(GasDetail::Light);
    CHECK(player.heard() && !player.state().gave_up);
}

TEST(gas_engine_keeps_its_fuel_for_a_moment) {
    // The throttle shut over the idle: the cylinders go on firing for a fifth of a second, so that a throttle that opens and
    // shuts many times a second (the AI's, a traction control's) does not make holes in the sound.
    const auto quietest = [](bool cut_at_once) {
        GasPlayer player(EngineParts{}, true);
        player.set_detail(GasDetail::Full);
        std::vector<float> x(800), y(800), all;
        for (int step = 0; step < 100; ++step) {
            const bool open = step < 40 || step % 12 >= 6;
            player.set({4500, open ? 1.0 : 0.0, 900, open || !cut_at_once}, 800);
            player.read(x.data(), y.data(), 800);
            if (step >= 52) all.push_back(float(rms(x)));
        }
        std::sort(all.begin(), all.end());
        return all[all.size() / 10];
    };
    const double held = quietest(false), at_once = quietest(true);
    CHECK(held > 1.5 * at_once);
}
