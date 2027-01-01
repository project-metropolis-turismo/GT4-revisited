#pragma once

// A four-cylinder engine worked out from its parts, a sample of sound at a time.
//
// The gas is followed in every pipe, from the air filter's box to the end of the exhaust: its density, speed and heat in
// slices of a centimeter or two (gas_rows.h). Valves are holes that let through what a flow bench measures, the pistons
// move as their rods make them, the mixture burns by the spark's map. What leaves the exhaust's end is the sound: there
// is no recording and no tone control in it.

#include "gt4r/audio/engine_synth/gas_rows.h"

#include <array>
#include <memory>
#include <vector>

namespace gt4r::audio::engine_synth {

struct CurvePoint { double x, y; };

// The parts: lengths in m, areas in m2, volumes in m3, angles in degrees of the crank. As they stand here: a two-liter
// four with a short manifold and an open pipe.
struct EngineParts {
    double bore = 0.086, stroke = 0.086, rod = 0.145, compression = 10;
    std::array<double, 4> fires = {0, 540, 180, 360}; // when each cylinder fires in the two turns of a cycle
    // The valves: from the nearest dead center; the full lift; a head's width; the hole a cylinder's valves leave, fully open.
    double exhaust_opens = 50, exhaust_closes = 12, intake_opens = 10, intake_closes = 50;
    double exhaust_lift = 9e-3, intake_lift = 9e-3, exhaust_valve = 0.029, intake_valve = 0.033;
    double exhaust_flow = 6.5e-4, intake_flow = 8.5e-4;
    // A cam's shape: degrees for which the valve is open more than a lift, from its opening to its full lift; both as shares.
    std::vector<CurvePoint> exhaust_cam = {{1, 0.01}, {0.93, 0.03}, {0.88, 0.065}, {0.81, 0.16}, {0.71, 0.32}, {0.62, 0.48}, {0.52, 0.64}, {0.38, 0.8}, {0.17, 0.96}, {0, 1}};
    std::vector<CurvePoint> intake_cam = exhaust_cam;
    std::vector<CurvePoint> valve_flow = {{0, 0}, {0.05, 0.25}, {0.1, 0.45}, {0.2, 0.8}, {0.25, 0.92}, {0.35, 1}}; // by the lift over the width
    std::vector<CurvePoint> spark = {{1000, 10}, {2000, 18}, {4000, 28}, {6000, 34}};                             // before the top, by rpm
    double port_length = 0.08, port_from = 0.032, port_to = 0.04; // the exhaust's port in the head
    std::array<double, 4> tube = {0.3, 0.3, 0.3, 0.3};            // the manifold's tubes, and their inside width
    double tube_width = 0.038;
    struct Piece {
        enum Kind { Pipe, Cone, Catalyst, Perforated, Box } kind;
        double length, width, to; // Cone: to its other width; Perforated: the shell's width; Box: `length` is its volume
    };
    std::vector<Piece> exhaust = {{Piece::Cone, 0.08, 0.078, 0.05}, {Piece::Pipe, 3, 0.05, 0}}; // from the collector on
    double runner = 0.33, runner_width = 0.04, plenum = 0.002, throttle_width = 0.06, air_box = 0.006;
    double idle_throttle = 0.025, idle_spark = -14; // what holds the idle
    double uneven_burn = 1;    // how far one burn differs from the next: 1 is 3 degrees and 10 %
    double uneven_fill = 0.02; // and one cylinder's filling from another's
    double idle_burn = 0;      // with the throttle nearly shut, so much is added to uneven_burn,
    double idle_charge = 0;    // and a charge gives so much more or less heat than the next (a share)
    double rush = 0;           // the rush of the gas itself out of the exhaust's end: 1 is a silencer's, 0 none
    double slice = 0.0125, intake_slice = 0.025;
};

class GasEngine {
public:
    GasEngine();
    ~GasEngine();
    void build(const EngineParts& parts);          // from rest; the revs and the throttle stay as they are
    void set_revs(double rpm, double throttle);
    void use(const RowWork& work);                 // by default the widest this processor has

    // n samples at 48 kHz of the exhaust's sound at one meter, in pascals, and of the intake's (`intake` may be null), while
    // the revs and the throttle plate's opening go to these. fuel: false while it is cut; idling: the spark is the idle's.
    void run(float* exhaust, float* intake, int n, double rpm, double throttle, bool fuel = true, bool idling = false);

    double rpm() const;
    double throttle() const;
    double torque() const; // the gases' push on the crank, Nm
    int slices() const;
    const char* work() const;

private:
    struct Inside;
    std::unique_ptr<Inside> in_;
};

} // namespace gt4r::audio::engine_synth
