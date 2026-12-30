#pragma once

// The intake's pipes for the live engine sound: what the air does between the open air and the cylinders, and what
// of it is heard.
//
// Each cylinder draws through its intake valve from a runner. The runner is a pipe carrying two waves, one each
// way. At the valve, the flow through it and the wave sent back up the runner are solved together from the wave
// arriving and the cylinder's pressure: shut, the valve sends the wave back whole and the runner rings as a pipe
// shut at one end; open, the cylinder gives way, damps the ring and draws its air out of the wave. The cylinder
// here is the intake's own: it starts each stroke at the pressure the gas simulation's cylinder had as the valve
// opened (what is left of the exhaust, which blows back into the runner first), and from there follows its own
// filling. The gas simulation's filling, and the exhaust made from it, are not changed by any of this.
//
// At their other end the runners open on the air one by one, each through its own throttle, or into a volume they
// share: a plenum behind one throttle, or an air box. A plenum's throttle opens on the air or on an air box; an air
// box breathes through a snorkel, with which it has a low note of its own. What is heard is the rate of change of
// the flow where the intake meets the open air.

#include "gt4r/audio/engine_synth/gas_source.h"

#include <array>

namespace gt4r::audio::engine_synth {

// An intake's kind. each: a throttle in each runner's mouth (else one for the engine, behind a plenum); plenum: the
// plenum's volume, in engine displacements; box: an air box's volume, the same way (0: open on the air); filter:
// Hz, what an air filter over the open mouth lets through (0: none); runner: m, the usual length; hiss: the air's
// noise against a plain throttle body's; tick: injectors heard. No two runners of a manifold are alike: split, how
// far its two branches (every other cylinder to fire) differ in length, and vary, each runner from the next. shell:
// how much of the mouths' own sound comes through a plenum's or an air box's walls. neck: the air box's way in, its
// bore against the throttle's and its length (m). length: m from end to end of an air box long enough to ring, or of a 3-liter engine's plenum (0: not);
// rings: how much of the wave between its ends comes back (an open trumpet's own mouth: under 0, as it is open at one end); loud: how loud such an intake is against any other.
struct IntakeKind {
    bool each;
    double plenum, box, filter, runner, hiss;
    bool tick;
    double split, vary, shell, neck_bore, neck_length;
    double length = 0, rings = 0, loud = 1;
};

// How much of its full opening a throttle gives for the pedal's 0..1.
double throttle_opening(double charge);

// How loud the intake is for how far its throttles are open, against wide open: by the revs, and by whether it has one
// throttle on a plenum or one for each cylinder.
double plate_loudness(double charge, double rpm, double limit, bool each);

class IntakePipes {
public:
    static constexpr int kMax = 16;

    explicit IntakePipes(double rate);

    struct Block {
        const GasSource* gas = nullptr;
        double phase = 0;            // the gas simulation's turning, 0..1, as the block began
        double rpm0 = 1000, rpm1 = 1000;
        double charge = 0;           // the throttle, 0..1
        const IntakeKind* kind = nullptr;
        const double* lengths = nullptr; // m, a runner each
        const double* weights = nullptr; // how loud each mouth is heard
        const int* ways = nullptr;       // samples of delay from each mouth to the listener
        double shell = 0;            // how much of the mouths' own sound comes through a plenum's or an air box's walls
        bool plastic = false;
        const float* noise = nullptr;    // a band of noise, n samples
        double rush = 0;             // how much of it the air's speed makes in the runners
    };
    // Fills, for n samples: heard, the rate of change of the flow from the open air (m3/s2); ref, the same for the
    // valves' flows as if nothing evened them out; air, the square of the flow the cylinders draw against the
    // engine's full breathing (for the air's rush); opened, 1 where a valve began to open (for an injector's
    // tick); drop, the pressure across the throttle, in atmospheres (for its jet).
    void run(float* heard, float* ref, float* air, float* opened, float* drop, int n, const Block& block);

private:
    static constexpr int kLine = 512; // samples a runner's delay line holds

    double rate_;
    std::array<std::array<float, kLine>, kMax> up_{}, down_{}, paths_{};
    int w_ = 0;
    std::array<double, kMax> cyl_, loss_{}, flow_{}, arrive_{}, mouth_{}, led_{}, delay_{};
    std::array<bool, kMax> open_{};
    std::array<int, kMax> chamber_{}; // a rotary: which chamber each rotor's port is open to (-1: none yet)
    double plenum_ = 0, box_ = 0, snorkel_ = 0, was_ = 0, opening_ = -1, ph_ = -1;
    double hp_[2] = {0, 0};
    std::array<float, kLine> ends_{}; // a long air box: the wave between its ends
    double soaked_ = 0;
};

} // namespace gt4r::audio::engine_synth
