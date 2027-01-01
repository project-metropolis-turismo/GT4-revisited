#pragma once

// From pascals at one meter to a level for a loudspeaker: two real decibels become one, by a slow measure of what the
// ear hears, so that the idle is still heard beside a full throttle 35 dB louder (down to about 60 dB, a silenced idle); the highest
// peaks are rounded.

#include <algorithm>
#include <cmath>

namespace gt4r::audio::engine_synth {

class ListeningLevel {
public:
    // x[0..n) in place, and `beside` (may be null), a second sound of the same engine, by the same gain.
    void run(float* x, float* beside, int n) {
        const auto rounded = [](float v) {
            const float m = std::fabs(v);
            return m > 0.8f ? std::copysign(0.8f + 0.18f * std::tanh((m - 0.8f) / 0.18f), v) : v;
        };
        for (int k = 0; k < n; k++) {
            float v = x[k];
            for (float& h : low_) h += (v - h) * 0.00235f, v -= h; // under 18 Hz: not heard
            float e = v;
            ear_[0] += (e - ear_[0]) * 0.0141f, e -= ear_[0];
            ear_[1] += (e - ear_[1]) * 0.092f, e -= ear_[1];
            ear_[2] += (e - ear_[2]) * 0.8f, e = ear_[2];
            const float p = e * e * 1.6f;
            loud_ += (p - loud_) * (p > loud_ ? 0.0006f : 0.0003f);
            const float gain = 0.0045f * std::min(40.0f, 1 / std::sqrt(std::sqrt(loud_ / 820 + 1e-12f)));
            x[k] = rounded(v * gain);
            if (beside) beside[k] = rounded(beside[k] * gain);
        }
    }

private:
    float low_[2] = {}, ear_[3] = {}, loud_ = 1e-6f;
};

} // namespace gt4r::audio::engine_synth
