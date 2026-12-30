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

// A valve that feeds the air back to the intake: its breath against one let out to the open air, and how long it
// lasts (s).
constexpr double kRecircLevel = 0.15, kRecircLasts = 0.05;
// The turbo's whistle: the compressor's long blades going by, so many times a turn of the shaft; kMost, where its
// pitch is held (Hz: over it few people hear it); kBand, the width of its ring of noise (Hz); kPure, the share that is a pure note; its level; kShut, what is left of it with
// the throttle shut, when little air goes through the turbo; kTwice, the note an octave up against the note; kRush,
// the air's rush through the turbo.
constexpr double kWhistleMost = 16000, kWhistleBand = 45, kWhistlePure = 0.35, kWhistleLevel = 0.2, kWhistleShut = 0.2;
constexpr double kWhistleTwice = 1.1, kWhistleRush = 0.2;

// A supercharger's whine, by its kind. Its note is the rotors' own: per, the gulps of air they give in one turn of
// the crank; parts, how strong the note and its multiples are; air, the share of it that is noise through a narrow
// ring around the note, the rest pure; level, against the exhaust's at 6000 rpm and full throttle; grows, how it
// grows with the revs; shut, what is left with the throttle shut. A Roots blower carries the air round in lobes, a
// screw blower squeezes it between two screws; a Roots blower with two straight lobes a rotor turns slowly and
// gives a buzz just off the firing note of a four, which beats with it. Blowers with two straight lobes geared up are
// made lobe by lobe instead (lobed_blower.h).
struct Whine {
    double per, parts[8], air, level, grows, shut;
};
constexpr Whine kRoots{12.45, {1, 0.28, 0.16, 0.11, 0.08, 0.06, 0.05, 0.04}, 0.3, 0.64, 0.8, 0.5};
constexpr Whine kRoots2{2.072, {1, 0.8, 0.5, 0.45, 0.35, 0.22, 0.14, 0.13}, 0.3, 0.64, 0.8, 0.5};
constexpr Whine kScrew{11.2, {1, 0.25, 0.32, 0.14, 0.11, 0.1, 0.08, 0.07}, 0.25, 0.56, 0.8, 0.7};
constexpr double kWhineBand = 60;
constexpr Lobes kGearedUp{2, 1.159, 1.8, 0.05, 0.9, 1.4, 0.8, false, 0.35, 5, {{{190, 50, 0.5}, {492, 70, 0.8}, {738, 90, 0.55}, {1230, 180, 0.55}, {2300, 900, 0.5}}}};
constexpr Lobes kRoad{2, 1.39, 1.2, 0.05, 0.9, 1, 0, true, 0.2, 3, {{{350, 90, 0.9}, {545, 120, 0.5}, {1250, 250, 0.6}}}};
// A road car's blower stands still until it is wanted: a magnetic clutch takes it over this throttle opening and lets it
// go when the throttle has been under it for kClutchHolds seconds. It is up to speed in some kClutchBites seconds and runs
// down in kClutchCoasts.
constexpr double kClutchOver = 0.5, kClutchHolds = 4, kClutchBites = 0.08, kClutchCoasts = 0.3;
// Near idle, with the throttle all but shut, a blower has hardly any air to push: it keeps kRestingLeft of its pressure up
// to kRestingFrom rpm, and all of it from kRestingTo rpm or as soon as the throttle is kRestingOpen.
constexpr double kRestingLeft = 0.02, kRestingFrom = 2000, kRestingTo = 3500, kRestingOpen = 0.35;
// With a turbo beside it, a blower is let round by a valve: it opens over the sound's handover revs, once the turbo gives
// kBypassOver times what the blower does, and shuts again when the turbo falls back to it or the revs fall kBypassUnder
// short. The valve takes kBypassMoves seconds, and the blower, still turned by the crank, loses kBypassShare of the
// pressure it works against.
constexpr double kBypassOver = 1.15, kBypassUnder = 300, kBypassMoves = 0.1, kBypassShare = 0.95;

// What a burst of flutter is made of: air whistling, between a noise and a note, around the shaft's tone. The lines
// fall at these ratios of the tone, with these weights; kWheelAir, the noise around the tone; kWheelHiss, the noise
// above; kWheelPuff, the low body of the burst.
constexpr double kWheelLines[2][2] = {{1, 1}, {2, 2}}, kWheelWeights[2] = {1, 0.2};
constexpr double kWheelAir = 0.5, kWheelHiss = 0.7, kWheelPuff = 14;
// The flutter comes from the air itself: the pipe between the compressor and the throttle holds the charge, and the
// compressor can only hold so much pressure for the air it moves (its head: highest at one flow, less on both
// sides, and going with the square of the shaft's speed). With the throttle shut the pipe fills until the
// compressor stalls; the charge then goes back through the wheel, the pipe empties, the wheel takes hold again and
// fills it: one burst each time, as long as the shaft spins fast enough. Two things are followed, the flow through
// the compressor and the pressure in the pipe, both as shares of theirs at full boost.
//  kBeat: the pipe's own note for a turbo of size 1, Hz (it falls as size^kGrows: a bigger turbo has more pipe);
//  kStiff: how the air's weight in the compressor stands to the pipe's volume; kLow: the head at no flow, against
//  the highest; kWide: half the flow at the highest head; kOpen, kLeak: what the throttle passes wide open and shut;
//  kShut: the opening under which it holds the charge back; kFrom, kOver: the shaft's speed where the bursts start
//  to be heard, and how far over it they are whole; kDepth: the flow back that counts as a whole burst; kLevel,
//  kMore, kCap: how loud, how much more with size, and the size where that stops.
namespace charge_pipe {
constexpr double kBeat = 10.8, kGrows = 0.75, kStiff = 0.8, kLow = 0.45, kWide = 0.4, kOpen = 1.15, kLeak = 0.05, kShut = 0.15;
constexpr double kFrom = 0.47, kOver = 0.18, kDepth = 0.3, kLevel = 0.755, kMore = 1.2, kCap = 1.6;
} // namespace charge_pipe
// The flutter as heard. kBand: a line's width (Hz); kWide: the band of the noise around the tone (Hz); kBed: the
// share of the air's noise that stays between the bursts; kPuffLow, kPuffTop: the low body's band (Hz); its level;
// kTone: the bursts' own tone at full shaft speed for a turbo of size 1 (Hz), lower for a bigger one.
constexpr double kFlutterTone = 7000;
constexpr double kFlutterBand = 50, kFlutterWide = 1500, kFlutterBed = 0.35, kFlutterPuffLow = 250, kFlutterPuffTop = 1000, kFlutterLevel = 0.48;

// The air's rush: at the throttle, its band (Hz), how much of a gulp fills it, its level; in the runners, its level
// and its band (Hz).
constexpr double kRushLow = 450, kRushTop = 3200, kRushGulp = 1, kRushLevel = 1.4, kRunnerRush = 4.5, kRunnerLow = 150, kRunnerTop = 900;
constexpr double kManifoldTurns = 6; // how many turns a rotary's manifold takes to follow the throttle
constexpr double kJet = 3.2; // the throttle's jet: its level

constexpr IntakeKind kIntakes[] = {
    {false, 0.5, 0, 2500, 0.22, 2.2, false, 0.16, 0.1, 0.25, 1, 0.3},
    {true, 0, 0, 0, 0.16, 1.6, false, 0, 0.03, 0, 1, 0.3, 0.052, -0.72, 1.8},
    {false, 1.2, 3, 0, 0.38, 1, false, 0.05, 0.05, 0.15, 1, 0.25, 0.42, 0.6, 2.6},
    {false, 0.8, 0, 0, 0.2, 1.1, false, 0.02, 0.025, 0.2, 1, 0.3, 0.42, 0.6, 1.6},
    {false, 1.2, 3, 0, 0.38, 1, true, 0.05, 0.05, 0.15, 1, 0.25, 0.42, 0.6, 2.6},
    {false, 0.8, 0, 0, 0.2, 1.1, true, 0.02, 0.025, 0.2, 1, 0.3, 0.42, 0.6, 1.6},
    {true, 0, 3, 0, 0.26, 1, false, 0, 0.02, 0.25, 2.5, 0.12},
    {true, 0, 3, 0, 0.16, 1.2, false, 0, 0.015, 0.3, 2.5, 0.12},
    {true, 0, 3, 0, 0.14, 0.6, false, 0, 0.015, 0.6, 2.5, 0.12, 0.28, 0.8, 4.2},
    {true, 0, 0, 0, 0.14, 1.3, false, 0, 0.015, 0, 1, 0.3, 0.052, -0.72, 1.8},
};

} // namespace

const IntakeKind& intake_kind(Intake intake) { return kIntakes[int(intake)]; }

double loudness(const Sound& sound, double rpm, double redline, double load) {
    return sound.loudness * (0.35 + 0.65 * std::pow(std::min(1.0, rpm / redline), 0.8)) * (sound.off + (1 - sound.off) * load);
}

Sound sharpened(const Sound& sound, double rpm, double charge) {
    const double x = sound.bursts == Chop::Angry ? chopped_at(sound.chop, rpm, charge) : 0;
    Sound keen = sound;
    keen.top += x * (std::max(sound.top, 8000.0) - sound.top), keen.steepen += x * (std::max(sound.steepen, 2.5) - sound.steepen), keen.turbine -= x * sound.turbine;
    return keen;
}

double exhaust_level(const Sound& sound, const Build& build) {
    const double taken = build.turbo && build.boost > 0 ? 0.6 * clamp(sound.turbine, 0, 1) : 0;
    return (sound.exhaust_on ? sound.exhaust_volume : 0) * (1 - taken);
}

double soft_clip(double v) {
    const double a = v < 0 ? -v : v;
    if (a <= 0.6) return v;
    const double y = 0.6 + 0.4 * std::tanh((a - 0.6) / 0.4);
    return v < 0 ? -y : y;
}

double level_pace(double rate, double rpm) { return 1 - std::exp(-rpm / (120 * kLevelCycles * rate)); }

void Leveler::process(const float* in, double want, double pace, float* out, int n, const float* by) {
    for (int k = 0; k < n; k++) {
        const double x = in[k], m = by ? by[k] : x;
        mean_ += pace * (m * m - mean_);
        gain_ += std::min(1.0, 2 * pace) * (std::min(4000.0, want / (std::sqrt(mean_) + 1e-9)) - gain_);
        out[k] = float(std::tanh(x * gain_)); // (peaks rounded, never clipped)
    }
}

EngineVoice::EngineVoice(double rate, const Layout& layout, const Build& build, const Sound& sound, std::uint32_t seed)
    : rate_(rate), rng_(seed), sound_(sound), gas_(rate, layout, build, rng_), pipes_(rate), lobed_(rate) {
    // Which runners are the longer ones.
    for (int i = 0; i < kMax; i++) spread_[i] = Rng(77 + i).uniform();
    // The manifold's branch each cylinder is on (every other one to fire), and each one's place along its side of
    // the engine: 0, 1, 2 ...
    const int count = gas_.runners();
    std::array<int, kMax> order{}, seen{};
    for (int i = 0; i < count; i++) order[i] = i;
    std::stable_sort(order.begin(), order.begin() + count, [this](int a, int b) { return gas_.at(a) < gas_.at(b); });
    for (int turn = 0; turn < count; turn++) branch_[order[turn]] = turn % 2 ? 1 : -1;
    for (int i = 0; i < count; i++) place_[i] = seen[gas_.side_of(i)]++;
    for (auto* v : {&noise_, &heard_, &ref_, &air_, &opened_, &drop_, &pulses_, &asked_, &white_}) v->resize(1024);
}

void EngineVoice::others(float* direct, int n, double rpm0, double rpm1, double charge, double limit) {
    const Sound& s = sound_;
    const double rate = rate_, rpm = 0.5 * (rpm0 + rpm1);
    const Build& b = gas_.build();
    const int count = gas_.runners();
    double* z = zi_;
    std::fill(direct, direct + n, 0.0f);
    if (int(noise_.size()) < n)
        for (auto* v : {&noise_, &heard_, &ref_, &air_, &opened_, &drop_, &pulses_, &asked_, &white_}) v->resize(n);
    if (s.intake_on) {
        const IntakeKind& kind = intake_kind(s.intake);
        // (one cylinder against half a liter: the larger, the lower the air's noise sounds)
        const double size = std::min(1.6, std::max(0.6, std::cbrt(gas_.swept() / 5e-4)));
        // The air's rush in the runners: a band of noise, each cylinder's own stretch of it.
        const double a_lo = pole(kRunnerLow / size, rate), a_up = pole(kRunnerTop / size, rate);
        for (int k = 0; k < n; k++) {
            const double w = rng_.uniform();
            z[12] += a_lo * (w - z[12]);
            z[13] += a_up * (w - z[12] - z[13]);
            z[14] += a_up * (z[13] - z[14]);
            noise_[k] = float(z[14]);
        }
        // No two runners alike; and each mouth is heard from its own place along the engine (the listener a meter
        // off its first cylinder, to one side): later by the distance, and fainter.
        const double vary = kind.vary + (s.unequal ? 0.22 : 0), pitch = 1.2 * gas_.bore();
        for (int i = 0; i < count; i++) {
            lengths_[i] = s.runner * std::max(0.3, 1 + kind.split * branch_[i] + vary * spread_[i]);
            // (inside a box they mix first)
            const double far = (kind.each && kind.box == 0 ? 0.5 : 0.25) * (place_[i] * pitch + (gas_.side_of(i) ? 0.25 : 0));
            ways_[i] = std::min(400, int(std::floor((far / 343) * rate + 0.5)));
            weights_[i] = 1 / (1 + far);
        }
        float* tmp = heard_.data();
        float* ref = ref_.data();
        IntakePipes::Block block;
        block.gas = &gas_, block.phase = phase_, block.rpm0 = rpm0, block.rpm1 = rpm1, block.charge = charge, block.kind = &kind;
        block.lengths = lengths_.data(), block.weights = weights_.data(), block.ways = ways_.data();
        block.shell = kind.shell * (s.plastic ? 1.4 : 1), block.plastic = s.plastic, block.noise = noise_.data();
        block.rush = kRunnerRush * s.suction * kind.hiss;
        pipes_.run(tmp, ref, air_.data(), opened_.data(), drop_.data(), n, block);
        // (an air filter over an open mouth takes the top off; a charger stands between the intake and the open air)
        if (kind.filter != 0) {
            const double a_filter = pole(kind.filter / size, rate);
            for (int k = 0; k < n; k++) {
                z[2] += a_filter * (tmp[k] - z[2]);
                z[3] += a_filter * (z[2] - z[3]);
                tmp[k] = float(z[3]);
            }
        }
        if (b.boost > 0)
            for (int k = 0; k < n; k++) tmp[k] *= 0.5f;
        if (kind.tick) {
            for (int k = 0; k < n; k++) {
                if (opened_[k] != 0) tick_ = 1;
                if (tick_ > 0.002) {
                    direct[k] = float(direct[k] + 0.12 * s.intake_volume * tick_ * rng_.uniform());
                    tick_ *= 0.985;
                }
            }
        }
        // The level: between the intake as the pipes leave it and the valves' flows unevened, so a plenum or an air
        // box is quieter than open trumpets by about a third (in decibels) of what the pipes alone would make it.
        const double pace = level_pace(rate, rpm);
        double mh = heard_mean_, mr = ref_mean_;
        for (int k = 0; k < n; k++) {
            mh += pace * (double(tmp[k]) * tmp[k] - mh);
            mr += pace * (double(ref[k]) * ref[k] - mr);
            ref[k] = float(std::pow(mh, 0.325) * std::pow(mr, 0.175));
        }
        heard_mean_ = mh, ref_mean_ = mr;
        const float want = float(s.intake_volume * plate_loudness(charge, rpm, limit, kind.each));
        intake_level_.process(tmp, want, pace, pulses_.data(), n, ref);
        // The air's noise. The jet at the throttle: as loud as the pressure across it is large and its gap wide, so
        // it hisses faintly when shut, swells as it is cracked open on a manifold still empty, and dies as the
        // manifold fills; the nearer shut, the higher and narrower its note. The rush: a roar that follows the air
        // drawn.
        const double shut = 1 - charge, gap = std::sqrt(throttle_opening(charge));
        const double fj = 2 * std::sin((kPi * std::min(0.2 * rate, 900 + 5200 * shut * shut)) / rate), qj = 1 / (1 + 5 * shut * shut * shut);
        const double a_hi = pole(kRushLow / size, rate), a_top = pole(kRushTop / size, rate), a_flow = pole(400, rate);
        const double muffle = kind.box != 0 ? 0.4 : 1, gulp = kRushGulp * std::pow(std::min(1.2, rpm / limit), 1.5);
        for (int k = 0; k < n; k++) {
            const double w = rng_.uniform(), air = std::min(3.0, gulp * air_[k]);
            z[6] += a_flow * (std::min(1.0, double(drop_[k])) - z[6]);
            z[4] += a_hi * (w - z[4]);
            z[5] += a_top * (w - z[4] - z[5]);
            // (the jet's band)
            z[7] += fj * jet_;
            const double hp = w - z[7] - qj * jet_;
            jet_ += fj * hp;
            const double jet = kJet * jet_ * qj * gap * std::pow(z[6], 0.75);
            // (the noise's peaks rounded)
            direct[k] = float(direct[k] + (kind.loud * pulses_[k] + 1.5 * std::tanh((s.suction * s.intake_volume * kind.hiss * muffle * (kRushLevel * z[5] * air + jet)) / 1.5)));
        }
    }
    const double most = b.boost > 0 ? b.boost : 0, spool = most != 0 ? clamp(gas_.boost() / most, 0, 1) : 0;
    if (s.turbo_on && most != 0) {
        namespace C = charge_pipe;
        // The throttle shutting on boost lets the charge go: once for each lift.
        held_charge_ = std::max(charge, held_charge_ - (n / rate) / 0.25);
        const bool piped = b.turbo && s.lift == Lift::Flutter, fed = s.lift == Lift::Recirculating;
        if (b.turbo && !piped && charge < 0.12 && was_charge_ >= 0.12 && held_charge_ > 0.45 && spool > 0.2) blow_ = spool, blow_age_ = 0;
        was_charge_ = charge;
        // (the whistle is the shaft's: its pitch goes with the shaft's speed, higher for a smaller wheel, and it is
        // heard as soon as the shaft spins over its floor. Part of it is a pure note, part noise through a narrow
        // ring)
        const double shaft = gas_.shaft();
        const double over = clamp((shaft - Shaft::kFloor) / (1 - Shaft::kFloor), 0, 1);
        // (two turbos in turn: at the same boost a wheel turns faster the more air it moves, so the pitch climbs with the revs)
        const double flows = b.second > 0 ? clamp(0.76 + 0.96 * (rpm / limit - 0.56), 0.65, 1) : 1;
        const double tone = std::min(kWhistleMost, b.turbo_blades * shaft_speed(most, b.turbo_size) * shaft * flows) / rate;
        const double loud = kWhistleLevel * s.spool_volume * over * (kWhistleShut + (1 - kWhistleShut) * std::sqrt(std::max(0.0, charge)));
        const double rush = (b.turbo ? kWhistleRush : 0.08) * s.spool_volume * spool * spool, a_wh = pole(2500, rate);
        const double wr = std::exp((-kPi * kWhistleBand) / rate), wa = 2 * wr * std::cos(2 * kPi * tone);
        const double wg = std::sin(2 * kPi * tone) * std::sqrt((4 * kPi * kWhistleBand) / rate) / 0.577;
        // (two turbos in turn: the second has a whistle of its own, heard from when it is made ready; the two never turn
        // quite alike)
        const bool two = b.second > 0;
        const double over2 = two ? clamp((gas_.second_shaft() - Shaft::kFloor) / (1 - Shaft::kFloor), 0, 1) : 0;
        const double tone2 = two ? std::min(kWhistleMost, 1.03 * b.turbo_blades * shaft_speed(most, b.turbo_size) * gas_.second_shaft() * flows) / rate : 0;
        const double loud2 = two && over > 0 ? 0.75 * kWhistleLevel * s.spool_volume * over2 * (kWhistleShut + (1 - kWhistleShut) * std::sqrt(std::max(0.0, charge))) : 0;
        const double wa2 = 2 * wr * std::cos(2 * kPi * tone2), wg2 = std::sin(2 * kPi * tone2) * std::sqrt((4 * kPi * kWhistleBand) / rate) / 0.577;
        const double own = two ? loud * (1 - 0.25 * gas_.joining()) : loud;
        const double fall = std::exp(-1 / (0.22 * rate)), fall_fed = std::exp(-1 / (kRecircLasts * rate));
        const double a_duck = pole(15, rate), a_bed = pole(8, rate), a_puff_top = pole(kFlutterPuffTop, rate), a_puff_low = pole(kFlutterPuffLow, rate);
        const double ring = std::exp((-kPi * kFlutterBand) / rate);
        // (the charge pipe, when there is no valve to let the charge go)
        const double turning = std::max(0.05, shaft), w_pipe = (2 * kPi * C::kBeat) / std::pow(b.turbo_size, C::kGrows) / rate;
        const double k_flow = w_pipe * C::kStiff, k_head = w_pipe / C::kStiff, rise = (1 - C::kLow) / 2, reach = C::kWide * turning;
        const double most3 = std::min(3.0, most), shut = std::min(1.0, std::max(0.0, charge) / C::kShut);
        const double passes = (C::kLeak + (C::kOpen - C::kLeak) * shut) / (1 + most3), heard = clamp((shaft - C::kFrom) / C::kOver, 0, 1);
        const double tone_hz = ((s.lift_tone != 0 ? s.lift_tone : 1) * kFlutterTone * shaft) / std::pow(b.turbo_size, 0.7);
        if (piped) {
            const double r = std::exp((-kPi * kFlutterWide) / rate);
            res_[0] = 2 * r * std::cos(std::min(3.0, (2 * kPi * tone_hz) / rate));
            res_[1] = r * r;
            res_[2] = kWheelAir * std::sqrt(1 - r * r);
            for (int j = 0; j < kLines; j++) line_step_[j] = std::min(3.0, (2 * kPi * tone_hz * line_turn_[j]) / rate);
        }
        // (a supercharger's whine: its rotors turn with the crank, so its note follows the revs exactly, and it is
        // as loud as the engine is fast and the throttle open; with the throttle shut the air goes round it)
        const Whine* whiner = b.blower == Blower::Roots ? &kRoots : b.blower == Blower::Roots2 ? &kRoots2 : b.blower == Blower::Screw ? &kScrew : nullptr;
        const Lobes* lobes = b.blower == Blower::Roots2Up ? &kGearedUp : b.blower == Blower::Roots2Road ? &kRoad : nullptr;
        const double whine_turn = whiner ? std::min(0.2, ((rpm / 60) * whiner->per) / rate) : 0;
        const double whine = whiner ? whiner->level * s.blower_volume * std::pow(std::min(1.2, rpm / 6000), whiner->grows) *
                                          (whiner->shut + (1 - whiner->shut) * std::sqrt(std::max(0.0, charge)))
                                    : 0;
        const double hr = std::exp((-kPi * kWhineBand) / rate), ha = 2 * hr * std::cos(2 * kPi * whine_turn);
        const double hg = std::sin(2 * kPi * whine_turn) * std::sqrt((4 * kPi * kWhineBand) / rate) / 0.577;
        for (int k = 0; k < n; k++) {
            spin_ += tone * (1 + 0.004 * z[8]);
            if (spin_ >= 1) spin_ -= 1;
            const double w = rng_.uniform();
            z[8] += 0.002 * (w - z[8]);
            z[9] += a_wh * (w - z[9]);
            if (!piped) duck_ += a_duck * (0 - duck_);
            const double ringing = w + wa * wz_[0] - wr * wr * wz_[1];
            wz_[1] = wz_[0];
            wz_[0] = ringing;
            double v = own * (1 - 0.85 * duck_) *
                           (kWhistlePure * (std::sin(2 * kPi * spin_) + (tone < 0.22 ? kWhistleTwice * std::sin(4 * kPi * spin_) : 0)) +
                            (1 - kWhistlePure) * 1.41 * wg * ringing) +
                       rush * z[9];
            if (two) {
                spin2_ += tone2 * (1 + 0.004 * z[8]);
                if (spin2_ >= 1) spin2_ -= 1;
                const double rings = w + wa2 * wz2_[0] - wr * wr * wz2_[1];
                wz2_[1] = wz2_[0];
                wz2_[0] = rings;
                v += loud2 * (1 - 0.85 * duck_) *
                     (kWhistlePure * (std::sin(2 * kPi * spin2_) + (tone2 < 0.22 ? kWhistleTwice * std::sin(4 * kPi * spin2_) : 0)) + (1 - kWhistlePure) * 1.41 * wg2 * rings);
            }
            if (whiner) {
                whine_ += whine_turn * (1 + 0.003 * z[8]);
                if (whine_ >= 1) whine_ -= 1;
                const double air = w + ha * hz_[0] - hr * hr * hz_[1];
                hz_[1] = hz_[0];
                hz_[0] = air;
                double note = 0;
                for (int h = 0; h < 8; h++)
                    if ((h + 1) * whine_turn < 0.45) note += whiner->parts[h] * std::sin(2 * kPi * (h + 1) * whine_);
                v += whine * ((1 - whiner->air) * note + whiner->air * 1.41 * hg * air);
            }
            if (lobes) white_[k] = float(w);
            if (blow_ > 0.003) {
                // (a band of noise that falls in pitch as it dies away)
                const double a_band = pole(1200 + 2600 * std::exp(-blow_age_ / (0.12 * rate)), rate);
                z[10] += a_band * (w - z[10]);
                z[11] += 0.3 * a_band * (z[10] - z[11]);
                // (a valve that feeds the air back to the intake is hardly heard: a short, faint breath)
                v += (fed ? kRecircLevel : 1) * 1.6 * s.blowoff_volume * blow_ * (z[10] - z[11]) * std::min(1.0, blow_age_ / (0.004 * rate));
                blow_ *= fed ? fall_fed : fall;
                blow_age_++;
            }
            if (piped) {
                const double x = std::max(-3.0, std::min(6.0, flow_ / reach)) - 1;
                const double holds = turning * turning * (C::kLow + rise * (1 + 1.5 * x - 0.5 * x * x * x));
                flow_ = std::max(-2.0, std::min(3.0, flow_ + k_flow * (holds - head_)));
                head_ = std::max(-1.0, std::min(3.0, head_ + k_head * (flow_ - passes * (1 + most3 * std::max(0.0, head_)))));
                since_back_++;
                if (flow_ < 0) {
                    if (!back_ && heard > 0) {
                        // (a burst starts: its lines are drawn anew, around the shaft's tone)
                        bursts_++;
                        for (int j = 0; j < kLines; j++) {
                            const double lo = kWheelLines[j][0], hi = kWheelLines[j][1];
                            line_turn_[j] = lo + (hi - lo) * 0.5 * (1 + rng_.uniform());
                            line_step_[j] = std::min(3.0, (2 * kPi * tone_hz * line_turn_[j]) / rate);
                            line_amp_[j] = kWheelWeights[j] * (1 + 0.3 * rng_.uniform()) * std::sin(std::min(line_step_[j], 1.5)) * std::sqrt((4 * kPi * kFlutterBand) / rate);
                        }
                    }
                    back_ = true;
                    if (heard > 0) since_back_ = 0;
                } else back_ = false;
                const bool going = since_back_ < 0.2 * rate;
                duck_ += a_duck * ((going ? 1 : 0) - duck_);
                if (going || bed_level_ > 0.001) {
                    // (the air going back through the wheel is the burst: as loud as it is fast, less so for the deepest)
                    const double loudness = C::kLevel * std::pow(std::min(b.turbo_size, C::kCap), C::kMore) * kFlutterLevel * heard * std::pow(std::max(0.0, -flow_) / C::kDepth, 0.7);
                    bed_level_ += a_bed * ((going ? 1 : 0) - bed_level_);
                    bed_amp_ += a_bed * (kFlutterLevel * heard - bed_amp_);
                    const double y = w + res_[0] * fz_[0] - res_[1] * fz_[1];
                    pf_[0] += a_puff_top * (w - pf_[0]);
                    pf_[1] += a_puff_top * (pf_[0] - pf_[1]);
                    pf_[2] += a_puff_low * (pf_[1] - pf_[2]);
                    const double breath = res_[2] * y + kWheelHiss * (w - z[9]) + kWheelPuff * (pf_[1] - pf_[2]);
                    fz_[1] = fz_[0];
                    fz_[0] = y;
                    double tones = 0;
                    for (int j = 0; j < kLines; j++) {
                        const double t = w + 2 * ring * std::cos(line_step_[j]) * line1_[j] - ring * ring * line2_[j];
                        line2_[j] = line1_[j];
                        line1_[j] = t;
                        tones += line_amp_[j] * t;
                    }
                    v += s.blowoff_volume * (loudness * (tones + breath) + kFlutterBed * bed_amp_ * bed_level_ * breath);
                }
            }
            direct[k] = float(direct[k] + v);
        }
        if (lobes) {
            // What the engine asks of the blower that feeds it: each cylinder's gulp in turn, against their mean.
            const double turns = rpm / (120 * rate), wide = 0.3;
            const int runners = gas_.runners();
            for (int k = 0; k < n; k++) {
                double sum = 0;
                for (int i = 0; i < runners; i++) {
                    double x = phase_ + k * turns - gas_.at(i) - 0.5;
                    x -= std::floor(x);
                    if (x < wide) x = std::sin((kPi * x) / wide), sum += x * x;
                }
                asked_[k] = float(sum / (0.5 * runners * wide) - 1);
            }
            if (!b.turbo || rpm < s.handover - kBypassUnder || (charge > 0.1 && gas_.boost() <= gas_.blown())) bypass_ = false;
            else if (rpm >= s.handover && charge > 0.1 && gas_.boost() > kBypassOver * gas_.blown()) bypass_ = true;
            passed_ += ((bypass_ ? 1 : 0) - passed_) * (1 - std::exp(-n / rate / kBypassMoves));
            const double goes = kBypassShare * passed_;
            wanted_ = charge > kClutchOver ? kClutchHolds : std::max(0.0, wanted_ - n / rate);
            const bool held = !lobes->clutch || wanted_ > 0;
            turning_ = lobes->clutch ? turning_ + ((held ? 1 : 0) - turning_) * (1 - std::exp(-n / rate / (held ? kClutchBites : kClutchCoasts))) : 1;
            const double part = std::max(0.0, charge) / kRestingOpen;
            const double works = std::min(1.0, kRestingLeft + (1 - kRestingLeft) * std::max(clamp((rpm - kRestingFrom) / (kRestingTo - kRestingFrom), 0, 1), part * part));
            const double over = 1 + works * turning_ * (lobes->press > 0 ? lobes->press : b.boost) * (0.12 + 0.88 * std::sqrt(std::max(0.0, charge))) * (1 - goes) * std::min(1.0, rpm / 3500);
            const double gain = lobes->level * s.blower_volume * std::pow(std::max(0.2, rpm / 4000), -lobes->calms);
            lobed_.run(direct, n, *lobes, (turning_ * (rpm / 60) * lobes->pockets()) / rate, over, gain, asked_.data(), white_.data());
        }
    }
}

void EngineVoice::process(float* out, int n, double rpm0, double rpm1, double load, double idle, double charge, bool fuel,
                          float* direct, double limit) {
    const Sound& s = sound_;
    const double rpm = 0.5 * (rpm0 + rpm1);
    const Sound keen = gas_.rotors() > 0 ? s : sharpened(s, rpm, charge);
    const double a_top = pole(keen.top, rate_), a_air = pole(2000, rate_), a_steady = pole(20, rate_);
    // (rad/s: the flow weighs as much as its rate of change at 400 Hz x the setting)
    const double low = 2 * kPi * 400 * s.low;

    GasSource::Step step;
    step.charge = charge;
    step.fuel = fuel;
    step.rough = clamp((2.2 * idle - rpm) / (1.2 * idle), 0, 1);
    step.uneven = s.uneven;
    step.chop = s.chop, step.bursts = s.bursts;
    step.speed = 420 + 130 * load;
    step.steepen = keen.steepen;
    step.fainter = s.sides;
    step.apart = s.apart;
    step.rounded = keen.turbine;
    step.crossed = s.crossed == Crossed::X ? 2 : s.crossed == Crossed::Balance ? 1 : 0;
    phase_ = gas_.phase();
    gas_.set_vented(s.lift != Lift::Flutter);
    gas_.run(out, n, rpm0, rpm1, step);
    if (direct) others(direct, n, rpm0, rpm1, charge, limit);

    // (the gas's flow is counted against the engine's own breathing, so it moves less with the revs)
    // (a rotary's manifold empties and fills over some turns, and its fuel comes back over some: it follows that much later)
    const double breath = fuel ? 0.3 + 0.7 * std::pow(charge, 0.8) : 0.7;
    breath_ = gas_.rotors() > 0 && breath_ != 0 ? breath_ + (breath - breath_) * (1 - std::exp(-(n * rpm) / (60 * rate_ * kManifoldTurns))) : breath;
    const double even = 0.0017 / (std::pow(rpm / 3000, 0.75) * breath_);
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

EngineSound::EngineSound(double rate, const Layout& layout, const Build& build, const Sound& sound, const PipeSpec& pipe, std::uint32_t seed,
                         const std::vector<NoteEdit>& edits)
    : rate_(rate), voice_(rate, layout, build, sound, seed), pipe_(rate, pipe), edits_(rate, edits) {
    raw_.resize(1024);
    direct_.resize(1024);
}

// The revs the sound is made at: a car whose sound idles higher than its engine (idles over idle) is heard at that idle,
// and by twice that at its own revs again.
double sound_revs(double rpm, double idle, double idles) {
    const double meet = 2 * idles;
    return !(idles > idle) || rpm >= meet ? rpm : idles + ((rpm - idle) * (meet - idles)) / (meet - idle);
}

void EngineSound::render(float* exhaust, float* direct, int n, const Running& given) {
    Running r = given;
    const double idles = voice_.sound().idles;
    r.rpm0 = sound_revs(given.rpm0, given.idle, idles), r.rpm1 = sound_revs(given.rpm1, given.idle, idles), r.idle = std::max(given.idle, idles);
    if (int(raw_.size()) < n) raw_.resize(n);
    const Sound& s = voice_.sound();
    // The exhaust goes on through its pipe to the leveler; the intake and the chargers go straight out, at the
    // exhaust's full-throttle loudness for these revs.
    const bool others = s.intake_on || s.turbo_on;
    voice_.process(raw_.data(), n, r.rpm0, r.rpm1, r.load, r.idle, r.charge, r.fuel, others ? direct : nullptr, r.limit);
    pipe_.run(raw_.data(), raw_.data(), n);
    // (a second turbo catching up: the whole engine is fainter by the boost it is missing)
    const double held = 1 - Second::kFaint * voice_.gas().sag();
    const float want = float(exhaust_level(voice_.gas().rotors() > 0 ? s : sharpened(s, r.rpm1, r.charge), voice_.gas().build()) * loudness(s, r.rpm1, r.limit, r.load) * held);
    leveler_.process(raw_.data(), want, float(level_pace(rate_, r.rpm1)), exhaust, n);
    const double full = held * loudness(s, r.rpm1, r.limit, 1);
    for (int k = 0; k < n; k++) direct[k] = others ? float(full * direct[k]) : 0.0f;
    edits_.run(exhaust, direct, n, r.rpm0, r.rpm1);
}

void EngineSound::render(float* out, int n, const Running& r) {
    if (int(direct_.size()) < n) direct_.resize(n);
    render(out, direct_.data(), n, r);
    // (the exhaust's peaks and the intake's can meet: rounded together)
    for (int k = 0; k < n; k++) out[k] = float(soft_clip(double(out[k]) + direct_[k]));
}

} // namespace gt4r::audio::engine_synth
