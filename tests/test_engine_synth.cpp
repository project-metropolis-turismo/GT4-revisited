// The live engine sound's parts on made-up engines: no disc, no audio device. The figures are the same engines'
// in the sound's reference implementation, which the code here must follow sample by sample.

#include "test_framework.h"

#include "gt4r/audio/engine_synth/engine_voice.h"
#include "gt4r/audio/engine_synth/exhaust_pipe.h"
#include "gt4r/audio/engine_synth/gas_source.h"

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
    const double want[] = {0.95752, 0.33577, 0.72107, 0.44868, 0.52548, 0.26801, 1.65863};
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
    const double want[] = {1.02137, 1.44281, 0.52633, 0.75913, 0.49079, 0.33432, 0.82563};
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
    const double want[] = {0.31903, 0.61086, 0.54213, 0.59579, -0.06864, 0.14258, 0.63211};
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
    CHECK(open.size() == 5935 && near(energy(open), 1, 1e-5));
    const double open_at[] = {0, 0, 0.336038, -0.033063, 0.002810, -0.000376, 0.000525};
    for (int i = 0; i < 7; i++) CHECK(near(open[kPipeAt[i]], open_at[i], 2e-6));

    const auto road = ExhaustPipe::response(48000, pipe_of(4.1, 0.07, 2, Silencer::Through, Silencer::Chamber, Silencer::Resonator, Shape::Step, 6, Metal::Worn));
    CHECK(road.size() == 3020 && near(energy(road), 0.079726, 1e-5));
    const double road_at[] = {0, 0, 0, 0, -0.013518, 0.000385, -0.000099};
    for (int i = 0; i < 7; i++) CHECK(near(road[kPipeAt[i]], road_at[i], 2e-6));

    const auto race = ExhaustPipe::response(48000, pipe_of(2.4, 0.09, 0, none, none, none, Shape::Megaphone, 2, Metal::Titanium));
    CHECK(race.size() == 9010 && near(energy(race), 1.701123, 1e-5));
    const double race_at[] = {0, -0.019453, 0.002875, -0.023095, -0.047354, -0.004561, 0.003518};
    for (int i = 0; i < 7; i++) CHECK(near(race[kPipeAt[i]], race_at[i], 2e-6));

    const auto tail = ExhaustPipe::response(48000, pipe_of(3.8, 0.05, 1, Silencer::Chamber, none, Silencer::Chamber, Shape::Narrow, 4, Metal::Steel));
    CHECK(tail.size() == 3924 && near(energy(tail), 0.037607, 1e-5));
    const double tail_at[] = {0, 0, 0, 0, -0.007571, -0.001165, 0.000148};
    for (int i = 0; i < 7; i++) CHECK(near(tail[kPipeAt[i]], tail_at[i], 2e-6));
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
    CHECK(soft_clip(0.5f) == 0.5f && near(soft_clip(0.9f), 0.854060, 1e-6) && near(soft_clip(-2), -0.999271, 1e-6));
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
    CHECK(near(rms(x), 0.094550, 2e-4));
    const double want[] = {-0.00659, 0.04184, -0.03346, 0.16057, -0.03986, -0.03918, -0.02959};
    for (int i = 0; i < 7; i++) CHECK(near(x[kAt[i]], want[i], 6e-4));

    // A turbo four with no valve to let the charge go, its sound through the turbine, some of the flow itself heard.
    Build t;
    t.displacement = 2, t.compression = 8.5, t.boost = 1, t.turbo = true;
    Sound s;
    s.turbine = 0.7, s.lift = Lift::Flutter, s.low = 0.3;
    EngineSound turbo(48000, four(), t, s, pipe_of(3.6, 0.063, 0, Silencer::Through, Silencer::None, Silencer::None, Shape::Plain, 4, Metal::Steel));
    const auto y = pull(turbo);
    CHECK(near(rms(y), 0.045834, 2e-4));
    const double want_turbo[] = {0.00254, 0.08797, -0.03047, 0.07125, -0.05346, -0.00368, -0.01805};
    for (int i = 0; i < 7; i++) CHECK(near(y[kAt[i]], want_turbo[i], 6e-4));
    for (float v : y) CHECK(std::abs(v) < 1);
}
