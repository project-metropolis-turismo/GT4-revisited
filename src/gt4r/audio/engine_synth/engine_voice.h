#pragma once

// The live engine sound's exhaust side, from the engine's revs and throttle to what the loudspeaker gets:
//  EngineVoice: the gas that leaves the engine (gas_source.h), made into the signal the exhaust is fed with;
//  ExhaustPipe: the exhaust (exhaust_pipe.h);
//  Leveler: what comes out of the exhaust brought to the loudness wanted for the revs and the load;
//  EngineSound: the three in a row.

#include "gt4r/audio/engine_synth/exhaust_pipe.h"
#include "gt4r/audio/engine_synth/gas_source.h"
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

// How the engine is heard.
struct Sound {
    double jitter = 0.1;    // each sample a little off its moment: a fuzz, and most of the sound above 4 kHz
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
};

// How loud the engine is at these revs and this load (0 shut .. 1 full).
double loudness(const Sound& sound, double rpm, double redline, double load);
// The exhaust's level as set, less what a turbine takes of it: up to 8 dB with all of its sound through the turbine.
double exhaust_level(const Sound& sound, const Build& build);
// Rounds what would go over full scale: nothing is changed up to 0.6, and from there the sound bends toward 1
// without reaching it.
float soft_clip(float v);
// The leveler's pace at these revs: it listens over two engine cycles, long enough to leave each firing its own
// weight, short enough to follow a lift of the throttle at high revs.
double level_pace(double rate, double rpm);

class Leveler {
public:
    // Brings in[0..n) to the level `want`, sample by sample, into out[0..n). in and out may be the same.
    void process(const float* in, double want, double pace, float* out, int n);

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
    void process(float* out, int n, double rpm0, double rpm1, double load, double idle, double charge, bool fuel);

private:
    double rate_;
    Rng rng_;
    Sound sound_;
    GasSource gas_;
    std::array<float, 32> hist_{};
    int hw_ = 0;
    double z_top_[2] = {0, 0}, z_air_[2] = {0, 0};
    double prev_ = 0, steady_ = 0, shake_ = 0, even_ = 0;
};

// What the engine is doing over one block.
struct Running {
    double rpm0 = 1000, rpm1 = 1000; // the revs as the block begins and ends
    double load = 0;                 // what is heard of the pedal, 0..1
    double charge = 0;               // the throttle's opening as the engine has it, 0..1
    bool fuel = true;                // false while the fuel is cut
    double idle = 900, limit = 8000; // the engine's idle speed and rev limit
};

class EngineSound {
public:
    EngineSound(double rate, const Layout& layout, const Build& build, const Sound& sound, const PipeSpec& pipe, std::uint32_t seed = 7);

    // Fills out[0..n) with the engine's sound, full scale 1.
    void render(float* out, int n, const Running& running);

    EngineVoice& voice() { return voice_; }

private:
    double rate_;
    EngineVoice voice_;
    ExhaustPipe pipe_;
    Leveler leveler_;
    std::vector<float> raw_;
};

} // namespace gt4r::audio::engine_synth
