// The live engine sound's parts on made-up engines: no disc, no audio device. The figures are the same engines'
// in the sound's reference implementation, which the code here must follow sample by sample.

#include "test_framework.h"

#include "gt4r/audio/engine_synth/gas_source.h"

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
