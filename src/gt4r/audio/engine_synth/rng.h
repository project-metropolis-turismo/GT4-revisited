#pragma once

// A small seeded generator for the live engine sound: the same seed gives the same engine.

#include <cmath>
#include <cstdint>

namespace gt4r::audio::engine_synth {

class Rng {
public:
    explicit Rng(std::uint32_t seed) : s_(seed ? seed : 1) {}

    // 0 <= x < 1.
    double next() {
        s_ += 0x6d2b79f5u;
        std::uint32_t t = s_;
        t = (t ^ (t >> 15)) * (t | 1u);
        t ^= t + (t ^ (t >> 7)) * (t | 61u);
        return double(t ^ (t >> 14)) / 4294967296.0;
    }
    // -1 <= x < 1.
    double uniform() { return 2 * next() - 1; }
    // Mean 0, deviation 1.
    double normal() {
        if (has_spare_) {
            has_spare_ = false;
            return spare_;
        }
        double u = 0;
        while (u < 1e-12) u = next();
        const double r = std::sqrt(-2 * std::log(u)), a = 2 * kPi * next();
        spare_ = r * std::sin(a);
        has_spare_ = true;
        return r * std::cos(a);
    }

    static constexpr double kPi = 3.14159265358979323846;

private:
    std::uint32_t s_;
    double spare_ = 0;
    bool has_spare_ = false;
};

} // namespace gt4r::audio::engine_synth
