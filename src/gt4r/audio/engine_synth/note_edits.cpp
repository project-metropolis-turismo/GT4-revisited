#include "gt4r/audio/engine_synth/note_edits.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace gt4r::audio::engine_synth {

namespace {

// The samples a note stands still for, and about how long it takes to reach a new place, seconds.
constexpr int kBlock = 128;
constexpr double kGlide = 0.015;

} // namespace

NoteEdits::NoteEdits(double rate, const std::vector<NoteEdit>& edits) : rate_(rate) {
    for (const NoteEdit& e : edits) {
        if (int(edits_.size()) == kMost) break;
        if (!(e.at > 0) || e.gain == 0 || !std::isfinite(e.gain)) continue;
        NoteEdit held = e;
        held.gain = std::clamp(e.gain, kOut, kRaised);
        held.q = std::clamp(e.q, 0.1, 50.0);
        edits_.push_back({held});
    }
}

double NoteEdits::note(const NoteEdit& e, double rpm) const {
    return std::clamp(e.follows ? e.at * std::max(rpm, 1.0) / 60 : e.at, 20.0, 0.45 * rate_);
}

void NoteEdits::run(float* x, float* y, int n, double rpm0, double rpm1) {
    if (edits_.empty()) return;
    for (int from = 0; from < n; from += kBlock) {
        const int count = std::min(kBlock, n - from);
        const double rpm = rpm0 + (rpm1 - rpm0) * double(from + count) / n;
        const double share = 1 - std::exp(-count / (kGlide * rate_));
        for (Edit& e : edits_) {
            const double to = note(e.edit, rpm);
            e.hz = started_ ? e.hz + (to - e.hz) * share : to;
            // A peak or a dip of `gain` at the note (or, taken out, nothing left of it) and nothing far from it.
            const double w = 2 * std::numbers::pi * e.hz / rate_, alpha = std::sin(w) / (2 * e.edit.q), middle = -2 * std::cos(w);
            double b0 = 1, b2 = 1, a0 = 1 + alpha, a2 = 1 - alpha;
            if (e.edit.gain > kOut) {
                const double height = std::pow(10.0, e.edit.gain / 40);
                b0 = 1 + alpha * height, b2 = 1 - alpha * height;
                a0 = 1 + alpha / height, a2 = 1 - alpha / height;
            }
            const double B0 = b0 / a0, B1 = middle / a0, B2 = b2 / a0, A2 = a2 / a0;
            float* const both[2] = {x + from, y + from};
            for (int s = 0; s < 2; ++s) {
                State z = e.states[size_t(s)];
                float* const v = both[s];
                for (int k = 0; k < count; ++k) {
                    const double in = v[k], out = B0 * in + z.z1;
                    z.z1 = B1 * in - B1 * out + z.z2;
                    z.z2 = B2 * in - A2 * out;
                    v[k] = float(out);
                }
                e.states[size_t(s)] = z;
            }
        }
        started_ = true;
    }
}

} // namespace gt4r::audio::engine_synth
