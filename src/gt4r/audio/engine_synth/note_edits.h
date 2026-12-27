#pragma once

// Edits by note of a live engine sound: up to four notes of the whole sound lowered, raised or taken out. Each is one
// filter, in a row, on what has left the exhaust and the intake.

#include <array>
#include <vector>

namespace gt4r::audio::engine_synth {

// at: the note, in Hz, or with `follows` in times a turn of the crank, so that it goes with the revs. gain: dB, -40
// to 12; -40 takes the note out. q: how narrow (16 narrow, 5 medium, 1.6 wide).
struct NoteEdit {
    double at = 0;
    double gain = 0;
    double q = 5;
    bool follows = false;
};

class NoteEdits {
public:
    static constexpr int kMost = 4;
    static constexpr double kOut = -40, kRaised = 12;

    // Edits that change nothing are left out, and those past kMost.
    NoteEdits(double rate, const std::vector<NoteEdit>& edits);

    bool empty() const { return edits_.empty(); }

    // Filters x[0..n) and y[0..n), two sounds heard together, in place; rpm0..rpm1: the revs over them. A note that
    // follows the revs glides to its place.
    void run(float* x, float* y, int n, double rpm0, double rpm1);

private:
    struct State {
        double z1 = 0, z2 = 0;
    };

    struct Edit {
        NoteEdit edit;
        double hz = 0;
        std::array<State, 2> states{};
    };

    double note(const NoteEdit& e, double rpm) const;

    double rate_;
    std::vector<Edit> edits_;
    bool started_ = false;
};

} // namespace gt4r::audio::engine_synth
