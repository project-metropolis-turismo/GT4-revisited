#include "gt4r/audio/engine_synth/intake_pipes.h"

#include <algorithm>
#include <cmath>

namespace gt4r::audio::engine_synth {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kRho = 1.2, kC = 343, kGamma = 1.4, kAtm = 101325, kRad = kPi / 180;
constexpr double kThrottle = 1.1e-3; // m2 of throttle for each liter of engine
constexpr double kDull = 0.5;        // how much of a wave's top the runner's walls take on one pass (of what their filter would)
constexpr double kKeep[2] = {0.95, 0.9}; // what a wave keeps on one pass of a metal runner, of a plastic one
constexpr double kEnd = 0.4;         // the note over which a runner's end lets a wave out rather than send it back, against a plain pipe's
constexpr double kLong = 3000;       // Hz: over it a long air box soaks up the wave between its ends
constexpr double kWalls = 120;       // Hz: under it a plenum's or an air box's walls let nothing through
constexpr double kLeak = 0.012;      // what a shut throttle still lets through, of its full opening

// Flow through an opening with a pipe on one side: z the pipe's wave impedance, k the opening's flow for the root of
// a pascal across it, d the pressure that drives it (at a pipe's end: twice the arriving wave, less the pressure
// beyond). Solved in one step, so it holds however far the opening is shut and stays finite as the pressures meet.
double through(double d, double z, double k) {
    if (k < 1e-12) return 0;
    return (2 * d) / (z + std::sqrt(z * z + (4 * std::abs(d)) / (k * k)));
}

} // namespace

double throttle_opening(double charge) { return kLeak + (1 - kLeak) * std::pow(std::max(0.0, std::min(1.0, charge)), 1.5); }

// A plate lets the air by long before it lets the sound out: a nearly shut one holds back the pulses behind it, the more
// the faster the air goes past, and all of them once it goes at sound's own speed. So a throttle on a plenum hides
// nearly all of them until it is well open, the more so the higher the revs, and one in each runner's mouth less.
// What is heard whatever the plate is a little more at the revs of an idle than well over them.
double plate_loudness(double charge, double rpm, double limit, bool each) {
    const auto part = [](double v) { return std::max(0.0, std::min(1.0, v)); };
    const double s = std::max(0.1, std::min(1.0, rpm / limit)), x = std::max(0.001, std::min(1.0, charge));
    const double u = each ? 0.835 - 0.271 * s : 0.68 - 0.043 * s, k = each ? 0.943 + 1.391 * s : 1.662 + 4.845 * s;
    const double floor = 0.12 - 0.09 * part((s - 0.3) / 0.2);
    return floor + ((1 - floor) * (1 + std::pow(u, k))) / (1 + std::pow(u / x, k));
}

IntakePipes::IntakePipes(double rate) : rate_(rate) { cyl_.fill(kAtm), chamber_.fill(-1); }

void IntakePipes::run(float* heard, float* ref, float* air, float* opened, float* drop, int n, const Block& o) {
    const GasSource& gas = *o.gas;
    const IntakeKind& kind = *o.kind;
    const double rate = rate_, dt = 1 / rate;
    const int count = gas.runners(), rotors = gas.rotors(), mask = kLine - 1; // (a rotor's three chambers share a runner)
    // (a runner's bore)
    const double area = (0.9 * gas.in_seat()) / kCdIn, z = (kRho * kC) / area, radius = std::sqrt(area / kPi);
    // (a charger's pressure is the intake's "open air")
    const double liters = gas.build().displacement, outside = kAtm + 1e5 * gas.boost();
    // The throttle: one for the engine, or one in each runner's mouth.
    // (its opening goes from the last block's to this one's over the block, not at one jump)
    const double opening1 = throttle_opening(o.charge), opening0 = opening_ < 0 ? opening1 : opening_;
    opening_ = opening1;
    const double full = kThrottle * liters, k_one_full = 0.8 * full * std::sqrt(2 / kRho), z_one = (kRho * kC) / full;
    const double k_each_full = 1.6 * area * std::sqrt(2 / kRho); // (wide open, a runner's mouth is a bell and hardly an opening at all)
    // The volumes: how fast a flow fills them, Pa for each m3.
    const double fill1 = kind.plenum != 0   ? (kRho * kC * kC) / (kind.plenum * liters * 1e-3)
                         : kind.each && kind.box != 0 ? (kRho * kC * kC) / (kind.box * liters * 1e-3)
                                                      : 0;
    const double fill2 = !kind.each && kind.box != 0 ? (kRho * kC * kC) / (kind.box * liters * 1e-3) : 0;
    // The air box's way in: its bore against the throttle's and its length, which give the weight of the air in
    // it; and what slows that air.
    const double pull = (kind.neck_bore * full) / (kRho * kind.neck_length * std::cbrt(std::max(0.3, liters) / 2)), drag = 60;
    // The runners: their delays, and what a wave loses on the way. An open end counts as 0.6 of its radius more
    // pipe, on the open air or into a volume. High notes leave through it and hardly come back (the mouth's filter,
    // over kEnd of a plain pipe's corner), so a runner booms on its low note and does not ring like a tube. The
    // filters' lags are taken off the length, so the runner sounds the note its length gives.
    const double loss_hz = o.plastic ? 2500 : 7000, keep = kKeep[o.plastic ? 1 : 0], a_loss = 1 - std::exp((-2 * kPi * loss_hz) / rate);
    const double a_mouth = 1 - std::exp((-2 * kPi * std::min(0.4 * rate, (kEnd * kC) / (4 * kPi * 0.6 * radius))) / rate);
    const double less = (0.5 * rate) / (2 * kPi * loss_hz) + ((1 / kEnd - 1) * 0.6 * radius * rate) / kC;
    for (int i = 0; i < count; i++) delay_[i] = std::max(2.0, std::min(double(kLine - 3), (o.lengths[i] / kC) * rate - less));
    const double breathing = gas.reference(std::max(0.5 * (o.rpm0 + o.rpm1), 300.0)) / kRho; // m3/s
    const double ivo = gas.ivo(), ivc = gas.ivc(), span = ivc - ivo, vc = gas.clearance(), vd = gas.swept();
    const int far = std::max(1, n / count);
    // (the gas simulation's own turning, followed without a jump from one block to the next)
    double ph = ph_;
    const double off = o.phase - ph - std::floor(o.phase - ph + 0.5);
    ph = ph < 0 || std::abs(off) > 0.01 ? o.phase : ph + 0.05 * off;
    if (ph < 0) ph += 1;
    int w = w_;
    double p1 = plenum_, p2 = box_, qs = snorkel_, was = was_;
    const bool shared = fill1 > 0;
    const double shell = shared ? o.shell : 1;
    const double a_hp = 1 - std::exp((-2 * kPi * kWalls) / rate); // (walls hold back the lowest notes)
    // (a long air box: the wave comes back after twice its length, its filter's lag taken off)
    const double a_long = 1 - std::exp((-2 * kPi * kLong) / rate);
    // (a plenum's length goes with the engine's size)
    const double length = kind.plenum != 0 ? kind.length * std::cbrt(liters / 3) : kind.length;
    const double trip = kind.length > 0 ? std::max(2.0, std::min(double(kLine - 3), (2 * length * rate) / kC - rate / (2 * kPi * kLong))) : 0;
    const int trips = int(trip);
    const double tripped = trip - trips;
    for (int k = 0; k < n; k++) {
        const double rpm = o.rpm0 + ((o.rpm1 - o.rpm0) * k) / n, omega = (rpm * kPi) / 30;
        ph += rpm / (60 * gas.turns() * rate);
        if (ph >= 1) ph -= 1;
        const double opening = opening0 + ((opening1 - opening0) * (k + 1)) / n, k_one = k_one_full * opening, k_each = k_each_full * opening;
        double all = 0, r2 = 0, a2 = 0, sum = 0, across = 0;
        bool began = false;
        // The valves' end of each runner.
        for (int i = 0; i < count; i++) {
            double phi = (ph - gas.at(rotors ? 3 * i : i)) * 720;
            if (phi < 0) phi += 720;
            int chamber = i;
            if (rotors) {
                // (the chamber the port is most open to, each a third of a cycle behind the last)
                double best = -1, there = phi;
                for (int j = 0; j < 3; j++) {
                    const double x = std::fmod(std::fmod(phi - 240 * j, 720) + 720, 720), open = gas.drawn(x);
                    if (open > best) best = open, there = x, chamber = 3 * i + j;
                }
                phi = there;
                if (best > 0 && chamber_[i] != chamber) chamber_[i] = chamber, open_[i] = false;
            }
            const double d = delay_[i];
            const int whole = int(d);
            const double part = d - whole;
            auto& down = down_[i];
            auto& up = up_[i];
            const int at = (w - whole) & mask;
            const double pin = down[at] + part * (double(down[(at - 1) & mask]) - down[at]);
            double q = 0;
            if (phi > ivo && phi < ivc) {
                if (!open_[i]) open_[i] = true, cyl_[i] = gas.pressure_at_opening(chamber), began = true;
                // (a cam's flanks are steep: the opening grows with the sine, not its square)
                const double lift = std::sin((kPi * (phi - ivo)) / span), kv = (rotors ? gas.in_seat() * std::max(0.02, gas.drawn(phi)) : std::min(gas.in_curtain() * lift, gas.in_seat())) * std::sqrt(2 / kRho);
                const double v = vc + 0.5 * vd * (1 - std::cos(phi * kRad)), dv = 0.5 * vd * std::sin(phi * kRad) * omega * (2.0 / gas.turns());
                double pc = cyl_[i];
                q = through(2 * pin - (pc - outside), z, kv);
                // (the cylinder's pressure: raised by what flows in at the runner's pressure, lowered as the piston makes room)
                pc += ((dt * kGamma) / v) * ((q > 0 ? outside + 2 * pin - z * q : pc) * q - pc * dv);
                cyl_[i] = pc < 2000 ? 2000 : pc;
            } else open_[i] = false;
            // (the wave sent back up, with the rush the air's speed makes at the valve)
            const double speed = q / area;
            up[w] = float(pin - z * q + o.rush * 0.5 * kRho * speed * speed * o.noise[(k + i * far) % n]);
            const double dq = (q - flow_[i]) * rate;
            flow_[i] = q;
            r2 += dq * dq;
            if (q > 0) a2 += q;
            // What reaches the mouth, less what the pipe's walls took.
            const double got = up[at] + part * (double(up[(at - 1) & mask]) - up[at]);
            loss_[i] += a_loss * (got - loss_[i]);
            arrive_[i] = keep * (got + kDull * (loss_[i] - got));
            all += arrive_[i];
        }
        // The mouths' end.
        double from = 0; // the flow from the open air, m3/s
        if (shared && !kind.each) {
            // One volume for all the runners, behind the engine's one throttle. (Its pressure is found with the
            // runners' flows as they will be, so it holds for any size of plenum.)
            const double beyond = fill2 != 0 ? p2 : 0, qin = through(beyond - p1, z_one, k_one);
            across = std::abs(qin / k_one);
            across *= across;
            p1 = (p1 + dt * fill1 * (qin + (2 * all) / z)) / (1 + (dt * fill1 * count) / z);
            for (int i = 0; i < count; i++) {
                mouth_[i] += a_mouth * (-arrive_[i] - mouth_[i]);
                down_[i][w] = float(p1 + mouth_[i]);
                const double u = (2 * arrive_[i] - p1) / z;
                paths_[i][w] = float((led_[i] - u) * rate); // (the rate of change of the flow into this mouth)
                led_[i] = u;
            }
            if (fill2 != 0) {
                qs += dt * (pull * (0 - p2) - drag * qs);
                p2 += dt * fill2 * (qs - qin);
                from = qs;
            } else from = qin;
        } else {
            // A throttle in each runner's mouth, on the open air or on the air box they share.
            const double beyond = shared ? p1 : 0;
            for (int i = 0; i < count; i++) {
                const double u = through(2 * arrive_[i] - beyond, z, k_each); // (out of the runner)
                // (a mouth sends back less of the high notes: they leave as sound)
                const double back = arrive_[i] - z * u;
                mouth_[i] += a_mouth * (back - mouth_[i]);
                down_[i][w] = float(mouth_[i]);
                sum += u;
                paths_[i][w] = float((led_[i] - u) * rate);
                led_[i] = u;
                across += (u / k_each) * (u / k_each) / count;
            }
            if (shared) {
                qs += dt * (pull * (0 - p1) - drag * qs);
                p1 += dt * fill1 * (qs + sum);
                from = qs;
            }
        }
        // Each mouth is also heard by itself, from its own distance: later and fainter the farther along the
        // engine. On the open air that is all there is to hear; from inside a plenum or an air box it is what
        // comes through the walls, over the flow at the box's own opening.
        double near = 0;
        for (int i = 0; i < count; i++) near += o.weights[i] * paths_[i][(w - o.ways[i]) & mask];
        if (shared) {
            hp_[0] += a_hp * (near - hp_[0]);
            hp_[1] += a_hp * (near - hp_[0] - hp_[1]);
            double inside = near - hp_[0] - hp_[1];
            if (trip > 0) {
                const int at = (w - trips) & mask;
                const double back = ends_[at] + tripped * (double(ends_[(at - 1) & mask]) - ends_[at]);
                soaked_ += a_long * (back - soaked_);
                inside += kind.rings * soaked_;
                ends_[w] = float(inside);
            }
            heard[k] = float((from - was) * rate + shell * inside);
        } else {
            double inside = near;
            if (trip > 0) {
                const int at = (w - trips) & mask;
                const double back = ends_[at] + tripped * (double(ends_[(at - 1) & mask]) - ends_[at]);
                soaked_ += a_long * (back - soaked_);
                inside += kind.rings * soaked_;
                ends_[w] = float(inside);
            }
            heard[k] = float(inside);
        }
        was = from;
        ref[k] = float(std::sqrt(r2));
        air[k] = float((a2 / breathing) * (a2 / breathing));
        opened[k] = began ? 1.0f : 0.0f;
        drop[k] = float(across / kAtm);
        w = (w + 1) & mask;
    }
    w_ = w, ph_ = ph, plenum_ = p1, box_ = p2, snorkel_ = qs, was_ = was;
}

} // namespace gt4r::audio::engine_synth
