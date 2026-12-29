#pragma once

// An exhaust built from what it is made of, for the live engine sound: what is heard at the tail of the gas that
// enters at the engine's end.
//
// The pipe is a line of stretches, each carrying one wave toward the tail and one back toward the engine. A puff of
// gas at the engine's end sends a wave down the pipe; the open end sends most of it back upside down (less of the
// high notes, which leave), the engine's end sends it down again, and each time it reaches the tail what leaves is
// heard. Where the pipe's width changes, part of a wave is sent back. Catalytic converters and silencers stand
// along the pipe and take their share of what passes; the pipe's own metal rings with each pulse.
//
// An open pipe of one width answers a single puff with unit energy; with parts it is quieter by half of what
// (in decibels) they take from the same puff.

#include <array>
#include <vector>

namespace gt4r::audio::engine_synth {

// What stands at one of the silencers' places.
//  Through: a straight-through silencer, a holed pipe wrapped in wadding: the low notes pass, the high ones are
//   soaked up.
//  Chamber: a chambered silencer, a box much wider than the pipe: it holds back the notes that fit it badly and
//   soaks up part of what rings inside.
//  Resonator: a small side chamber tuned to one low note, which it takes out.
enum class Silencer { None, Through, Chamber, Resonator };

// The pipe's width along its length.
//  Step: wider from the middle on. Megaphone: a cone that opens over the last seventh. Narrow: a tail pipe of half
//  the area.
enum class Shape { Plain, Step, Megaphone, Narrow };

// The pipe's metal: new steel rings a little; worn steel hardly at all, and dulls the sound; titanium rings long
// and bright.
enum class Metal { Steel, Worn, Titanium };

// The exhaust as built. length: from the engine to the tail, m; diameter: inside, m; cats: catalytic converters
// near the engine (0 to 2); silencers: from the middle to the tail; bends: how many (4 is usual).
struct PipeSpec {
    double length = 3.3;
    double diameter = 0.057;
    int cats = 0;
    std::array<Silencer, 3> silencers{};
    Shape shape = Shape::Plain;
    double bends = 4;
    Metal metal = Metal::Steel;
};

class ExhaustPipe {
public:
    // rate: the audio rate.
    ExhaustPipe(double rate, const PipeSpec& spec);

    // Takes in[0..n), the gas at the engine's end, and fills out[0..n) with what is heard at the tail. in and out
    // may be the same.
    void run(const float* in, float* out, int n);
    // The pipe at rest again.
    void reset();

    // What the pipe gives for a single puff of 1: at most half a second, cut where what is left is under a
    // millionth of the whole.
    static std::vector<float> response(double rate, const PipeSpec& spec);

private:
    struct Stretch {
        double area = 1, gain = 1, wall = 1, mix = 0;
        bool box = false;
        int whole = 1, size = 5, w = 0;
        double part = 0, zd = 0, zu = 0;
        std::vector<double> down, up;
        // What is passed through at this stretch's end: 0 nothing, 1 a converter or a straight-through silencer,
        // 2 a resonator.
        int pass = 0;
        double keeps = 1, top = 1, pole = 1, pz[2] = {0, 0};
        double dip[5] = {0, 0, 0, 0, 0}, dz[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    };
    struct Note {
        double c1 = 0, c2 = 0, g = 0, y1 = 0, y2 = 0;
    };
    // The pipe before its loudness is set: one sample in; the gas's sound and the wall's ring out.
    struct Line {
        std::vector<Stretch> stretches;
        std::vector<Note> notes;
        std::vector<double> arrive_down, arrive_up;
        double inlet = 0, a_end = 0, a_in = 0, a_far = 0, a_top = 0, wide = 1;
        double z_end = 0, z_in = 0, z_far = 0, z_top = 0;
        Line(double rate, const PipeSpec& spec);
        void step(double x, double& gas, double& wall);
        void reset();
    };
    // A puff of 1 through a line at rest: the energy of the gas's sound with the wall's ring at its level
    // (which is returned in share), over half a second.
    static double ring(Line& line, double rate, const PipeSpec& spec, double& share, std::vector<float>* kept);
    static bool bare(const PipeSpec& spec); // no converter, silencer or cone
    static bool plain(const PipeSpec& spec); // and of the usual bends and metal

    Line line_;
    double share_ = 0, gain_ = 1;
};

} // namespace gt4r::audio::engine_synth
