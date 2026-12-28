#include "gt4r/audio/engine_synth/gas_source.h"

#include <algorithm>
#include <cmath>

namespace gt4r::audio::engine_synth {

namespace {

constexpr double kG = 1.35, kR = 287, kCp = (kG * kR) / (kG - 1), kCv = kCp - kR, kAtm = 101325, kTIn = 305, kTEx = 850;
// (of the fuel's heat, what stays in the gas: the rest goes to the walls)
constexpr double kLhv = 44e6, kAfr = 14.7, kBurned = 0.62;
constexpr double kPi = 3.14159265358979323846;
// The turbine in the exhaust: the corners (Hz) of its two volumes for a turbo of size one.
constexpr double kTurbineFirst = 100, kTurbineSecond = 300;
// A supercharger's boost: whole from these revs up, this share of it at no revs; the seconds the air takes to
// follow; what it gives of the boost where a turbo works beside it.
constexpr double kBlowerFull = 2500, kBlowerLow = 0.3, kBlowerLag = 0.08, kBlowerShare = 0.5;
// A balance pipe between the sides shares the notes under this frequency, Hz.
constexpr double kBalance = 300;

double clamp(double x, double lo, double hi) { return x < lo ? lo : x > hi ? hi : x; }

// The flow function of a hole against the pressure ratio downstream / upstream: a table, straight to zero at 1.
struct Psi {
    double v[257];
    Psi() {
        const double crit = std::pow(2 / (kG + 1), kG / (kG - 1));
        for (int i = 0; i <= 256; i++) {
            const double r = std::max(crit, std::min(i / 256.0, 0.985));
            v[i] = std::sqrt(((2 * kG) / (kG - 1)) * (std::pow(r, 2 / kG) - std::pow(r, (kG + 1) / kG))) *
                   (i / 256.0 > 0.985 ? (1 - i / 256.0) / 0.015 : 1);
        }
    }
};
const Psi kPsi;

// kg/s through an effective area (m2) from pressure pu at temperature tu to pressure pd (pu >= pd).
double through(double area, double pu, double tu, double pd) {
    const double x = (pd / pu) * 256;
    const int i = int(x);
    const double psi = i >= 256 ? 0 : kPsi.v[i] + (kPsi.v[i + 1] - kPsi.v[i]) * (x - i);
    return (area * pu * psi) / std::sqrt(kR * tu);
}

// What passes in a step of dt through an effective area between the cylinder (p, t, volume v) and a pressure
// outside, kg, counted out of the cylinder. Never past the mass that would even the two pressures: near that, the
// flow eases off as the difference closes, which a plain step would overshoot back and forth.
double passed(double area, double p, double t, double v, double outside, double t_outside, double dt) {
    const bool out = p >= outside;
    const double flow = out ? through(area, p, t, outside) : through(area, outside, t_outside, p);
    const double even = (std::abs(p - outside) * v) / (kG * kR * (out ? t : t_outside));
    if (even <= 0 || flow <= 0) return 0;
    const double dm = even * (1 - std::exp((-flow * dt) / even));
    return out ? dm : -dm;
}

// Valves by their number per cylinder: how many and diameter / bore, for the intake and the exhaust.
struct Valves {
    int ni;
    double di;
    int ne;
    double de;
};
Valves valves_for(int count) {
    switch (count) {
    case 2: return {1, 0.45, 1, 0.37};
    case 3: return {2, 0.34, 1, 0.4};
    case 5: return {3, 0.3, 2, 0.3};
    default: return {2, 0.37, 2, 0.31};
    }
}

} // namespace

Build complete(Build b) {
    b.ratio = clamp(b.ratio != 0 ? b.ratio : 1, 0.6, 1.6);
    if (b.valves < 2 || b.valves > 5) b.valves = 4;
    b.displacement = clamp(b.displacement, 0.05, 12);
    b.cam = clamp(b.cam, 0, 1);
    b.turbos = b.turbos >= 2 ? 2 : 1;
    if (!(b.boost > 0)) b.blower = Blower::None;
    b.turbo_size = clamp(b.turbo_size != 0 ? b.turbo_size : (b.displacement * (1 + std::max(0.0, b.boost))) / (4 * b.turbos), 0.25, 4);
    b.second = b.turbo && b.turbos == 2 && b.second > 0 ? clamp(b.second, 2000, 9000) : 0;
    b.dip = clamp(b.dip, 0, 1);
    b.turbo_blades = std::clamp(b.turbo_blades > 0 ? b.turbo_blades : 6, 3, 14);
    return b;
}

double shaft_speed(double boost, double size) {
    // (the work put in the air is the square of the edge's speed times kWork, kEfficiency of which comes out as
    // pressure; kHeat: the air's own, J/kg)
    constexpr double kWork = 0.65, kEfficiency = 0.72, kHeat = 1005 * 293, kWheel = 0.06;
    const double edge = std::sqrt((kHeat * (std::pow(1 + std::max(0.0, boost), 0.286) - 1)) / (kWork * kEfficiency));
    return edge / (kPi * kWheel * std::sqrt(size));
}

GasSource::GasSource(double rate, const Layout& layout, const Build& build, Rng& rng) : rate_(rate), rng_(&rng) {
    pivo_.fill(kAtm);
    set(layout, build);
}

void GasSource::set(const Layout& layout, const Build& given) {
    const Build b = (build_ = complete(given));
    layout_ = layout;
    const int n = n_ = std::min<int>(kMax, int(layout.angles.size()));
    for (int i = 0; i < n; i++) at_[i] = std::fmod(std::fmod(layout.angles[i], 720.0) + 720.0, 720.0) / 720.0;
    // The bore from one cylinder's displacement and the bore / stroke ratio: the valves are sized on it, so a wide
    // bore has more valve for its displacement, and a long stroke less.
    const double vd = (b.displacement * 1e-3) / n, bore = std::cbrt((4 * vd * b.ratio) / kPi);
    vd_ = vd;
    bore_ = bore;
    vc_ = vd / (b.compression - 1);
    const Valves vv = valves_for(b.valves);
    const double lift = 0.23 + 0.08 * b.cam, cd = kCdIn;
    // A valve's flow area: the curtain under it (around the valve x its lift), no more than its seat.
    in_curtain_ = cd * vv.ni * kPi * vv.di * bore * lift * vv.di * bore;
    in_seat_ = (cd * vv.ni * kPi * (vv.di * bore) * (vv.di * bore)) / 4;
    ex_curtain_ = cd * vv.ne * kPi * vv.de * bore * lift * vv.de * bore;
    ex_seat_ = (cd * vv.ne * kPi * (vv.de * bore) * (vv.de * bore)) / 4;
    // Valve events, degrees after the firing top dead center.
    evo_ = 180 - (42 + 30 * b.cam);
    evc_ = 360 + (6 + 30 * b.cam);
    ivo_ = 360 - (6 + 30 * b.cam);
    ivc_ = 540 + (36 + 36 * b.cam);
    // The sides' collectors: a small volume each, emptying through the pipe (a turbine's nozzle is the narrower).
    std::vector<int> sides(layout.sides.begin(), layout.sides.begin() + n);
    std::sort(sides.begin(), sides.end());
    sides.erase(std::unique(sides.begin(), sides.end()), sides.end());
    sides_ = int(sides.size());
    for (int i = 0; i < n; i++) side_[i] = int(std::find(sides.begin(), sides.end(), layout.sides[i]) - sides.begin());
    pipe_.assign(sides_, 0), volume_.assign(sides_, 0), heard_.assign(sides_, 0);
    for (int k = 0; k < sides_; k++) {
        const double f = double(std::count(layout.sides.begin(), layout.sides.begin() + n, sides[k])) / n;
        pipe_[k] = 0.8 * f * (b.displacement * 1e-3) * 0.6 * (b.turbo ? 0.45 : 1); // m2: 6 cm2 a liter, as pipes are sized
        volume_[k] = f * (b.displacement * 1e-3) * (b.turbo ? 0.35 : 0.14) + 1e-4;
        heard_[k] = 1 - layout.lopsided * (k % 2);
    }
    pcol_.assign(sides_, kAtm);
    tz_.assign(2 * sides_, 0); // the turbine's two volumes, for each side
    gone_.assign(sides_, 0);   // what leaves each side's collector, or its turbine
    cz_.assign(sides_, 0);     // a balance pipe's share, for each side
    far_.assign(std::max(1, sides_ >> 1), {});
    ring_.assign(sides_, {});
    step_ = 0;
    runner_ = (1.3 * ex_seat_) / cd; // a header's bore, m2
    peak_ = 0;
    spell_.fill(0);
    for (int i = 0; i < n; i++) {
        way_[i] = layout.header[i] + 0.5 * layout.pipe; // m: the header, and the pipe counted for half
        arrived_[i] = -1;                              // when the cylinder's last sample arrives; -1: its valve was shut
        const double phi = std::fmod(std::fmod(ph_ - at_[i], 1.0) + 1.0, 1.0) * 720, v = vc_ + 0.5 * vd * (1 - std::cos((phi * kPi) / 180));
        m_[i] = (kAtm * v) / (kR * 450);
        u_[i] = (kAtm * v) / (kG - 1);
        was_[i] = phi;
        burnt_[i] = 1;
        heat_[i] = 0;
        left_[i] = 0;
    }
}

double GasSource::reference(double rpm) const { return ((kAtm / (kR * kTIn)) * build_.displacement * 1e-3 * rpm) / 120; }

// The two shafts' speeds and the boost they give together, over n samples.
void GasSource::in_turn(int n, double rpm, double charge) {
    using Q = Second;
    const Build& b = build_;
    const auto by = [&](const double (&way)[2]) { return way[0] + (way[1] - way[0]) * b.dip; };
    const auto share = [&](double tau) { return std::min(1.0, n / rate_ / tau); };
    const auto still = [](double r) { return Shaft::kRest + (Shaft::kFloor - Shaft::kRest) * clamp(r / 4000, 0, 1); };
    const auto over = [](double shaft) { return clamp((shaft - Shaft::kFloor) / (1 - Shaft::kFloor), 0, 1); };
    if (!joined_ && rpm >= b.second && charge > Q::kOpen) joined_ = handing_ = true;
    else if (joined_ && rpm < b.second - Q::kSlack) joined_ = false;
    joining_ += ((joined_ ? 1 : 0) - joining_) * share(Q::kValves);
    // (the first: what the engine can hold here, more of it while it has all the gas)
    const double early = Q::kEarly + (1 - Q::kEarly) * joining_, held = charge * clamp((rpm * early / 3000 - 0.5) / 0.7, 0, 1);
    const double behind = handing_ ? joining_ * (1 - over(shaft2_)) : 0;
    const double first = std::max(still(rpm), Shaft::kFloor + (1 - Shaft::kFloor) * std::sqrt(held) * (1 - (1 - by(Q::kYields)) * std::min(1.0, 2 * behind)));
    // (the second: at rest, made ready, or working)
    const double near = clamp((rpm - (b.second - Q::kBefore)) / Q::kBefore, 0, 1);
    const double some = joined_ ? 1 : near > 0 ? by(Q::kReady) * (0.5 + 0.5 * near) : 0;
    const double second = std::max(still(joined_ ? rpm : 0.5 * rpm), some > 0 ? Shaft::kFloor + (1 - Shaft::kFloor) * std::sqrt(held) * some : 0);
    const double slows = vented_ ? Shaft::kFree : Shaft::kDown, size = std::sqrt(b.turbo_size);
    const double rises = Shaft::kUp / (1 + (Q::kQuick - 1) * std::max(1 - joining_, handing_ ? 1.0 : 0.0));
    shaft_ += (first - shaft_) * share((first > shaft_ ? rises : handing_ && charge > Q::kOpen ? Q::kHalved : slows) * size);
    shaft2_ += (second - shaft2_) * share((second > shaft2_ ? Shaft::kUp / Q::kQuick * (joined_ ? by(Q::kLong) : 1) : slows) * size);
    const double p1 = over(shaft_) * over(shaft_), p2 = over(shaft2_) * over(shaft2_);
    boost_ = std::max(b.boost * (p1 + 0.5 * joining_ * (p2 - p1)), blown_);
    const double missing = held > 0.05 ? clamp(1 - boost_ / (b.boost * held), 0, 1) : 0;
    if (!joined_ || charge < Q::kOpen || (joining_ > 0.9 && missing < 0.1)) handing_ = false;
    sag_ += ((handing_ ? missing : 0) - sag_) * share(0.05);
}

void GasSource::run(float* out, int n, double rpm0, double rpm1, const Step& o) {
    const int late = int(std::min(1000.0, std::round((std::max(0.0, o.apart) / 343) * (rate_ / 2))));
    const Layout& L = layout_;
    const Build& b = build_;
    const double rate = rate_ / 2, dt = 1 / rate;
    const int N = n_;
    Rng& g = *rng_;
    const double rpm = 0.5 * (rpm0 + rpm1), ref = reference(std::max(rpm, 300.0)), charge = o.charge;
    // The manifold: the throttle's share of the air's pressure, and the charger's on top.
    const double want = b.boost * charge * clamp((rpm / 3000 - 0.5) / 0.7, 0, 1);
    // (a supercharger turns with the crank: its boost is there from low revs and follows the throttle at once. With
    // a turbo beside it, it gives its share until the turbo gives more)
    const double blown = b.blower != Blower::None ? b.boost * charge * clamp(rpm / kBlowerFull, kBlowerLow, 1) * (b.turbo ? kBlowerShare : 1) : 0;
    blown_ += (blown - blown_) * std::min(1.0, n / rate_ / kBlowerLag);
    if (b.second > 0 && b.boost > 0) {
        in_turn(n, rpm, charge);
    } else if (b.turbo && b.boost > 0) {
        // (the shaft is driven toward the speed that gives the boost the engine can hold here, and the boost follows)
        const double still = Shaft::kRest + (Shaft::kFloor - Shaft::kRest) * clamp(rpm / 4000, 0, 1);
        const double aim = std::max(still, Shaft::kFloor + (1 - Shaft::kFloor) * std::sqrt(want / b.boost));
        // (with a blow-off valve the charge is let go and the shaft coasts freely; with none the charge going back
        // through the wheel slows it twice as fast)
        const double tau = (aim > shaft_ ? Shaft::kUp : vented_ ? Shaft::kFree : Shaft::kDown) * std::sqrt(b.turbo_size);
        shaft_ += (aim - shaft_) * std::min(1.0, n / rate_ / tau);
        const double over = clamp((shaft_ - Shaft::kFloor) / (1 - Shaft::kFloor), 0, 1);
        boost_ = std::max(b.boost * over * over, blown_);
    } else if (b.blower != Blower::None) {
        boost_ = blown_;
    } else {
        boost_ += (want - boost_) * std::min(1.0, (n / rate_) / 0.35);
    }
    const double pin = kAtm * (0.25 + 0.75 * std::pow(charge, 0.7)) + 1e5 * boost_;
    const double rad = kPi / 180, turbo = b.turbo ? 0.75 : 0;
    const double shared = 1 - std::exp((-2 * kPi * kBalance) / rate);
    const double spun1 = 1 - std::exp((-2 * kPi * kTurbineFirst) / std::sqrt(b.turbo_size) / rate);
    const double spun2 = 1 - std::exp((-2 * kPi * kTurbineSecond) / std::sqrt(b.turbo_size) / rate);
    for (int k = 0; k < n; k += 2) {
        const double cyc = (rpm0 + ((rpm1 - rpm0) * k) / n) / (120 * rate), dphi = cyc * 720;
        ph_ += cyc;
        if (ph_ >= 1) ph_ -= 1;
        for (int i = 0; i < N; i++) {
            double phi = (ph_ - at_[i]) * 720;
            if (phi < 0) phi += 720;
            const double before = was_[i];
            const int s = side_[i];
            was_[i] = phi;
            double m = m_[i], u = u_[i];
            const double v0 = vc_ + 0.5 * vd_ * (1 - std::cos((phi - dphi) * rad)), v = vc_ + 0.5 * vd_ * (1 - std::cos(phi * rad)), dv = v - v0;
            // The piston's work, then the pressure and temperature it leaves.
            u *= (1 - ((kG - 1) * dv) / (2 * v0)) / (1 + ((kG - 1) * dv) / (2 * v));
            double p = ((kG - 1) * u) / v, t = u / (m * kCv);
            // The burn, from 15 degrees before the top to 45 after.
            if (phi >= 705 && before < 705) {
                // This cycle's heat, from the air shut in: less with last cycle's gas left in it, none of it some
                // cycles when too much is; each cylinder with its good and bad spells.
                float* sp = spell_.data() + 3 * i;
                const double stale = clamp(left_[i] / std::max(m, 1e-9), 0, 1);
                sp[2] = sp[1], sp[1] = sp[0], sp[0] = float(g.normal());
                double q = o.fuel ? 1 : g.next() < 0.1 * L.burble ? 0.3 : 0;
                q *= L.strength[i] * std::max(0.0, 1 + 0.03 * g.normal()) *
                     std::exp((o.uneven * (0.1 + 0.3 * o.rough) * (0.25 * sp[0] + 0.5 * sp[1] + 0.25 * sp[2])) / 0.612);
                // (the two factors are drawn in this order)
                const double weak = clamp(1.25 - 1.5 * stale, 0, 1);
                q *= weak * (g.next() < clamp((stale - 0.3) * 2, 0, 0.6) ? 0.1 : 1);
                heat_[i] = ((q * m * (1 - stale)) / kAfr) * kLhv * kBurned;
                burnt_[i] = 0;
            }
            if (burnt_[i] < 1) {
                const double psi = phi >= 705 ? phi - 705 : phi + 15, r3 = psi / 60, x = psi >= 60 ? 1 : 1 - std::exp(-5 * (r3 * r3 * r3));
                u += heat_[i] * (x - burnt_[i]);
                burnt_[i] = x;
                p = ((kG - 1) * u) / v;
                t = u / (m * kCv);
            }
            if (p > peak_) peak_ = p;
            // The exhaust valves: out to the side's collector, or back from it.
            double out_flow = 0;
            if (phi > evo_ && phi < evc_) {
                const double open = std::sin((kPi * (phi - evo_)) / (evc_ - evo_)), a = std::min(ex_curtain_ * open * open, ex_seat_), pc = pcol_[s];
                const double dm = std::min(passed(a, p, t, v, pc, kTEx, dt), 0.5 * m);
                m -= dm;
                u -= dm * (dm > 0 ? kCp * t : kCp * kTEx);
                out_flow = dm / dt;
                if (phi + dphi >= evc_) left_[i] = m;
            }
            // The intake valves: in from the manifold, or back into it.
            if (phi > ivo_ && phi < ivc_) {
                const double open = std::sin((kPi * (phi - ivo_)) / (ivc_ - ivo_)), a = std::min(in_curtain_ * open * open, in_seat_);
                p = ((kG - 1) * u) / v, t = u / (m * kCv);
                if (!drawing_[i]) drawing_[i] = true, pivo_[i] = p; // (what the intake's pipes find behind the valve as it opens)
                const double dm = std::max(-passed(a, p, t, v, pin, kTIn, dt), -0.5 * m);
                m += dm;
                u += dm * (dm > 0 ? kCp * kTIn : kCp * t);
            } else {
                drawing_[i] = false;
            }
            m_[i] = m > 1e-9 ? m : 1e-9;
            u_[i] = u > 1e-6 ? u : 1e-6;
            // Down its header to the collector: the faster the gas, the sooner there. What a sample and the one
            // before it bracket is spread between them, so a pulse's stretched tail stays whole.
            if (out_flow != 0) {
                auto& ring = ring_[s];
                const double mach = clamp(out_flow / (0.41 * runner_ * o.speed), 0, 2.5); // (only what flows out is hurried)
                const double to = double(step_) + (way_[i] / (o.speed * (1 + 1.17 * o.steepen * mach))) * rate, from = arrived_[i];
                // (each output sample takes the share of the stretch that falls in its own half-sample either side)
                const double lo = from < 0 ? to - 1 : std::min(from, to), hi = std::max(lo + 1, from < 0 ? to : std::max(from, to)), each = out_flow / (hi - lo);
                for (std::int64_t j = std::int64_t(std::floor(lo + 0.5)); double(j) <= hi + 0.5; j++) {
                    const double part = std::min(hi, j + 0.5) - std::max(lo, j - 0.5);
                    if (part > 0) ring[std::size_t(j & 2047)] += float(each * part);
                }
                arrived_[i] = to;
            } else {
                arrived_[i] = -1;
            }
        }
        // The collectors, and what goes on: the flow into each (through a turbine, mostly the flow out of it).
        double sum = 0;
        for (int s = 0; s < sides_; s++) {
            auto& ring = ring_[s];
            const std::size_t at = std::size_t(step_ & 2047);
            const double inflow = ring[at], pc = pcol_[s];
            ring[at] = 0;
            // (out through the pipe, eased as the valves' flow is: never past the air's pressure in one step)
            const bool way = pc >= kAtm;
            const double rush = way ? through(pipe_[s], pc, kTEx, kAtm) : through(pipe_[s], kAtm, kTIn, pc);
            const double even = (std::abs(pc - kAtm) * volume_[s]) / (kR * kTEx);
            const double outflow = even > 0 && rush > 0 ? ((way ? 1 : -1) * even * (1 - std::exp((-rush * dt) / even))) / dt : 0;
            pcol_[s] = std::max(0.2 * kAtm, pc + ((kR * kTEx) / volume_[s]) * (inflow - outflow) * dt);
            double gone = inflow + turbo * (outflow - inflow);
            if (turbo != 0) {
                // (the turbine: its housing and what follows it are two volumes in a row, which round the pulses)
                tz_[2 * s] += spun1 * (gone - tz_[2 * s]);
                tz_[2 * s + 1] += spun2 * (tz_[2 * s] - tz_[2 * s + 1]);
                gone += o.rounded * (tz_[2 * s + 1] - gone);
            }
            gone_[s] = gone;
        }
        // (one turbo for the whole engine takes both sides' gas: what leaves it is the same on each side)
        if (turbo != 0 && b.turbos < 2 && sides_ > 1) {
            double all = 0;
            for (int s = 0; s < sides_; s++) all += gone_[s];
            std::fill(gone_.begin(), gone_.end(), all / sides_);
        }
        // (pipes joined in the middle: what leaves each tail is partly or wholly the sides' mean. All the tails
        // together give the same; what is lost is the difference between them, which is what a listener nearer one
        // tail hears)
        if (o.crossed && sides_ > 1) {
            double all = 0;
            for (int s = 0; s < sides_; s++) all += gone_[s];
            all /= sides_;
            for (int s = 0; s < sides_; s++) {
                if (o.crossed >= 2) {
                    gone_[s] = all;
                } else {
                    cz_[s] += shared * (all - gone_[s] - cz_[s]);
                    gone_[s] += cz_[s];
                }
            }
        }
        for (int s = 0; s < sides_; s++) {
            const double flow = (o.fainter >= 0 ? 1 - o.fainter * (s % 2) : heard_[s]) * gone_[s];
            // (the far side's pipe is heard later by the way round to it)
            if (s % 2 && late > 0) {
                auto& far = far_[s >> 1];
                const std::size_t w = std::size_t(step_ & 1023);
                far[w] = float(flow);
                sum += far[(w + 1024 - std::size_t(late)) & 1023];
            } else {
                sum += flow;
            }
        }
        step_++;
        const double now = sum / ref;
        out[k] = float(0.5 * (last_ + now));
        if (k + 1 < n) out[k + 1] = float(now);
        last_ = now;
    }
}

} // namespace gt4r::audio::engine_synth
