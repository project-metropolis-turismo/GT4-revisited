#include "gt4r/audio/engine_synth/lobed_blower.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace gt4r::audio::engine_synth {
namespace {
constexpr double kPi = std::numbers::pi, kAir = 1.2, kGamma = 1.4, kAtmosphere = 101325;
// How wide the gap opens for the lobe's travel, how uneven the delivery is, and how much hiss goes with the rush
// (measured on a blower alone on a bench).
constexpr double kGap = 1.1, kRipple = 0.13, kHiss = 0.5;
// How deep the cylinders' gulps empty the outlet, and how long the pressure takes to follow (s).
constexpr double kShake = 0.3, kFollows = 0.03;
} // namespace

void LobedBlower::run(float* out, int n, const Lobes& kind, double step, double over, double gain, const float* asked, const float* white) {
    const double twice = 2 * rate_, each = 1.0 / (2 * kind.lobes), volume = kind.liters * 1e-3 * each;
    const double reach = 0.042 * std::cbrt(kind.liters / 1.2), length = volume / (reach * reach * 1.3), wide = kGap * length * reach * 2 * kPi * each;
    const double ripple = (kRipple / (kind.lobes * kind.lobes)) * 2 * volume * step * rate_;
    const auto pole = [&](double hz) { return 1 - std::exp((-2 * kPi * hz) / rate_); };
    const double low = pole(700), high = pole(6500), smooth = pole(9000), follows = 1 - std::exp(-1 / (kFollows * rate_));
    double a[Lobes::kMost], b[Lobes::kMost], g[Lobes::kMost];
    for (int i = 0; i < kind.count; i++) {
        const double r = std::exp((-kPi * kind.rings[i].width) / rate_);
        a[i] = 2 * r * std::cos((2 * kPi * kind.rings[i].pitch) / rate_), b[i] = r * r, g[i] = 2 * kind.rings[i].strength * (1 - r);
    }
    for (int k = 0; k < n; k++) {
        over_ += follows * (over - over_);
        gain_ += follows * (gain - gain_);
        const double outlet = 1 + std::max(0.0, over_ - 1) * std::max(0.0, 1 - kShake * asked[k]);
        double made = 0, rush = 0;
        // (two steps a sample: the slam is sharper than one)
        for (int o = 0; o < 2; o++) {
            turn_ += step / 2;
            if (turn_ >= 1) turn_ -= 1, count_ ^= 1, pocket_[2] = pocket_[1], pocket_[1] = pocket_[0], pocket_[0] = 1;
            double back = 0;
            for (int j = 0; j < 3; j++) {
                const double open = (1 + ((count_ ^ (j & 1)) != 0 ? kind.uneven : -kind.uneven)) * wide * (turn_ + j), d = outlet - pocket_[j];
                const double speed = std::copysign(std::sqrt((2 * kAtmosphere * std::abs(d)) / (kAir * outlet)), d);
                double q = 0.7 * open * speed, up = (kGamma * outlet * q) / (volume * twice);
                if (std::abs(up) > std::abs(d)) q *= d / up, up = d;
                pocket_[j] += up;
                back += q;
                rush += open * std::abs(speed * speed * speed);
            }
            const double flow = back + ripple * std::cos(2 * kPi * turn_);
            made += (flow - was_) * twice;
            was_ = flow;
        }
        top_ += smooth * (0.5 * made - top_);
        air_[0] += high * (0.02 * kHiss * white[k] * std::sqrt(rush) - air_[0]);
        air_[1] += low * (air_[0] - air_[1]);
        const double s = 0.004 * top_ + air_[0] - air_[1];
        double v = kind.through * s;
        for (int i = 0; i < kind.count; i++) {
            const double y = s + a[i] * ring_[2 * i] - b[i] * ring_[2 * i + 1];
            v += g[i] * (y - ring_[2 * i + 1]);
            ring_[2 * i + 1] = ring_[2 * i];
            ring_[2 * i] = y;
        }
        if (started_ < 1) started_ = std::min(1.0, started_ + 10 / rate_);
        out[k] = float(out[k] + gain_ * std::max(0.0, 2 * started_ - 1) * v);
    }
}

} // namespace gt4r::audio::engine_synth
