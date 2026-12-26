#include "gt4r/audio/engine_synth/engine_voice.h"

#include <algorithm>
#include <cmath>

namespace gt4r::audio::engine_synth {

namespace {

constexpr double kPi = 3.14159265358979323846;
// The leveler listens over this many engine cycles.
constexpr double kLevelCycles = 2;

double clamp(double x, double lo, double hi) { return x < lo ? lo : x > hi ? hi : x; }
double pole(double hz, double rate) { return 1 - std::exp((-2 * kPi * std::min(hz, 0.45 * rate)) / rate); }

} // namespace

double loudness(const Sound& sound, double rpm, double redline, double load) {
    return sound.loudness * (0.35 + 0.65 * std::pow(std::min(1.0, rpm / redline), 0.8)) * (sound.off + (1 - sound.off) * load);
}

double exhaust_level(const Sound& sound, const Build& build) {
    const double taken = build.turbo && build.boost > 0 ? 0.6 * clamp(sound.turbine, 0, 1) : 0;
    return (sound.exhaust_on ? sound.exhaust_volume : 0) * (1 - taken);
}

float soft_clip(float v) {
    const float a = v < 0 ? -v : v;
    if (a <= 0.6f) return v;
    const float y = float(0.6 + 0.4 * std::tanh((double(a) - 0.6) / 0.4));
    return v < 0 ? -y : y;
}

double level_pace(double rate, double rpm) { return 1 - std::exp(-rpm / (120 * kLevelCycles * rate)); }

void Leveler::process(const float* in, double want, double pace, float* out, int n) {
    for (int k = 0; k < n; k++) {
        const double x = in[k];
        mean_ += pace * (x * x - mean_);
        gain_ += std::min(1.0, 2 * pace) * (std::min(4000.0, want / (std::sqrt(mean_) + 1e-9)) - gain_);
        out[k] = float(std::tanh(x * gain_)); // (peaks rounded, never clipped)
    }
}

EngineVoice::EngineVoice(double rate, const Layout& layout, const Build& build, const Sound& sound, std::uint32_t seed)
    : rate_(rate), rng_(seed), sound_(sound), gas_(rate, layout, build, rng_) {}

void EngineVoice::process(float* out, int n, double rpm0, double rpm1, double load, double idle, double charge, bool fuel) {
    const Sound& s = sound_;
    const double rpm = 0.5 * (rpm0 + rpm1);
    const double a_top = pole(s.top, rate_), a_air = pole(2000, rate_), a_steady = pole(20, rate_);
    // (rad/s: the flow weighs as much as its rate of change at 400 Hz x the setting)
    const double low = 2 * kPi * 400 * s.low;

    GasSource::Step step;
    step.charge = charge;
    step.fuel = fuel;
    step.rough = clamp((2.2 * idle - rpm) / (1.2 * idle), 0, 1);
    step.uneven = s.uneven;
    step.speed = 420 + 130 * load;
    step.steepen = s.steepen;
    step.fainter = s.sides;
    step.apart = s.apart;
    step.rounded = s.turbine;
    step.crossed = s.crossed == Crossed::X ? 2 : s.crossed == Crossed::Balance ? 1 : 0;
    gas_.set_vented(s.lift != Lift::Flutter);
    gas_.run(out, n, rpm0, rpm1, step);

    // (the gas's flow is counted against the engine's own breathing, so it moves less with the revs)
    const double even = 0.0017 / (std::pow(rpm / 3000, 0.75) * (fuel ? 0.3 + 0.7 * std::pow(charge, 0.8) : 0.7));
    const double even0 = even_ != 0 ? even_ : even;
    even_ = even;
    for (int k = 0; k < n; k++) {
        const double pulse = out[k];
        z_top_[0] += a_top * (pulse - z_top_[0]);
        z_top_[1] += a_top * (z_top_[0] - z_top_[1]);
        // No sample quite at its moment.
        hw_ = (hw_ + 1) & 31;
        hist_[hw_] = float(z_top_[1]);
        const double shake = rng_.normal(); // (two samples' worth: the shaking has little above 10 kHz)
        const double late = clamp(2.25 + 2.6 * s.jitter * (shake + shake_) * 0.7071067811865476, 0, 28);
        const int j = int(late);
        const double part = late - j;
        shake_ = shake;
        const double f = hist_[(hw_ - j) & 31] * (1 - part) + hist_[(hw_ - j - 1) & 31] * part;
        z_air_[0] += a_air * (rng_.uniform() - z_air_[0]);
        z_air_[1] += a_air * (z_air_[0] - z_air_[1]);
        // (the low notes' weight: under its frequency the flow itself is heard with its rate of change, which is
        // all that is heard above; the flow's steady part is left out)
        steady_ += a_steady * (f - steady_);
        out[k] = float((even0 + ((even - even0) * k) / n) *
                       (s.edge * ((f - prev_) * rate_ + low * (f - steady_)) + (1 - s.edge) * f * (s.air * z_air_[1] + (1 - s.air))));
        prev_ = f;
    }
}

EngineSound::EngineSound(double rate, const Layout& layout, const Build& build, const Sound& sound, const PipeSpec& pipe, std::uint32_t seed)
    : rate_(rate), voice_(rate, layout, build, sound, seed), pipe_(rate, pipe) {
    raw_.reserve(4096);
}

void EngineSound::render(float* out, int n, const Running& r) {
    if (int(raw_.size()) < n) raw_.resize(n);
    voice_.process(raw_.data(), n, r.rpm0, r.rpm1, r.load, r.idle, r.charge, r.fuel);
    pipe_.run(raw_.data(), raw_.data(), n);
    const Sound& s = voice_.sound();
    const double want = exhaust_level(s, voice_.gas().build()) * loudness(s, r.rpm1, r.limit, r.load);
    leveler_.process(raw_.data(), want, level_pace(rate_, r.rpm1), out, n);
    for (int k = 0; k < n; k++) out[k] = soft_clip(out[k]);
}

} // namespace gt4r::audio::engine_synth
