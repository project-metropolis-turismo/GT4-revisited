#pragma once
// A supercharger with straight lobes, lobe by lobe. Each lobe carries a pocket of air at the inlet's pressure round to
// the outlet. As the pocket opens, along its whole length at once, the outlet's air slams back into it until the
// pressures are even: a sharp knock a lobe, whose notes the ducting picks from. The same rush hisses, in bursts, a
// lobe at a time. With no pressure to work against there is no slam: only the faint unevenness of the delivery is left.
#include <array>

namespace gt4r::audio::engine_synth {

// lobes a rotor; turns of a rotor for one of the crank; liters moved a turn; uneven, how unlike the two rotors' pockets
// are; level, against the exhaust's; calms, how much of its growth with the revs is taken off; press, bar over the
// inlet's at full throttle (0: the engine's own boost); clutch, whether it can be let go of the crank; through, what is heard past the ducting, and rings, the
// ducting's own notes: pitch (Hz), width (Hz), strength.
struct Lobes {
    struct Ring {
        double pitch, width, strength;
    };
    static constexpr int kMost = 5;
    int lobes;
    double turns, liters, uneven, level, calms, press;
    bool clutch;
    double through;
    int count;
    std::array<Ring, kMost> rings;

    // Pockets given to the outlet in one turn of the crank.
    double pockets() const { return 2 * lobes * turns; }
};

class LobedBlower {
public:
    explicit LobedBlower(double rate) : rate_(rate) {}

    // Adds n samples to out. step: pockets a sample; over: the outlet's pressure, atmospheres; asked: how far each
    // sample's draw of the cylinders is over their mean; white: noise, -1..1.
    void run(float* out, int n, const Lobes& kind, double step, double over, double gain, const float* asked, const float* white);

private:
    double rate_;
    double turn_ = 0; // the lobes' phase: a whole one each pocket
    int count_ = 0;
    double pocket_[3] = {1, 1, 1}; // the pressure in the last three pockets, atmospheres
    double was_ = 0, top_ = 0;
    double over_ = 1, gain_ = 0; // the outlet's pressure (atmospheres) and the loudness, as they follow
    double started_ = 0;         // (it fades in while its first pockets fill)
    double air_[2] = {}, ring_[2 * Lobes::kMost] = {};
};

} // namespace gt4r::audio::engine_synth
