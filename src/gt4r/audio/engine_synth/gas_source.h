#pragma once

// A small simulation of the gas in an engine's cylinders, for the live engine sound: what leaves each exhaust
// valve, from the engine's size, its valves and its cam.
//
// Each cylinder is one volume of gas (its mass and energy), filled through the intake valves from the manifold,
// burned near the top of the stroke, and emptied through the exhaust valves into its side's collector. The flow
// through a valve is the flow of a gas through a hole, choked or not. What goes on to the rest of the sound is the
// flow out of each collector, each cylinder's share late by the length of its header and part of the pipe. On that
// way a strong pulse sharpens: gas that moves fast carries its own sound forward, so the crest of a pulse gains on
// its foot and the front steepens, the more the stronger the pulse and the longer the way.
//
// The gas is stepped at half the audio rate.

#include "gt4r/audio/engine_synth/rng.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace gt4r::audio::engine_synth {

// An engine's cylinders: when each fires in the two turns of a cycle (degrees), which side's pipe each feeds
// (numbers from 1), each one's strength against the others and its header's length (m), the pipe's length (m),
// how often a cylinder fires with the fuel cut (burble), and how much fainter every second side is heard (lopsided).
struct Layout {
    std::vector<double> angles;
    std::vector<int> sides;
    std::vector<double> strength;
    std::vector<double> header;
    double pipe = 2.6;
    double burble = 0.5;
    double lopsided = 0;
};

// An intake valve's flow area against its seat's.
inline constexpr double kCdIn = 0.65;

// A supercharger's kind.
enum class Blower { None, Roots, Roots2, Screw };

// The engine as built: displacement (liters), ratio (bore / stroke), valves (2..5 a cylinder), cam (0 mild .. 1
// wild), compression, boost (bar over the air's at full throttle; 0 without a charger), turbo (the exhaust goes
// through a turbine), turbos (how many share the engine), turbo_size (the air one turbo moves, against a two-liter
// engine's at one bar; 0: from the displacement and the boost), turbo_blades (its compressor wheel's long
// blades), second (two turbos in turn: the revs where the second joins; 0: both at once), dip
// (0..1: how much of the boost is lost for a moment as it does), blower (a supercharger, turned by the crank).
struct Build {
    double displacement = 3;
    double ratio = 1;
    int valves = 4;
    double cam = 0.4;
    double compression = 10.5;
    double boost = 0;
    bool turbo = false;
    int turbos = 1;
    double turbo_size = 0;
    int turbo_blades = 6;
    double second = 0;
    double dip = 0.6;
    Blower blower = Blower::None;
};

// The build with what is not given filled in and everything held to what the simulation takes.
Build complete(Build given);

// The turbo's shaft at full boost, turns a second: the compressor wheel's edge has to do a certain speed for a boost,
// so the smaller the wheel, the faster it turns. A turbo of size 1 has a wheel 60 mm across; it grows with the square
// root of the size.
double shaft_speed(double boost, double size);

// The turbo's shaft, as shares of its speed at full boost: where it coasts with the throttle shut at speed, where it
// idles, and the seconds it takes to spin up, to coast down against the charge, and to coast down freely.
struct Shaft {
    static constexpr double kFloor = 0.34, kRest = 0.12, kUp = 0.8, kDown = 0.7, kFree = 1.4;
};

// Two turbos in turn. Under some revs the first has all the gas: it holds its boost from lower revs (kEarly times lower)
// and spins up faster (kQuick). From kBefore revs under those where the second joins, some gas goes to that one, whose
// air is let round. Then the valves open: each has half the gas, the first slows, and the boost falls until the second
// has caught up. Build::dip says how deep that goes: with it the second is made less ready (kReady, at 0 and at 1, of
// what it needs), the first slows further (kYields) and the second takes longer (kLong). kHalved: how fast the first
// slows as it loses its gas, s; kFaint: how much of the engine's loudness goes with the boost lost. The second leaves
// again kSlack revs lower; it joins only with the throttle open past kOpen; kValves: how long they take, s.
struct Second {
    static constexpr double kEarly = 1.5, kQuick = 1.6, kBefore = 500, kHalved = 0.12, kFaint = 0.8, kSlack = 500, kOpen = 0.3, kValves = 0.08;
    static constexpr double kReady[2] = {0.75, 0.1}, kYields[2] = {0.9, 0.2}, kLong[2] = {0.45, 1.05};
};

class GasSource {
public:
    // rate: the audio rate.
    GasSource(double rate, const Layout& layout, const Build& build, Rng& rng);

    void set(const Layout& layout, const Build& build);

    // What one step asks of the engine beside its revs. charge: the throttle's opening 0..1; fuel: false while the
    // fuel is cut; rough 0..1: how near idle; uneven: how much the cylinders differ from cycle to cycle; speed: of
    // sound in the headers, m/s; steepen: how much a strong pulse sharpens; fainter: how much fainter the far side's
    // pipe is heard, 0..1 (under 0: as the layout has it); apart: how much farther away it is, m; rounded: how much
    // of what leaves a turbine is the rounded flow, 0..1; crossed: what joins the sides' pipes in the middle (0
    // nothing, 1 a balance pipe, 2 a crossed section).
    struct Step {
        double charge = 1;
        bool fuel = true;
        double rough = 0;
        double uneven = 0;
        double speed = 520;
        double steepen = 1;
        double fainter = -1;
        double apart = 0;
        double rounded = 1;
        int crossed = 0;
    };
    // Fills out[0..n) at the audio rate with the flow out of the collectors, against the engine's full breathing at
    // these revs. The revs go from rpm0 to rpm1 over the block.
    void run(float* out, int n, double rpm0, double rpm1, const Step& step);

    // The flow asked of the engine at full breathing, kg/s.
    double reference(double rpm) const;

    const Build& build() const { return build_; }
    double boost() const { return boost_; }
    double shaft() const { return shaft_; }
    // Two turbos in turn: the second's shaft, how far its valves are open (0..1), and how much of the boost is missing
    // until it has caught up (0..1; 0 at any other time).
    double second_shaft() const { return shaft2_; }
    double joining() const { return joining_; }
    double sag() const { return sag_; }
    double phase() const { return ph_; }
    int cylinders() const { return n_; }
    int sides() const { return sides_; }
    // A blow-off valve lets the charge go on a lift, so the shaft coasts freely.
    void set_vented(bool vented) { vented_ = vented; }

    // For the intake's pipes: a cylinder's side, firing place (0..1 of a cycle), pressure as its intake valves
    // opened (Pa), and the valves' sizes and timing.
    int side_of(int cylinder) const { return side_[cylinder]; }
    double at(int cylinder) const { return at_[cylinder]; }
    double pressure_at_opening(int cylinder) const { return pivo_[cylinder]; }
    double bore() const { return bore_; }
    double in_curtain() const { return in_curtain_; }
    double in_seat() const { return in_seat_; }
    double ivo() const { return ivo_; }
    double ivc() const { return ivc_; }
    double clearance() const { return vc_; }
    double swept() const { return vd_; }

private:
    static constexpr int kMax = 16;

    double rate_;
    Rng* rng_;
    Layout layout_;
    Build build_;
    int n_ = 0, sides_ = 0;
    double ph_ = 0, last_ = 0, boost_ = 0, shaft_ = Shaft::kRest, blown_ = 0, peak_ = 0;
    bool vented_ = true;
    double shaft2_ = Shaft::kRest, joining_ = 0, sag_ = 0;
    bool joined_ = false, handing_ = false;
    void in_turn(int n, double rpm, double charge);
    double vd_ = 0, bore_ = 0, vc_ = 0, in_curtain_ = 0, in_seat_ = 0, ex_curtain_ = 0, ex_seat_ = 0;
    double evo_ = 0, evc_ = 0, ivo_ = 0, ivc_ = 0, runner_ = 0;
    std::uint64_t step_ = 0;
    std::array<double, kMax> at_{}, pivo_{}, way_{}, arrived_{}, m_{}, u_{}, burnt_{}, heat_{}, left_{}, was_{};
    std::array<int, kMax> side_{};
    std::array<bool, kMax> drawing_{};
    std::array<float, 3 * kMax> spell_{};
    std::vector<double> pipe_, volume_, heard_, pcol_, tz_, gone_, cz_;
    std::vector<std::array<float, 1024>> far_;
    std::vector<std::array<float, 2048>> ring_;
};

} // namespace gt4r::audio::engine_synth
