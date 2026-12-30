#pragma once

// The live engine sound, from the engine's revs and throttle to what the loudspeaker gets:
//  EngineVoice: the gas that leaves the engine (gas_source.h), made into the signal the exhaust is fed with, and
//   with it the intake's and the chargers' own sounds, which go straight to the loudspeaker;
//  ExhaustPipe: the exhaust (exhaust_pipe.h);
//  Leveler: what comes out of the exhaust brought to the loudness wanted for the revs and the load;
//  EngineSound: the three in a row.

#include "gt4r/audio/engine_synth/exhaust_pipe.h"
#include "gt4r/audio/engine_synth/gas_source.h"
#include "gt4r/audio/engine_synth/intake_pipes.h"
#include "gt4r/audio/engine_synth/lobed_blower.h"
#include "gt4r/audio/engine_synth/note_edits.h"
#include "gt4r/audio/engine_synth/rng.h"

#include <array>
#include <cstdint>
#include <vector>

namespace gt4r::audio::engine_synth {

// What a lift of the throttle on boost gives. Recirculating: a valve feeds the air back to the intake, hardly heard.
// Valve: a valve lets it out, one breath. Flutter: with no valve the charge goes back through the turbo in bursts.
enum class Lift { Recirculating, Valve, Flutter };

// What joins the two sides' pipes in the middle.
enum class Crossed { None, Balance, X };

// An intake's kind (intake_pipes.h has what each is made of).
enum class Intake {
    Carburetor,       // one carburetor on a manifold
    Carburetors,      // one a cylinder
    PortStreet,       // port injection behind a plenum and an air box
    PortRace,         // port injection, a small plenum, open
    DirectStreet,     // direct injection: as port injection, with the injectors' tick
    DirectRace,
    ThrottlesStreet,  // a throttle for each cylinder, in an air box
    ThrottlesBox,     // the same with short runners, as on a race engine
    ThrottlesLong,    // in a long air box that rings
    ThrottlesRace,    // open trumpets
};
const IntakeKind& intake_kind(Intake intake);

// How the engine is heard.
struct Sound {
    double jitter = 0.1;    // each sample a little off its moment: a fuzz, and most of the sound above 4 kHz
    double chop = 0;        // the chop at low revs: how deep the holes between the bursts are, 0..1
    Chop bursts = Chop::Short; // which bursts
    double idles = 0;       // rpm the sound idles at where the car's own idle is lower (0: as the car does)
    double uneven = 0.3;    // each cylinder's good and bad spells
    double top = 1200;      // Hz: the gas's flow has nothing above it
    double edge = 0.01;     // the share of the flow's rate of change
    double low = 0;         // the low notes' weight, 0..1: how far up (x 400 Hz) the flow itself is heard
    double sides = -1;      // how much fainter the far side's pipe is heard, 0..1 (under 0: as the layout has it)
    double apart = 0;       // how much farther away the far side's pipe is, m
    double air = 1;         // the gas's turbulence
    double off = 0.5;       // loudness with the throttle shut, against full throttle
    double loudness = 0.16; // the level at the redline, full throttle
    double steepen = 1;     // how much a strong pulse sharpens on its way down the pipe (0: not at all)
    bool exhaust_on = true;
    double exhaust_volume = 1; // against the loudness above
    double turbine = 0.5;      // how much a turbine rounds the exhaust's pulses, 0..1
    Crossed crossed = Crossed::None;
    Lift lift = Lift::Recirculating;
    // The intake's and the chargers' own sounds.
    bool intake_on = false;
    double intake_volume = 0.5; // the intake's pulses at full throttle, against the exhaust's loudness
    Intake intake = Intake::PortStreet;
    double runner = 0.38;       // m: each cylinder's intake runner, valve to mouth
    bool unequal = false;       // the runners of different lengths
    bool plastic = false;       // plastic runners ring less, and duller, than metal ones
    double suction = 0.5;       // the air's own noise: the rush with each gulp, the jet at the throttle
    bool turbo_on = false;
    double spool_volume = 0.5;   // the turbo's whistle
    double blower_volume = 0.5;  // a supercharger's whine
    double handover = 4500;      // rpm over which a turbo beside a supercharger can take the engine over from it
    double blowoff_volume = 0.5; // the charge let go when the throttle shuts on boost
    double lift_tone = 1;        // the flutter's pitch, against the turbo's whistle (under 1: deeper)
};

// How loud the engine is at these revs and this load (0 shut .. 1 full).
double loudness(const Sound& sound, double rpm, double redline, double load);
// The exhaust's level as set, less what a turbine takes of it: up to 8 dB with all of its sound through the turbine.
double exhaust_level(const Sound& sound, const Build& build);
// With a sharp chop the pulses leave the engine sharp where it chops: the settings as they are there.
Sound sharpened(const Sound& sound, double rpm, double charge);
// Rounds what would go over full scale: nothing is changed up to 0.6, and from there the sound bends toward 1
// without reaching it.
double soft_clip(double v);
// The leveler's pace at these revs: it listens over two engine cycles, long enough to leave each firing its own
// weight, short enough to follow a lift of the throttle at high revs.
double level_pace(double rate, double rpm);

class Leveler {
public:
    // Brings in[0..n) to the level `want`, sample by sample, into out[0..n). in and out may be the same. by, when
    // given, is what the level is taken from in place of in.
    void process(const float* in, double want, double pace, float* out, int n, const float* by = nullptr);

private:
    double mean_ = 1e-4, gain_ = 0;
};

class EngineVoice {
public:
    EngineVoice(double rate, const Layout& layout, const Build& build, const Sound& sound, std::uint32_t seed = 7);

    void set_sound(const Sound& sound) { sound_ = sound; }
    const Sound& sound() const { return sound_; }
    GasSource& gas() { return gas_; }
    const GasSource& gas() const { return gas_; }

    // Fills out[0..n) with the signal for the exhaust while the revs go from rpm0 to rpm1. load: what is heard of
    // the pedal (0 shut .. 1 full); idle: the engine's idle speed, for how rough it runs near it; charge: the
    // throttle's opening as the engine has it (the pedal, or what holds the idle); fuel: false while it is cut.
    // direct, when given, takes the intake's and the chargers' own sounds, 1 being the exhaust's loudness at full
    // throttle; limit: the rev limit.
    void process(float* out, int n, double rpm0, double rpm1, double load, double idle, double charge, bool fuel,
                 float* direct = nullptr, double limit = 8000);

    // Bursts of flutter so far.
    int bursts() const { return bursts_; }

private:
    double rate_;
    Rng rng_;
    Sound sound_;
    GasSource gas_;
    std::array<float, 32> hist_{};
    int hw_ = 0;
    double z_top_[2] = {0, 0}, z_air_[2] = {0, 0};
    double prev_ = 0, steady_ = 0, shake_ = 0, even_ = 0, breath_ = 0;

    // The intake's and the chargers' own sounds for the block the gas simulation just made.
    void others(float* direct, int n, double rpm0, double rpm1, double charge, double limit);
    static constexpr int kMax = IntakePipes::kMax;
    IntakePipes pipes_;
    double phase_ = 0; // the gas simulation's turning as the block began
    LobedBlower lobed_;
    bool bypass_ = false; // the valve that lets the air round a blower with a turbo beside it, and how far open it is
    double passed_ = 0;
    double wanted_ = 0, turning_ = 0; // s: how much longer a blower's clutch holds, and how near the crank's speed it turns
    std::vector<float> noise_, heard_, ref_, air_, opened_, drop_, pulses_, asked_, white_;
    std::array<double, kMax> lengths_{}, weights_{}, spread_{}, branch_{}, place_{};
    std::array<int, kMax> ways_{};
    double tick_ = 0, heard_mean_ = 1e-9, ref_mean_ = 1e-9, jet_ = 0;
    Leveler intake_level_;
    // filter states: the air filter 2 3, the throttle's rush 4 5, the pressure across it 6, the jet 7, the
    // whistle's slow wander 8 and the charger's rush 9, the blow-off 10 11, the runners' rush 12 13 14
    double zi_[15] = {};
    double spin_ = 0, blow_ = 0, blow_age_ = 0, duck_ = 0, was_charge_ = 0, held_charge_ = 0, whine_ = 0;
    double res_[3] = {}, bed_level_ = 0, bed_amp_ = 0, pf_[3] = {}, fz_[2] = {}, wz_[2] = {}, wz2_[2] = {}, spin2_ = 0, hz_[2] = {};
    static constexpr int kLines = 2;
    double line_step_[kLines] = {}, line_amp_[kLines] = {}, line1_[kLines] = {}, line2_[kLines] = {}, line_turn_[kLines] = {};
    // The charge pipe: the flow through the compressor and the pressure held, as shares of full boost's.
    double flow_ = 0, head_ = 0, since_back_ = 1e9;
    bool back_ = false;
    int bursts_ = 0;
};

// What the engine is doing over one block.
struct Running {
    double rpm0 = 1000, rpm1 = 1000; // the revs as the block begins and ends
    double load = 0;                 // what is heard of the pedal, 0..1
    double charge = 0;               // the throttle's opening as the engine has it, 0..1
    bool fuel = true;                // false while the fuel is cut
    double idle = 900, limit = 8000; // the engine's idle speed and rev limit
};

// The revs the sound is made at: a car whose sound idles higher than its engine (idles over idle) is heard at that idle,
// and by twice that at its own revs again.
double sound_revs(double rpm, double idle, double idles);

class EngineSound {
public:
    EngineSound(double rate, const Layout& layout, const Build& build, const Sound& sound, const PipeSpec& pipe, std::uint32_t seed = 7,
                const std::vector<NoteEdit>& edits = {});

    // Fills out[0..n) with the engine's sound, full scale 1.
    void render(float* out, int n, const Running& running);
    // The same in its two parts, for a listener who hears them from two places: the exhaust's sound, and the
    // intake's and the chargers' own. Their sum can pass full scale (soft_clip).
    void render(float* exhaust, float* direct, int n, const Running& running);

    const EngineVoice& voice() const { return voice_; }

    EngineVoice& voice() { return voice_; }

private:
    double rate_;
    EngineVoice voice_;
    ExhaustPipe pipe_;
    Leveler leveler_;
    NoteEdits edits_;
    std::vector<float> raw_, direct_;
};

} // namespace gt4r::audio::engine_synth
