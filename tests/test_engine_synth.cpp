// The live engine sound's parts on made-up engines: no disc, no audio device. The figures are the same engines'
// in the sound's reference implementation, which the code here must follow sample by sample.

#include "test_framework.h"

#include "gt4r/audio/engine_synth/engine_voice.h"
#include "gt4r/audio/engine_synth/exhaust_pipe.h"
#include "gt4r/audio/engine_synth/gas_source.h"
#include "gt4r/audio/engine_synth/intake_pipes.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace gt4r::audio::engine_synth;

namespace {

// A pull from 1,000 rpm at full throttle, a lift with the fuel cut from 0.5 to 0.6 s, then 60 % throttle: 0.8 s.
std::vector<float> pull(GasSource& gas, GasSource::Step step) {
    std::vector<float> all(300 * 128);
    gas.set_vented(false);
    for (int block = 0; block < 300; block++) {
        const double t = block * 128 / 48000.0;
        step.charge = t < 0.5 ? 1 : t < 0.6 ? 0 : 0.6;
        step.fuel = !(t >= 0.5 && t < 0.6);
        step.rough = 0.2;
        step.uneven = 0.4;
        step.speed = 520;
        gas.run(all.data() + block * 128, 128, 1000 + 4500 * t, 1000 + 4500 * (t + 128 / 48000.0), step);
    }
    return all;
}

double rms(const std::vector<float>& x) {
    double sum = 0;
    for (float v : x) sum += double(v) * v;
    return std::sqrt(sum / double(x.size()));
}

bool near(double a, double b, double by = 1e-3) { return std::abs(a - b) <= by; }

const int kAt[] = {1000, 5000, 12000, 20000, 26000, 30000, 38000};

Layout four() {
    return {{0, 360, 180, 540}, {1, 1, 1, 1}, {1, 0.97, 1.02, 0.99}, {0.55, 0.6, 0.62, 0.58}, 2.6, 0.5, 0};
}

} // namespace

TEST(engine_synth_rng) {
    // The generator's first values for a seed, and a normal draw.
    Rng g(7);
    const double a = g.next(), b = g.next();
    CHECK(a >= 0 && a < 1 && b >= 0 && b < 1 && a != b);
    Rng h(7);
    CHECK(h.next() == a && h.next() == b);
    Rng zero(0), one(1);
    CHECK(zero.next() == one.next()); // (a seed of 0 counts as 1)
    double sum = 0, squares = 0;
    for (int i = 0; i < 20000; i++) {
        const double v = g.normal();
        sum += v, squares += v * v;
    }
    CHECK(near(sum / 20000, 0, 0.03) && near(squares / 20000, 1, 0.05));
}

TEST(engine_synth_gas_four) {
    Rng g(7);
    Build b;
    b.displacement = 2, b.compression = 10;
    GasSource gas(48000, four(), b, g);
    const auto x = pull(gas, {});
    CHECK(near(rms(x), 1.027114));
    const double want[] = {0.95752, 0.33577, 0.72107, 0.44868, 0.52212, 0.26893, 1.65863};
    for (int i = 0; i < 7; i++) CHECK(near(x[kAt[i]], want[i]));
    CHECK(gas.boost() == 0 && near(gas.shaft(), Shaft::kRest, 1e-12) && gas.cylinders() == 4 && gas.sides() == 1);
}

TEST(engine_synth_gas_turbo) {
    // A turbine in the exhaust, half of its rounding heard: the shaft spins up with the pull and the boost follows.
    Rng g(7);
    Build b;
    b.displacement = 2, b.compression = 8.5, b.boost = 1, b.turbo = true;
    GasSource gas(48000, four(), b, g);
    GasSource::Step step;
    step.rounded = 0.5;
    const auto x = pull(gas, step);
    CHECK(near(rms(x), 0.869951));
    const double want[] = {1.02137, 1.44281, 0.52633, 0.75913, 0.50073, 0.33418, 0.82563};
    for (int i = 0; i < 7; i++) CHECK(near(x[kAt[i]], want[i]));
    CHECK(near(gas.boost(), 0.047628, 1e-5) && near(gas.shaft(), 0.484038, 1e-5));
    CHECK(near(gas.build().turbo_size, 1.0, 1e-12)); // (two liters at one bar, one turbo)
}

TEST(engine_synth_gas_eight) {
    // A cross-plane V8 with two valves a cylinder, the far side's pipe fainter and later, a balance pipe between.
    Rng g(7);
    Build b;
    b.displacement = 5, b.compression = 10, b.valves = 2;
    const Layout v8{{0, 270, 450, 180, 630, 360, 540, 90}, {1, 2, 1, 2, 2, 1, 2, 1}, {1, 1, 1, 1, 1, 1, 1, 1}, {0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5}, 2.4, 0.5, 0};
    GasSource gas(48000, v8, b, g);
    GasSource::Step step;
    step.fainter = 0.8, step.apart = 1.7, step.crossed = 1;
    const auto x = pull(gas, step);
    CHECK(near(rms(x), 0.501163));
    const double want[] = {0.31903, 0.61086, 0.54213, 0.59579, -0.06876, 0.14540, 0.63211};
    for (int i = 0; i < 7; i++) CHECK(near(x[kAt[i]], want[i]));
    CHECK(gas.sides() == 2);
}

TEST(engine_synth_build) {
    // What is not given is filled in, and everything is held to what the simulation takes.
    Build b;
    b.displacement = 40, b.ratio = 0, b.valves = 9, b.cam = 3, b.turbos = 5, b.boost = 0, b.blower = Blower::Screw;
    const Build c = complete(b);
    CHECK(c.displacement == 12 && c.ratio == 1 && c.valves == 4 && c.cam == 1 && c.turbos == 2 && c.blower == Blower::None);
    Build t;
    t.displacement = 3, t.boost = 1, t.turbos = 2;
    CHECK(near(complete(t).turbo_size, 0.75, 1e-12));
    t.turbo_size = 9;
    CHECK(complete(t).turbo_size == 4);
}

namespace {

PipeSpec pipe_of(double length, double diameter, int cats, Silencer a, Silencer b, Silencer c, Shape shape, double bends, Metal metal) {
    PipeSpec p;
    p.length = length, p.diameter = diameter, p.cats = cats, p.silencers = {a, b, c}, p.shape = shape, p.bends = bends, p.metal = metal;
    return p;
}

double energy(const std::vector<float>& x) {
    double sum = 0;
    for (float v : x) sum += double(v) * v;
    return sum;
}

const int kPipeAt[] = {0, 300, 310, 330, 700, 1500, 2500};

// The same pull as above through the whole chain, the pedal heard as the engine has it.
std::vector<float> pull(EngineSound& sound) {
    std::vector<float> all(300 * 128);
    for (int block = 0; block < 300; block++) {
        const double t = block * 128 / 48000.0;
        const bool lift = t >= 0.5 && t < 0.6;
        Running r;
        r.rpm0 = 1000 + 4500 * t, r.rpm1 = 1000 + 4500 * (t + 128 / 48000.0);
        r.load = r.charge = lift ? 0 : t < 0.5 ? 1 : 0.6;
        r.fuel = !lift, r.idle = 850, r.limit = 7000;
        sound.render(all.data() + block * 128, 128, r);
    }
    return all;
}

} // namespace

TEST(engine_synth_pipe_response) {
    // An open pipe of one width answers a puff with unit energy; silencers, converters, the shape and the metal
    // each change the answer, and a silenced pipe is the quieter.
    const auto none = Silencer::None;
    const auto open = ExhaustPipe::response(48000, pipe_of(3.3, 0.057, 0, none, none, none, Shape::Plain, 4, Metal::Steel));
    CHECK(open.size() == 3054 && near(energy(open), 1, 1e-5));
    const double open_at[] = {0.000000, 0.000000, 0.321011, -0.011262, 0.002135, -0.000011, 0.000171};
    for (int i = 0; i < 7; i++) CHECK(near(open[kPipeAt[i]], open_at[i], 2e-6));

    const auto road = ExhaustPipe::response(48000, pipe_of(4.1, 0.07, 2, Silencer::Through, Silencer::Chamber, Silencer::Resonator, Shape::Step, 6, Metal::Worn));
    CHECK(road.size() == 3092 && near(energy(road), 0.086036, 1e-5));
    const double road_at[] = {0, 0, 0, 0, -0.007189, -0.000167, 0.000011};
    for (int i = 0; i < 7; i++) CHECK(near(road[kPipeAt[i]], road_at[i], 2e-6));

    const auto race = ExhaustPipe::response(48000, pipe_of(2.4, 0.09, 0, none, none, none, Shape::Megaphone, 2, Metal::Titanium));
    CHECK(race.size() == 3283 && near(energy(race), 1.806451, 1e-5));
    const double race_at[] = {0, -0.013134, 0.014727, -0.064520, 0.002942, 0.001937, -0.000526};
    for (int i = 0; i < 7; i++) CHECK(near(race[kPipeAt[i]], race_at[i], 2e-6));

    const auto tail = ExhaustPipe::response(48000, pipe_of(3.8, 0.05, 1, Silencer::Chamber, none, Silencer::Chamber, Shape::Narrow, 4, Metal::Steel));
    CHECK(tail.size() == 3771 && near(energy(tail), 0.049052, 1e-5));
    const double tail_at[] = {0, 0, 0, 0, -0.005408, -0.001567, 0.000130};
    for (int i = 0; i < 7; i++) CHECK(near(tail[kPipeAt[i]], tail_at[i], 2e-6));

    // An open pipe rings at its lowest notes and hardly over them: the peaks of its answer over the dips between, dB.
    const auto ripple = [&open](double from, double to) {
        std::vector<double> level;
        for (double f = from; f < to; f += 6) {
            double re = 0, im = 0;
            for (std::size_t k = 0; k < open.size(); k++) {
                const double turn = 2 * std::acos(-1.0) * f * double(k) / 48000;
                re += open[k] * std::cos(turn), im += open[k] * std::sin(turn);
            }
            level.push_back(10 * std::log10(re * re + im * im));
        }
        double up = 0, down = 0;
        int ups = 0, downs = 0;
        for (std::size_t i = 1; i + 1 < level.size(); i++) {
            if (level[i] > level[i - 1] && level[i] >= level[i + 1]) up += level[i], ups++;
            if (level[i] < level[i - 1] && level[i] <= level[i + 1]) down += level[i], downs++;
        }
        return ups && downs ? up / ups - down / downs : 0.0;
    };
    CHECK(ripple(20, 200) > 1.5 && ripple(20, 200) < 5 && ripple(600, 1500) < 1.5);
}

TEST(engine_synth_pipe_live) {
    // The pipe fed sample by sample gives what its response gives, whatever the blocks' sizes; and it starts
    // again from rest.
    const PipeSpec spec = pipe_of(3.6, 0.06, 1, Silencer::Through, Silencer::None, Silencer::Chamber, Shape::Step, 5, Metal::Titanium);
    const auto response = ExhaustPipe::response(48000, spec);
    Rng g(3);
    std::vector<float> in(12000), live(12000), again(12000);
    for (float& v : in) v = float(g.uniform());
    ExhaustPipe pipe(48000, spec);
    for (int at = 0, size = 1; at < 12000; at += size, size = 1 + (size * 7) % 311) {
        size = std::min(size, 12000 - at);
        pipe.run(in.data() + at, live.data() + at, size);
    }
    double worst = 0;
    for (int k = 0; k < 12000; k += 11) {
        double v = 0;
        for (int j = 0; j < int(response.size()) && j <= k; j++) v += double(response[j]) * in[k - j];
        worst = std::max(worst, std::abs(v - live[k]));
    }
    CHECK(worst < 2e-3); // (the response is cut where a millionth of it is left; the live pipe rings on)
    pipe.reset();
    pipe.run(in.data(), again.data(), 12000);
    CHECK(again == live);
    // In place.
    pipe.reset();
    pipe.run(in.data(), in.data(), 12000);
    CHECK(in == live);
}

TEST(engine_synth_levels) {
    Sound s;
    CHECK(near(loudness(s, 3500, 7000, 0.5), 0.08679924, 1e-8) && near(loudness(s, 9000, 7000, 1), 0.16, 1e-12));
    Build turbo;
    turbo.turbo = true, turbo.boost = 1;
    s.turbine = 0.7;
    CHECK(near(exhaust_level(s, turbo), 0.58, 1e-12) && exhaust_level(s, Build{}) == 1);
    s.exhaust_on = false;
    CHECK(exhaust_level(s, turbo) == 0);
    CHECK(near(level_pace(48000, 6000), 5.206977e-4, 1e-9));
    CHECK(soft_clip(0.5) == 0.5 && near(soft_clip(0.9), 0.854060, 1e-6) && near(soft_clip(-2), -0.999271, 1e-6));
    // The leveler brings a faint tone up toward the level asked for.
    Leveler leveler;
    std::vector<float> x(2000);
    for (int k = 0; k < 2000; k++) x[k] = float(0.02 * std::sin(k * 0.05));
    leveler.process(x.data(), 0.1, 0.002, x.data(), 2000);
    CHECK(near(x[500], -0.019027, 2e-6) && near(x[1999], -0.078137, 2e-6));
}

TEST(engine_synth_voice) {
    // The signal the exhaust is fed with: the gas's flow with its top taken off, each sample a little off its moment.
    Build b;
    b.displacement = 2, b.compression = 10;
    EngineVoice voice(48000, four(), b, Sound{}, 7);
    std::vector<float> x(300 * 128);
    for (int block = 0; block < 300; block++) {
        const double t = block * 128 / 48000.0;
        const bool lift = t >= 0.5 && t < 0.6;
        const double load = lift ? 0 : t < 0.5 ? 1 : 0.6;
        voice.process(x.data() + block * 128, 128, 1000 + 4500 * t, 1000 + 4500 * (t + 128 / 48000.0), load, 850, load, !lift);
    }
    CHECK(near(rms(x), 0.0128933, 2e-6));
    const double want[] = {0.0061989, -0.0120924, 0.0076536, 0.0013421, -0.0033298, -0.0021094, 0.0411179};
    for (int i = 0; i < 7; i++) CHECK(near(x[kAt[i]], want[i], 2e-5));
}

TEST(engine_synth_sound) {
    // The whole chain: the engine, its exhaust, the level. (The figures come through a response cut short, hence the
    // wider margin.)
    Build b;
    b.displacement = 2, b.compression = 10;
    EngineSound road(48000, four(), b, Sound{}, pipe_of(3.6, 0.057, 1, Silencer::Through, Silencer::None, Silencer::Chamber, Shape::Plain, 4, Metal::Steel));
    const auto x = pull(road);
    CHECK(near(rms(x), 0.095319, 2e-4));
    const double want[] = {-0.00685, 0.03401, -0.05341, 0.18514, -0.00844, -0.03402, -0.03666};
    for (int i = 0; i < 7; i++) CHECK(near(x[kAt[i]], want[i], 6e-4));

    // A turbo four with no valve to let the charge go, its sound through the turbine, some of the flow itself heard.
    Build t;
    t.displacement = 2, t.compression = 8.5, t.boost = 1, t.turbo = true;
    Sound s;
    s.turbine = 0.7, s.lift = Lift::Flutter, s.low = 0.3;
    EngineSound turbo(48000, four(), t, s, pipe_of(3.6, 0.063, 0, Silencer::Through, Silencer::None, Silencer::None, Shape::Plain, 4, Metal::Steel));
    const auto y = pull(turbo);
    CHECK(near(rms(y), 0.047222, 2e-4));
    const double want_turbo[] = {0.00373, 0.06775, -0.03782, 0.09037, -0.01755, -0.00191, -0.02030};
    for (int i = 0; i < 7; i++) CHECK(near(y[kAt[i]], want_turbo[i], 6e-4));
    for (float v : y) CHECK(std::abs(v) < 1);
}

namespace {

// Three seconds with a charger's boost to build: full throttle from 1,800 rpm, a lift with the fuel cut from 1.6 to
// 2 s, then 70 % throttle. direct: the intake's and the chargers' own sounds as they go out; out: everything.
struct Take {
    std::vector<float> direct, out;
    int bursts = 0;
    double boost = 0;
};
Take take(const Layout& layout, const Build& build, const Sound& sound) {
    const int blocks = 1125;
    Take made;
    made.direct.resize(blocks * 128), made.out.resize(blocks * 128);
    PipeSpec pipe;
    pipe.length = 3.6, pipe.diameter = 0.06, pipe.cats = 1, pipe.silencers = {Silencer::Through, Silencer::None, Silencer::None};
    EngineVoice voice(48000, layout, build, sound, 7);
    EngineSound whole(48000, layout, build, sound, pipe, 7);
    const auto rpm = [](double t) { return 1800 + 2600 * std::min(t, 1.6) - 1800 * std::max(0.0, std::min(t, 2.0) - 1.6) + 1500 * std::max(0.0, t - 2.0); };
    float signal[128];
    for (int block = 0; block < blocks; block++) {
        const double t = block * 128 / 48000.0, t1 = t + 128 / 48000.0;
        const bool lift = t >= 1.6 && t < 2.0;
        Running r;
        r.rpm0 = rpm(t), r.rpm1 = rpm(t1), r.idle = 850, r.limit = 7000;
        r.load = t < 0.1 ? 0 : lift ? 0 : t < 1.6 ? 1 : 0.7;
        r.charge = t < 0.1 ? 0.06 : r.load;
        r.fuel = !lift;
        float* direct = made.direct.data() + block * 128;
        voice.process(signal, 128, r.rpm0, r.rpm1, r.load, r.idle, r.charge, r.fuel, direct, r.limit);
        const double full = (1 - Second::kFaint * voice.gas().sag()) * loudness(sound, r.rpm1, r.limit, 1);
        for (int k = 0; k < 128; k++) direct[k] = float(full * direct[k]);
        whole.render(made.out.data() + block * 128, 128, r);
    }
    made.bursts = voice.bursts(), made.boost = voice.gas().boost();
    return made;
}

double rms(const std::vector<float>& x, int from, int to) { return rms(std::vector<float>(x.begin() + from, x.begin() + to)); }

const int kTakeAt[] = {3000, 20000, 50000, 77500, 80000, 90000, 120000, 140000};

bool matches(const std::vector<float>& x, const double* want, double by) {
    bool all = true;
    for (int i = 0; i < 8; i++) all = all && near(x[kTakeAt[i]], want[i], by);
    return all;
}

} // namespace

TEST(engine_synth_intake) {
    // Wide open the intake is whole at any revs. Part open it is quieter on a plenum than with a throttle in each
    // runner, the more so the higher the revs.
    CHECK(near(plate_loudness(1, 2500, 7000, false), 1, 1e-12) && near(plate_loudness(1, 7000, 7000, true), 1, 1e-12));
    CHECK(near(plate_loudness(0.5, 2500, 7000, false), 0.4065132, 1e-6) && near(plate_loudness(0.3, 6000, 7000, true), 0.2689789, 1e-6) && near(plate_loudness(0.05, 800, 7000, false), 0.1238940, 1e-6));
    CHECK(near(throttle_opening(0), 0.012, 1e-12) && near(throttle_opening(0.5), 0.361311, 1e-6) && throttle_opening(1) == 1 && throttle_opening(7) == 1);
    // Open trumpets, a throttle in each: the intake is loud at full throttle and nearly gone on the lift.
    Build b;
    b.displacement = 2, b.compression = 11;
    Sound s;
    s.intake_on = true, s.intake = Intake::ThrottlesRace, s.runner = 0.14;
    const Take t = take(four(), b, s);
    CHECK(near(rms(t.direct), 0.103086, 4e-5) && near(rms(t.direct, 76800, 96000), 0.012806, 4e-5));
    const double direct[] = {-0.009126, -0.068165, 0.145144, 0.002903, -0.002941, -0.000710, 0.071603, -0.053040};
    CHECK(matches(t.direct, direct, 5e-5));
    CHECK(near(rms(t.out), 0.150037, 2e-4));
    const double out[] = {0.00683, -0.05565, 0.11887, 0.06272, -0.01442, 0.21245, -0.08411, -0.06296};
    CHECK(matches(t.out, out, 8e-4));
    // The same in a long air box that rings.
    s.intake = Intake::ThrottlesLong;
    const Take rung = take(four(), b, s);
    CHECK(near(rms(rung.direct), 0.264608, 5e-5) && near(rms(rung.direct, 76800, 96000), 0.026785, 5e-5));
    const double box[] = {-0.103921, 0.102969, 0.388117, 0.024427, 0.000926, -0.004229, -0.384336, -0.021295};
    CHECK(matches(rung.direct, box, 1e-4));
    // With the intake off the voice gives none of it, and the exhaust is what it was.
    s.intake_on = false;
    const Take quiet = take(four(), b, s);
    CHECK(rms(quiet.direct) == 0 && rms(quiet.out) > 0.05);
}

TEST(engine_synth_turbo) {
    Build b;
    b.displacement = 2, b.compression = 8.5, b.boost = 1.1, b.turbo = true;
    // No valve to let the charge go: on the lift it goes back through the turbo in bursts.
    Sound s;
    s.intake_on = true, s.intake = Intake::PortStreet, s.turbo_on = true, s.lift = Lift::Flutter, s.turbine = 0.7;
    const Take flutter = take(four(), b, s);
    CHECK(flutter.bursts == 4 && near(flutter.boost, 0.56816, 1e-4));
    CHECK(near(rms(flutter.direct), 0.075873, 4e-5) && near(rms(flutter.direct, 76800, 96000), 0.035374, 4e-5));
    const double direct[] = {0.031349, -0.013375, 0.035693, 0.020819, 0.068063, -0.064121, -0.068132, 0.042256};
    CHECK(matches(flutter.direct, direct, 8e-5));
    CHECK(near(rms(flutter.out), 0.097500, 2e-4));
    const double out[] = {0.05737, -0.00231, 0.10019, -0.02313, 0.04746, 0.01253, -0.09202, -0.03349};
    CHECK(matches(flutter.out, out, 8e-4));

    // A valve that lets the charge out: one breath, no bursts, and the shaft coasts freely.
    Sound v;
    v.turbo_on = true, v.lift = Lift::Valve;
    const Take valve = take(four(), b, v);
    CHECK(valve.bursts == 0 && near(valve.boost, 0.63563, 1e-4));
    CHECK(near(rms(valve.direct), 0.007455, 1e-5) && near(rms(valve.direct, 76800, 96000), 0.007823, 1e-5));
    const double breath[] = {0, 0.000371, 0.002103, -0.000980, -0.018293, 0.000140, 0.005344, -0.009138};
    CHECK(matches(valve.direct, breath, 1e-5));
    // The whistle is the wheel's: a 60 mm one turns some 118,000 times a minute at one bar, half the size across twice
    // as fast; fewer blades are another sound, and what is not given is six.
    CHECK(near(shaft_speed(1, 1) * 60, 118000, 1500) && near(shaft_speed(1, 0.25), 2 * shaft_speed(1, 1), 1e-9) && shaft_speed(0.5, 1) < shaft_speed(1, 1));
    CHECK(complete(b).turbo_blades == 6);
    Build four_blades = b;
    four_blades.turbo_blades = 4;
    CHECK(take(four(), four_blades, v).direct != valve.direct);
    four_blades.turbo_blades = 99;
    CHECK(complete(four_blades).turbo_blades == 14);
    // One that feeds it back to the intake is hardly heard.
    v.lift = Lift::Recirculating;
    const Take fed = take(four(), b, v);
    CHECK(rms(fed.direct, 76800, 96000) < 0.5 * rms(valve.direct, 76800, 96000));
}

TEST(engine_synth_turbos_in_turn) {
    // Two turbos, the second joining at 3,500 rpm: the sound of both, the dip and all.
    Build b;
    b.displacement = 3, b.compression = 8.5, b.boost = 0.8, b.turbo = true, b.turbos = 2, b.turbo_size = 1.07, b.second = 3500;
    Sound s;
    s.turbo_on = true, s.lift = Lift::Recirculating;
    const Take t = take(four(), b, s);
    CHECK(near(t.boost, 0.48989, 1e-4) && near(rms(t.direct), 0.006804, 1e-5) && near(rms(t.direct, 52000, 76800), 0.006106, 1e-5));
    const double direct[] = {0, 0.004881, 0.002155, 0.003903, -0.001667, 0.002272, 0.019326, 0.003439};
    CHECK(matches(t.direct, direct, 1e-5));

    // The boost: early, down as the second joins, and back; two at once build it later and have no dip. The deeper
    // the dip is set, the deeper it is.
    const auto pull_boost = [&](double second, double dip) {
        Build c = b;
        c.second = second, c.dip = dip;
        Rng g(7);
        GasSource gas(48000, four(), c, g);
        std::vector<double> at; // (every 100 rpm from 1,500 to 6,000)
        std::vector<float> out(128);
        double rpm = 1500;
        GasSource::Step o;
        o.charge = 1;
        for (int i = 0; i < 5 * 375; i++) {
            const double to = rpm + 900.0 / 375;
            gas.run(out.data(), 128, rpm, to, o);
            rpm = to;
            if (rpm >= 1500 + 100 * double(at.size())) at.push_back(gas.boost() / c.boost);
        }
        return at;
    };
    const auto lowest = [](const std::vector<double>& v) { return *std::min_element(v.begin() + 26, v.begin() + 41); }; // (4,100 to 5,500)
    const auto turn = pull_boost(4000, 0.6), pair = pull_boost(0, 0.6);
    CHECK(turn[11] > 0.5 && pair[11] < 0.25);
    CHECK(turn[24] > 0.85 && lowest(turn) < 0.4 && turn.back() > 0.9);
    CHECK(std::is_sorted(pair.begin(), pair.end()));
    CHECK(lowest(pull_boost(4000, 0)) > 0.65 && lowest(pull_boost(4000, 1)) < 0.2);
    // One turbo has no second, whatever is asked.
    b.turbos = 1;
    CHECK(complete(b).second == 0);
}

TEST(engine_synth_blower) {
    // A screw supercharger on a V8: its boost comes with the crank, its whine follows the revs.
    Build b;
    b.displacement = 5.4, b.compression = 9, b.boost = 0.6, b.blower = Blower::Screw, b.valves = 2;
    const Layout v8{{0, 270, 450, 180, 630, 360, 540, 90}, {1, 2, 1, 2, 2, 1, 2, 1}, {1, 1, 1, 1, 1, 1, 1, 1}, {0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5}, 2.4, 0.5, 0};
    Sound s;
    s.intake_on = true, s.intake = Intake::DirectStreet, s.plastic = true, s.unequal = true, s.turbo_on = true;
    const Take t = take(v8, b, s);
    CHECK(t.bursts == 0 && near(t.boost, 0.42, 1e-4));
    CHECK(near(rms(t.direct), 0.081573, 4e-5) && near(rms(t.direct, 76800, 96000), 0.025988, 4e-5));
    const double direct[] = {-0.018202, -0.148489, -0.001923, 0.048846, 0.026261, 0.032357, 0.045857, 0.070657};
    CHECK(matches(t.direct, direct, 8e-5));
    CHECK(near(rms(t.out), 0.143133, 2e-4));
    const double out[] = {-0.00383, -0.25093, -0.10055, -0.01338, -0.02980, 0.17975, -0.02989, 0.03166};
    CHECK(matches(t.out, out, 8e-4));
}

TEST(engine_synth_lobed_blower) {
    // Two straight lobes a rotor, beside a turbo that takes over from 3,000 rpm; and alone on a road car, whose clutch lets it go at idle.
    Build b;
    b.displacement = 1.76, b.compression = 7, b.boost = 1.5, b.turbo = true, b.blower = Blower::Roots2Up;
    Sound s;
    s.turbo_on = true, s.handover = 3000;
    const Take beside = take(four(), b, s);
    CHECK(near(beside.boost, 0.85941, 1e-4) && near(rms(beside.direct), 0.058836, 4e-5) && near(rms(beside.direct, 76800, 96000), 0.037758, 4e-5));
    const double direct[] = {-0.002503, 0.031402, 0.016830, -0.022436, 0.053480, 0.066530, 0.005331, -0.000022};
    CHECK(matches(beside.direct, direct, 8e-5));
    CHECK(near(rms(beside.out), 0.097743, 2e-4));
    // Under the handover's revs the valve stays shut and the blower is heard to the end.
    s.handover = 8000;
    CHECK(rms(take(four(), b, s).direct, 125000, 144000) > 1.5 * rms(beside.direct, 125000, 144000));
    b.displacement = 1.587, b.compression = 8, b.boost = 0.55, b.turbo = false, b.blower = Blower::Roots2Road;
    const Take road = take(four(), b, s);
    CHECK(near(road.boost, 0.385, 1e-4) && near(rms(road.direct), 0.052413, 4e-5) && near(rms(road.direct, 76800, 96000), 0.024666, 4e-5));
    const double alone[] = {0.000001, -0.047774, 0.042110, -0.031779, 0.030122, -0.005806, -0.183644, -0.045911};
    CHECK(matches(road.direct, alone, 8e-5));
    CHECK(near(rms(road.out), 0.129071, 2e-4));

    // Against no pressure the lobes hardly sound.
    const Lobes lobes{2, 1.2, 1.5, 0.05, 1, 1, 0.8, false, 0.35, 1, {{{490, 130, 0.9}}}};
    LobedBlower blower(48000);
    std::vector<float> x(48000), none(128);
    for (int i = 0; i + 128 <= 48000; i += 128) blower.run(x.data() + i, 128, lobes, 235 / 48000.0, i < 24000 ? 1 : 1.5, 1, none.data(), none.data());
    CHECK(rms(x, 36000, 47872) > 15 * rms(x, 12000, 24000));
}

TEST(engine_synth_rotary) {
    // Two rotors, three chambers each, through each kind of port.
    const Layout two{{0, 240, 480, 120, 360, 600}, {1, 1, 1, 1, 1, 1}, {1.05, 1.04, 1.06, 0.95, 0.94, 0.96}, {0.4, 0.4, 0.4, 0.52, 0.52, 0.52}, 2.2, 0.6, 0, 2};
    Build b;
    b.displacement = 2.6, b.compression = 9.5;
    const struct {
        Ports ports;
        double rms, at[7];
    } kinds[] = {
        {Ports::Side, 1.062635, {0.63349, 0.28572, 0.32754, -0.04689, 0.84561, 0.42560, 0.64132}},
        {Ports::Periphery, 1.103361, {0.63989, 3.35854, 0.35530, 0.84180, 0.75928, 0.37030, 0.45452}},
        {Ports::Bridge, 1.095905, {0.62917, 3.35908, 0.34712, 0.49078, 0.73906, 0.52353, 0.37745}},
        {Ports::Race, 1.050917, {0.62717, 3.82372, 0.33764, 0.80973, 0.39099, 0.47500, 0.43920}},
    };
    for (const auto& kind : kinds) {
        b.ports = kind.ports;
        Rng g(7);
        GasSource gas(48000, two, b, g);
        CHECK(gas.rotors() == 2 && gas.runners() == 2 && gas.cylinders() == 6);
        const auto x = pull(gas, {});
        CHECK(near(rms(x), kind.rms, 1e-4));
        for (int i = 0; i < 7; i++) CHECK(near(x[kAt[i]], kind.at[i], 2e-4));
    }
    // Tuned ports at idle: loud groups of burns and faint ones, some ten burns from one loud group to the next, the revs
    // swinging with them and never far from those given.
    b.ports = Ports::Bridge;
    Rng g(7);
    GasSource gas(48000, two, b, g);
    GasSource::Step idle;
    idle.charge = 0.06, idle.rough = 1, idle.uneven = 0.3, idle.speed = 420;
    std::vector<float> x(1500 * 128);
    std::vector<double> good;
    double fast = 0, slow = 0;
    for (int i = 0; i < 1500; i++) {
        const int was = gas.lope().at;
        gas.run(x.data() + i * 128, 128, 1450, 1450, idle);
        if (gas.lope().at != was) good.push_back(gas.lope().good[std::size_t((gas.lope().at - 1) & 63)]);
        fast = std::max(fast, gas.lope().speed), slow = std::min(slow, gas.lope().speed);
        CHECK(std::abs(gas.lope().lead) < 0.5);
    }
    const int at[] = {50000, 90000, 120000, 160000, 190000};
    const double want[] = {0.52612, -0.50074, 0.53543, 0.51426, 0.53794};
    CHECK(near(rms(x), 0.485333, 1e-4) && gas.lope().at == 193);
    for (int i = 0; i < 5; i++) CHECK(near(x[at[i]], want[i], 1e-3));
    double mean = 0, whole = 0;
    for (double v : good) mean += v / double(good.size());
    for (double v : good) whole += (v - mean) * (v - mean);
    const auto alike = [&](std::size_t by) {
        double sum = 0;
        for (std::size_t i = by; i < good.size(); i++) sum += (good[i] - mean) * (good[i - by] - mean);
        return sum / whole;
    };
    CHECK(std::max({alike(9), alike(10), alike(11), alike(12)}) > 0.15 && std::min({alike(4), alike(5), alike(6), alike(7)}) < -0.15);
    CHECK(fast > 0.015 && fast < 0.12 && slow < -0.015 && slow > -0.12);
    // Race ports: more air to idle on, and no two groups alike.
    b.ports = Ports::Race;
    Rng g2(7);
    GasSource race(48000, two, b, g2);
    for (int i = 0; i < 1500; i++) race.run(x.data() + i * 128, 128, 1450, 1450, idle);
    const double raced[] = {-0.49170, 0.47509, 0.53036, 0.50407, 0.54701};
    CHECK(near(rms(x), 0.517519, 1e-4) && near(race.lope().usual, 0.291934, 1e-4) && race.lope().mood != 0);
    for (int i = 0; i < 5; i++) CHECK(near(x[at[i]], raced[i], 1e-3));
    b.ports = Ports::Bridge;
    // Its intake: a runner to each rotor, its three chambers drawing from it in turn.
    Sound s;
    s.intake_on = true, s.intake = Intake::PortRace, s.runner = 0.3;
    const Take t = take(two, b, s);
    CHECK(near(rms(t.direct), 0.056461, 4e-5) && near(rms(t.direct, 52000, 76800), 0.067681, 5e-5));
    const double direct[] = {0.031376, 0.085068, -0.012240, -0.041634, -0.001533, -0.002701, -0.048683, -0.023869};
    CHECK(matches(t.direct, direct, 1e-4));
    // Chambers that are not three to a rotor count as cylinders.
    Layout odd = two;
    odd.rotors = 3;
    GasSource plain(48000, odd, b, g);
    CHECK(plain.rotors() == 0 && plain.runners() == 6 && plain.turns() == 2);
}

TEST(engine_synth_note_edits) {
    // Tones on one side and a sweep on the other, 1,000 to 6,000 rpm over a second: a fixed note lowered, the second
    // turn of the crank raised and followed, a note taken out.
    const std::vector<NoteEdit> edits = {{300, -12, 5, false}, {2, 6, 1.6, true}, {1500, -40, 16, false}};
    const int n = 48000;
    std::vector<float> x(n), y(n);
    const auto fill = [&] {
        const double turn = 2 * std::acos(-1.0);
        for (int k = 0; k < n; k++) {
            const double t = k / 48000.0;
            x[k] = float(0.3 * std::sin(turn * 100 * t) + 0.2 * std::sin(turn * 310 * t) + 0.1 * std::sin(turn * 1500 * t));
            y[k] = float(0.2 * std::sin(turn * (60 + 90 * t) * t));
        }
    };
    fill();
    NoteEdits chain(48000, edits);
    for (int i = 0; i < n; i += 128) chain.run(x.data() + i, y.data() + i, std::min(128, n - i), 1000 + 5000.0 * i / n, 1000 + 5000.0 * std::min(i + 128, n) / n);
    const int at[] = {100, 1000, 5000, 12000, 20000, 30000, 38000, 47999};
    const double want_x[] = {0.250686, 0.067864, 0.301199, -0.194790, -0.409375, -0.157290, 0.365389, 0.043264};
    const double want_y[] = {0.138334, 0.229691, 0.208678, -0.085965, -0.077114, -0.113688, -0.272082, -0.189342};
    for (int i = 0; i < 8; i++) CHECK(near(x[at[i]], want_x[i], 2e-6) && near(y[at[i]], want_y[i], 2e-6));
    CHECK(near(rms(x), 0.302129, 2e-6) && near(rms(y), 0.192810, 2e-6));

    // Longer stretches at a time are the same sound.
    const auto x1 = x, y1 = y;
    fill();
    NoteEdits longer(48000, edits);
    for (int i = 0; i < n; i += 1280) longer.run(x.data() + i, y.data() + i, std::min(1280, n - i), 1000 + 5000.0 * i / n, 1000 + 5000.0 * std::min(i + 1280, n) / n);
    double apart = 0;
    for (int k = 0; k < n; k++) apart = std::max({apart, std::abs(double(x[k]) - x1[k]), std::abs(double(y[k]) - y1[k])});
    CHECK(apart < 1e-5);

    // Edits that change nothing leave every sample alone; past four are left out; wild figures stay in bounds.
    fill();
    const auto before = x;
    NoteEdits none(48000, {{0, -12, 5, false}, {300, 0, 5, false}});
    CHECK(none.empty());
    none.run(x.data(), y.data(), n, 1000, 6000);
    CHECK(x == before);
    NoteEdits wild(48000, {{1e9, 900, 1e9, true}, {1e-9, -900, 0, true}, {30000, 12, 16, false}, {5, 12, 1.6, true}, {100, -40, 5, false}});
    wild.run(x.data(), y.data(), n, 0, 20000);
    for (float v : x) CHECK(std::isfinite(v) && std::abs(v) < 100);
}
