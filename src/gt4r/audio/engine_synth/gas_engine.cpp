#include "gt4r/audio/engine_synth/gas_engine.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#if defined(__SSE2__) || defined(_M_X64)
#include <pmmintrin.h>
#include <xmmintrin.h>
#endif

namespace gt4r::audio::engine_synth {
namespace {
constexpr double kPi = 3.14159265358979323846, kR = 287.0, kAir = 101325.0, kRate = 48000.0, kStep = 0.85;

// Very small numbers count as nothing while the engine runs: they would cost a processor a hundred times as long.
struct NoTinyNumbers {
#if defined(__SSE2__) || defined(_M_X64)
    unsigned before = _mm_getcsr();
    NoTinyNumbers() { _mm_setcsr(before | 0x8040); }
    ~NoTinyNumbers() { _mm_setcsr(before); }
#endif
};

// Powers, quick and right to one part in a billion.
inline double log_2(double x) {
    uint64_t i;
    std::memcpy(&i, &x, 8);
    int e = int(i >> 52) - 1023;
    i = (i & 0xfffffffffffffull) | 0x3ff0000000000000ull;
    double z;
    std::memcpy(&z, &i, 8);
    if (z > 1.4142135623730951) z *= 0.5, e++;
    const double t = (z - 1) / (z + 1), w = t * t;
    return e + 2.8853900817779268 * t * (1 + w * (1. / 3 + w * (1. / 5 + w * (1. / 7 + w * (1. / 9 + w * (1. / 11 + w / 13))))));
}
inline double exp_2(double x) {
    if (x < -1000) return 0;
    const double n = std::floor(x + 0.5), f = (x - n) * 0.69314718055994531;
    const uint64_t i = uint64_t(int64_t(n) + 1023) << 52;
    double p;
    std::memcpy(&p, &i, 8);
    return p * (1 + f * (1 + f * (0.5 + f * (1. / 6 + f * (1. / 24 + f * (1. / 120 + f * (1. / 720 + f * (1. / 5040 + f / 40320))))))));
}
inline double power(double x, double y) { return x <= 0 ? 0 : exp_2(y * log_2(x)); }

// What a hole of area a lets through from a room at p1, t1 to one at p2, kg/s. (Choked under about half the pressure.)
double hole(double a, double p1, double t1, double p2, double g) {
    double x = std::min(p2 / p1, 1.0);
    if (x < 0.6) x = std::max(x, power(2 / (g + 1), g / (g - 1)));
    const double q = power(x, 1 / g);
    return a * p1 * std::sqrt(2 * g / (g - 1) * std::max(0.0, q * (q - x)) / (kR * t1));
}

// Along a curve given by its points; past its ends it stays level.
double along(const std::vector<CurvePoint>& curve, double x) {
    if (x <= curve.front().x) return curve.front().y;
    for (size_t i = 1; i < curve.size(); i++)
        if (x < curve[i].x) return curve[i - 1].y + (curve[i].y - curve[i - 1].y) * (x - curve[i - 1].x) / (curve[i].x - curve[i - 1].x);
    return curve.back().y;
}

// A cam: the valve's lift by the crank's degrees from the middle of its opening. The points go from the valve's opening to its full lift.
struct Cam {
    static constexpr int kMost = 16;
    double lift[kMost], half[kMost];
    int count = 0;
    void set(const std::vector<CurvePoint>& shape, double most, double open) {
        count = int(std::min(shape.size(), size_t(kMost)));
        for (int i = 0; i < count; i++) lift[i] = shape[i].y / shape[count - 1].y * most, half[i] = shape[i].x / shape[0].x * open / 2;
    }
    double at(double x) const {
        x = std::fabs(x);
        if (x >= half[0]) return 0;
        const int last = count - 1;
        for (int i = 1; i < last; i++)
            if (x >= half[i]) return lift[i - 1] + (half[i - 1] - x) / (half[i - 1] - half[i]) * (lift[i] - lift[i - 1]);
        const double w = x / half[last - 1];
        return lift[last] - (lift[last] - lift[last - 1]) * w * w;
    }
};

struct Face { double mass, push, energy; }; // what crosses, for each square meter
struct State { double density, speed, pressure; };

// A pipe's end at a room at p0, d0 (speed counted outward): gas that leaves meets the room's pressure; gas that comes in starts from rest.
State ending(double g, State s, double d0, double p0) {
    const double c = std::sqrt(g * s.pressure / s.density), dc = s.density * c;
    if (s.pressure + dc * s.speed >= p0) {
        const double d = s.density * power(p0 / s.pressure, 1 / g), c1 = std::sqrt(g * p0 / d), u = std::max(0.0, s.speed + 2 / (g - 1) * (c - c1));
        return u > c1 ? s : State{d, u, p0};
    }
    const double c2 = g * p0 / d0, most = -0.95 * std::sqrt(c2);
    const bool cold = std::fabs(g - 1.4) < 1e-6; // (the cold air's power is 3 1/2: a square root does it)
    double u = std::min(0.0, s.speed);
    for (int k = 0; k < 4; k++) {
        const double z = std::max(0.3, 1 - (g - 1) / 2 * u * u / c2), p = p0 * (cold ? z * z * z * std::sqrt(z) : power(z, g / (g - 1))), by = (s.pressure + dc * (s.speed - u) - p) / (-dc + g * u / c2 * p / z);
        u = std::clamp(u - by, most, 0.0);
        if (std::fabs(by) < 1e-3) break;
    }
    const double z = 1 - (g - 1) / 2 * u * u / c2;
    const double thin = cold ? z * z * std::sqrt(z) : power(z, 1 / (g - 1));
    return {d0 * thin, u, p0 * thin * z};
}
Face crossing(double g, State s) {
    const double m = s.density * s.speed;
    return {m, m * s.speed + s.pressure, s.speed * (g / (g - 1) * s.pressure + 0.5 * m * s.speed)};
}
// The face between two states (HLLC), one at a time: where a pipe runs into another.
Face between(double g, State l, State r) {
    const double cl = std::sqrt(g * l.pressure / l.density), cr = std::sqrt(g * r.pressure / r.density), wl = std::min(l.speed - cl, r.speed - cr), wr = std::max(l.speed + cl, r.speed + cr);
    if (wl >= 0) return crossing(g, l);
    if (wr <= 0) return crossing(g, r);
    const double ml = l.density * (wl - l.speed), mr = r.density * (wr - r.speed), mid = (r.pressure - l.pressure + l.speed * ml - r.speed * mr) / (ml - mr);
    const State& s = mid >= 0 ? l : r;
    const double w = mid >= 0 ? wl : wr, m = mid >= 0 ? ml : mr, star = m / (w - mid), e = s.pressure / (g - 1) + 0.5 * s.density * s.speed * s.speed;
    Face f = crossing(g, s);
    f.mass += w * (star - s.density);
    f.push += w * (star * mid - s.density * s.speed);
    f.energy += w * (star * (e / s.density + (mid - s.speed) * (mid + s.pressure / m)) - e);
    return f;
}
} // namespace

struct GasEngine::Inside {
    enum End { Valve, Room, Merged, Open, Into, Throttle };
    struct Pipe {
        int row, first, count = 0, from = 0, to = 0; // from, to: the cylinder, the box or the pipe at that end
        End start = Merged, end = Open;
        double cut = 0, wall = 0, pushed = 0;        // pushed: how fast the air outside an open end moves already
    };
    struct Box { double volume, mass, energy, gamma, wall, skin; };
    struct Stretch { int from, to; }; // perforated slices
    struct Cylinder { double mass, pressure, volume, burnt = 1, heat = 0, spark = 10, burn = 52, charge = 1, was = -1, loss = 0; };

    EngineParts parts;
    const RowWork* work = &best_row_work();
    Row row[2]; // the exhaust, the intake
    std::vector<Pipe> pipes;
    std::vector<Box> boxes;
    std::vector<Stretch> perforated;
    Cylinder cyl[4];
    Cam exhaust_cam, intake_cam;
    Face valve[8] = {}; // the exhaust's, then the intake's
    double across[8] = {}; // the pressure across each
    double merged[24][3], merged_area[24];
    double in_mass[4] = {}, in_energy[4] = {}, done = 0; // what each cylinder draws in a stride, and the gases' work
    int exhaust_pipe[4], intake_pipe[4], tail = 0, snorkel = 0, plenum = 0;
    double exhaust_middle = 0, intake_middle = 0, piston = 0, swept = 0, least = 0, loss_by = 0;
    double angle = 0, rpm = 850, throttle = 0.03, torque = 0, spark = 10, burn = 52, thin = 0; // thin: 1 with the throttle nearly shut, 0 under load
    bool fuel = true, idling = false;
    double left[2] = {}, was[2] = {}, side[2] = {}, side_by[2] = {}; // left: m3 out of each open end since the last sample
    uint32_t seed = 5, hiss = 77;
    double rush_by = 0, rush_width = 0, rough = 0, slow = 0; // the rush of the gas: see rushing()
    // The engine's own steps, whose ends fall anywhere between the samples: `left` at each, by seconds from the last sample.
    struct Knot { double at, left[2]; };
    static constexpr int kKnots = 32;
    Knot knots[kKnots];
    int knot_count = 0;
    double pace = 1e-5; // seconds a step
    long strides = 0;

    double chance() { // about -3 to 3
        double s = 0;
        for (int i = 0; i < 12; i++) seed = seed * 1664525u + 1013904223u, s += seed / 4294967296.;
        return s - 6;
    }
    // The gas is rough where it leaves the last baffles and the pipe's end. The sound of that grows with the cube of its speed, and
    // moves up with it: strongest about where half the pipe's width passes by in one swing. q: m3/s, at a sample.
    double rushing(double q) {
        hiss = hiss * 1664525u + 1013904223u;
        const double u = std::min(300.0, std::fabs(q) * rush_by), by = std::min(0.9, 2 * kPi * 0.5 * u / rush_width / kRate);
        rough += ((hiss / 4294967296. - 0.5) * 3.4641 - rough) * by;      // (evenly spread from -0.5 to 0.5, made 1 strong)
        slow += (rough - slow) * by / 4;
        return 0.2e-6 * parts.rush * u * u * u * (rush_width / 0.042) * (rough - slow) * std::sqrt((2 - by) / std::max(by, 1e-6));
    }
    double gamma(const Pipe& p) const { return row[p.row].gamma; }

    int pipe(int r, double wall, End start, int from) {
        Pipe p;
        p.row = r, p.first = row[r].count + 1, p.wall = wall, p.start = start, p.from = from;
        pipes.push_back(p);
        return int(pipes.size()) - 1;
    }
    int box(double volume, double t, double g, double wall) {
        boxes.push_back({volume, kAir * volume / (kR * t), kAir * volume / (g - 1), g, wall, 5 * std::pow(volume, 2. / 3)});
        return int(boxes.size()) - 1;
    }
    void add(int which, double length, double a, double b, double cut, double t, EngineParts::Piece::Kind kind = EngineParts::Piece::Pipe, double shell = 0) {
        Pipe& p = pipes[which];
        Row& x = row[p.row];
        const int k = std::max(1, int(length / cut + 0.5));
        if (!p.count) p.cut = cut;
        const double open = kind == EngineParts::Piece::Catalyst ? 0.75 : 1, g = x.gamma, channel = 0.0011;
        for (int i = 0; i < k && p.first + p.count + 2 < Row::kMost; i++) {
            const double w0 = a + (b - a) * i / k, w1 = a + (b - a) * (i + 1.) / k, a0 = kPi * w0 * w0 / 4 * open, a1 = kPi * w1 * w1 / 4 * open, area = (a0 + a1) / 2, width = (w0 + w1) / 2;
            const int j = p.first + p.count++;
            if (j == p.first) x.area[j] = float(a0);
            x.area[j + 1] = float(a1);
            x.per_volume[j] = float(1 / (area * p.cut));
            x.per_length[j] = float(1 / p.cut);
            x.density[j] = float(kAir / (kR * t)), x.inverse[j] = 1 / x.density[j];
            x.energy[j] = float(kAir / (g - 1));
            x.rub[j] = float(0.012 / width);
            x.narrow[j] = kind == EngineParts::Piece::Catalyst ? float(32 * 4e-5 / (channel * channel)) : 0;
            x.heat[j] = kind == EngineParts::Piece::Catalyst ? 0 : float(0.0032 * 4 / width * g / (g - 1) * kR);
            x.shell_d[j] = x.density[j], x.shell_e[j] = x.energy[j], x.seep[j] = x.beside[j] = 0;
            if (kind != EngineParts::Piece::Perforated) continue;
            x.seep[j] = float(0.25 * kPi * width / (area * 220)); // a quarter of the wall is holes
            x.beside[j] = float(area / ((kPi * shell * shell / 4 - area) * 0.92));
            // (the passes run on over up to seven slices past a stretch: one that begins among them joins it)
            if (perforated.empty() || j > perforated.back().to + 7) perforated.push_back({j, j});
            perforated.back().to = j + 1;
        }
    }
    void close(int which, End end, int to) {
        Pipe& p = pipes[which];
        Row& x = row[p.row];
        p.end = end, p.to = to;
        for (int j : {p.first - 1, p.first + p.count}) x.density[j] = x.density[j < p.first ? p.first : p.first + p.count - 1], x.wall[j] = 300;
        for (int i = 0; i < p.count; i++) x.wall[p.first + i] = float(p.wall);
        x.count = p.first + p.count + 1;
    }

    void build();
    void ends(int r, double dt);
    void stride();
    void step(float* exhaust, float* intake);
    void turn_cylinder(int i, double turn, double dt, double share, bool shut);
    double volume_at(double x) const { // of a cylinder, its crank turned by x from the top
        const double r = parts.stroke / 2, s = r * std::sin(x);
        return least + piston * (r * (1 - std::cos(x)) + parts.rod - std::sqrt(parts.rod * parts.rod - s * s));
    }
   // What crosses a valve, and the state it leaves in the pipe's first face. Gives the enthalpy that goes with it, J/kg.
    double through(int which, const Pipe& p, double area, double most_by, double pc, double tc, double volume, double& d) {
        const Row& x = row[p.row];
        const int j = p.first;
        const double g = x.gamma, a = x.area[j], d1 = x.density[j], u1 = x.speed[j], p1 = x.pressure[j], z = d1 * x.sound[j];
        if (area < 1e-9) {
            d = 0;
            valve[which] = {0, std::max(3000.0, p1 - z * u1), 0};
            return 0;
        }
        // The valve and the pipe's own push back are solved together: with no flow the pipe would stand at `rest`, and each kg/s
        // takes w off the pressure across the valve.
        const double gc = std::max(1.24, 1.40 - 7.0e-5 * tc), t1 = p1 / (d1 * kR), rest = p1 - z * u1, over = pc - rest, size = std::fabs(over);
        const bool out = over >= 0;
        const double w = z * kR * (out ? tc : t1) / (p1 * a);
        double h, drop = std::clamp(across[which], 1.0, size + 1); // (from where it stood a step ago)
        d = 0;
        for (int i = 0; i < 2; i++) {
            const double c = out ? hole(area, pc, tc, pc - drop, gc) : hole(area, pc + drop, t1, pc, g), k2 = c * c / drop;
            d = 0.5 * (-k2 * w + std::sqrt(k2 * k2 * w * w + 4 * k2 * size)), drop = std::max(1.0, size - w * d);
        }
        across[which] = drop;
        if (out) d = std::min(d, 0.6 * size * volume / (gc * kR * tc) / most_by), h = gc / (gc - 1) * kR * tc;
        else d = -std::min(d, 0.6 * size * volume / (g * kR * t1) / most_by), h = g / (g - 1) * kR * t1;
        const double carried = d > 0 ? g / (g - 1) * kR * tc : h;
        double u, push;
        if (d > 0) {
            const double k = d * (g - 1) / (g * a), qa = z + k / 2, qb = p1 - z * u1, root = std::sqrt(qb * qb + 4 * qa * k * carried);
            u = std::min(qb > 0 ? 2 * k * carried / (qb + root) : (root - qb) / (2 * qa), std::sqrt((g - 1) * carried / (1 + (g - 1) / 2)));
            push = std::max(p1 + z * (u - u1), k * (carried - u * u / 2) / u);
        } else {
            u = d / (d1 * a), push = p1 + z * (u - u1);
        }
        push = std::max(3000.0, push);
        valve[which] = {d / a, push + d * u / a, d * carried / a};
        return h;
    }
};

void GasEngine::Inside::build() {
    const EngineParts& e = parts;
    const double open_e = 180 + e.exhaust_opens + e.exhaust_closes, open_i = 180 + e.intake_opens + e.intake_closes;
    exhaust_cam.set(e.exhaust_cam, e.exhaust_lift, open_e), intake_cam.set(e.intake_cam, e.intake_lift, open_i);
    exhaust_middle = 180 - e.exhaust_opens + open_e / 2, intake_middle = 360 - e.intake_opens + open_i / 2;
    piston = kPi * e.bore * e.bore / 4, swept = piston * e.stroke, least = swept / (e.compression - 1), loss_by = 3.26 * std::pow(e.bore, -0.2);
    pipes.clear(), boxes.clear(), perforated.clear();
    row[0].gamma = 1.33f, row[1].gamma = 1.4f;
    row[0].clear(), row[1].clear();

    const double hot = 950, wall = 850, cut = e.slice;
    for (int i = 0; i < 4; i++) {
        const int p = exhaust_pipe[i] = pipe(0, wall, Valve, i);
        add(p, e.port_length, e.port_from, e.port_to, cut, hot);
        add(p, 0.03, e.port_to, e.tube_width, cut, hot);
        add(p, e.tube[i] - 0.03, e.tube_width, e.tube_width, cut, hot);
        close(p, Into, 4);
    }
    int p = pipe(0, wall - 120, Merged, 0);
    double t = hot - 100, tw = wall - 150;
    for (const auto& s : e.exhaust) {
        if (s.kind == EngineParts::Piece::Box) {
            const int b = box(s.length, t, row[0].gamma, tw);
            close(p, Room, b);
            p = pipe(0, tw, Room, b);
        } else {
            add(p, s.length, s.width, s.kind == EngineParts::Piece::Cone ? s.to : s.width, cut, t, s.kind, s.to);
        }
        t = std::max(500.0, t - 25), tw = std::max(420.0, tw - 40), pipes[p].wall = tw;
    }
    close(tail = p, Open, 0);

    plenum = box(e.plenum, 310, 1.4, 330);
    const int air = box(e.air_box, 300, 1.4, 310);
    for (int i = 0; i < 4; i++) {
        p = intake_pipe[i] = pipe(1, 360, Valve, i + 4);
        add(p, 0.085, 0.034, e.runner_width, e.intake_slice, 320);
        add(p, e.runner, e.runner_width, e.runner_width * 1.05, e.intake_slice, 320);
        close(p, Room, plenum);
    }
    p = pipe(1, 310, Room, air), add(p, 0.55, 0.06, 0.06, e.intake_slice, 305), close(p, Throttle, plenum);
    p = snorkel = pipe(1, 305, Room, air), add(p, 0.25, 0.055, 0.055, e.intake_slice, 300), close(p, Open, 0);

    const auto& at = parts.fires;
    angle = 0, torque = 0, strides = 0, pace = 1e-5, knot_count = 2;
    knots[0] = {-1e-5, {}}, knots[1] = {}, left[0] = left[1] = 0;
    std::fill(std::begin(in_mass), std::end(in_mass), 0.0), std::fill(std::begin(in_energy), std::end(in_energy), 0.0);
    for (int i = 0; i < 4; i++) {
        cyl[i] = Cylinder{};
        cyl[i].mass = kAir * (least + swept / 2) / (kR * 500), cyl[i].pressure = kAir, cyl[i].volume = volume_at(std::fmod(1440 - at[i], 720) * kPi / 180);
    }
    const double mouth = row[0].area[pipes[tail].first + pipes[tail].count];
    rush_by = 1 / mouth, rush_width = std::sqrt(4 * mouth / kPi), rough = slow = 0;
    for (int s = 0; s < 2; s++) {
        const Pipe& q = pipes[s ? snorkel : tail];
        was[s] = side[s] = 0;
        side_by[s] = 1 - std::exp(-343 / std::sqrt(row[s].area[q.first + q.count] / kPi) / kRate); // heard from the side: a mouth's high notes go forward
    }
}

// The faces at the ends of one row's pipes, and the row a step on.
void GasEngine::Inside::ends(int r, double dt) {
    Row& x = row[r];
    const double g = x.gamma;
    double to_mass[8] = {}, to_energy[8] = {};
    const int n = int(pipes.size());
    auto at = [&](int j) { return State{x.density[j], x.speed[j], x.pressure[j]}; };
    auto put = [&](int j, const Face& f) { x.face_m[j] = float(f.mass), x.face_i[j] = float(f.push), x.face_e[j] = float(f.energy); };
    for (int k = 0; k < n; k++) {
        if (pipes[k].row != r) continue;
        const int a = pipes[k].first, b = a + pipes[k].count;
        for (float* v : {x.density, x.speed, x.pressure, x.inverse, x.sound}) v[a - 1] = v[a], v[b] = v[b - 1];
        merged[k][0] = merged[k][1] = merged[k][2] = merged_area[k] = 0;
    }
    work->faces(x, float(dt));
    for (int k = 0; k < n; k++) {
        const Pipe& p = pipes[k];
        if (p.row != r || p.end != Into) continue;
        const int b = p.first + p.count;
        const Face f = between(g, at(b - 1), at(pipes[p.to].first));
        const double a = x.area[b];
        merged[p.to][0] += f.mass * a, merged[p.to][1] += f.push * a, merged[p.to][2] += f.energy * a, merged_area[p.to] += a;
        put(b, f);
    }
    auto room = [&](int b, State s) {
        const Box& q = boxes[b];
        return ending(g, s, q.mass / q.volume, (q.gamma - 1) * q.energy / q.volume);
    };
    for (int k = 0; k < n; k++) {
        Pipe& p = pipes[k];
        if (p.row != r) continue;
        const int a = p.first, b = a + p.count;
        if (p.start == Valve) {
            put(a, valve[p.from]);
        } else if (p.start == Merged) {
            const double area = x.area[a];
            put(a, {merged[k][0] / area, (merged[k][1] + x.pressure[a] * (area - merged_area[k])) / area, merged[k][2] / area});
        } else {
            State s = at(a);
            s.speed = -s.speed;
            s = room(p.from, s);
            s.speed = -s.speed;
            const Face f = crossing(g, s);
            put(a, f);
            to_mass[p.from] -= f.mass * x.area[a] * dt, to_energy[p.from] -= f.energy * x.area[a] * dt;
        }
        const State s = at(b - 1);
        const double area = x.area[b];
        if (p.end == Room) {
            const Face f = crossing(g, room(p.to, s));
            put(b, f);
            to_mass[p.to] += f.mass * area * dt, to_energy[p.to] += f.energy * area * dt;
        } else if (p.end == Open) {
           // the air outside has to be pushed, as a mass beside a resistance: high notes leave the pipe, low ones turn back
            const double wide = std::sqrt(area / kPi), z = 1.2 * 343, dc = s.density * std::sqrt(g * s.pressure / s.density);
            double out = std::max(0.6 * kAir, (kAir + z * (s.speed + s.pressure / dc - p.pushed)) / (1 + z / dc));
            if (s.speed + (s.pressure - out) / dc > dc / s.density) out = s.pressure;
            p.pushed += dt * (out - kAir) / (1.2 * 0.6133 * wide);
            const Face f = crossing(g, ending(g, s, kAir / (kR * (r ? 300 : 500)), out));
            put(b, f);
            left[r] += f.mass * area / std::max(0.05, s.density) * dt;
        } else if (p.end == Throttle) {
           // the throttle and the pipe's own push back are solved together
            const Box& q = boxes[p.to];
            const double pb = (q.gamma - 1) * q.energy / q.volume, tb = pb / (q.mass / q.volume * kR), t1 = s.pressure / (s.density * kR);
            const double hole_area = 0.82 * kPi * parts.throttle_width * parts.throttle_width / 4 * std::min(1.0, 0.006 + 0.994 * throttle * throttle * (2 - throttle));
            const double z = s.density * std::sqrt(g * s.pressure / s.density), over = s.pressure + z * s.speed - pb, way = over < 0 ? -1 : 1, size = std::fabs(over), w = z / (s.density * area);
            double d = 0, drop = size / 2;
            for (int i = 0; i < 3; i++) {
                drop = std::max(1.0, drop);
                const double c = hole(hole_area, way > 0 ? pb + drop : pb, way > 0 ? t1 : tb, way > 0 ? pb : pb - drop, g), k2 = c * c / drop;
                d = 0.5 * (-k2 * w + std::sqrt(k2 * k2 * w * w + 4 * k2 * size)), drop = size - w * d;
            }
            d *= way;
            const double u = d / (s.density * area), h = g / (g - 1) * kR * (d > 0 ? t1 : tb);
            put(b, {d / area, std::max(3000.0, s.pressure - z * (u - s.speed)) + d * u / area, d * h / area});
            to_mass[p.to] += d * dt, to_energy[p.to] += d * h * dt;
        }
    }
    work->move(x, float(dt));
    if (r == 0)
        for (const Stretch& s : perforated) work->shells(x, s.from, s.to, float(dt));
    for (size_t j = 0; j < boxes.size(); j++) {
        Box& q = boxes[j];
        if ((q.gamma > 1.36) != (r == 1)) continue;
        q.mass = std::max(1e-9, q.mass + to_mass[j]), q.energy += to_energy[j];
        q.energy -= 30 * q.skin * ((q.gamma - 1) * q.energy / (q.mass * kR) - q.wall) * dt;
    }
}

// A cylinder a step on, to `turn` degrees of the crank, with this share of what it draws in the stride. shut: its exhaust valve stays shut.
void GasEngine::Inside::turn_cylinder(int i, double turn, double dt, double share, bool shut) {
    static constexpr double uneven[4] = {.5, -.8, .9, -.6};
    Cylinder& c = cyl[i];
    const double ph = std::fmod(turn - parts.fires[i] + 1440, 720), v = volume_at(ph * kPi / 180), v0 = c.volume, p = c.pressure, t = p * v0 / (c.mass * kR), g = std::max(1.24, 1.40 - 7.0e-5 * t);
    // the burn, counted from the turn before it, so that a late spark can fall past the top
    const double now = ph < 360 ? ph + 360 : ph - 360, then = c.was < 360 ? c.was + 360 : c.was - 360, lit = 360 - c.spark + 7;
    if (c.was >= 0 && then < lit && now >= lit && now < lit + 90) {
        c.burnt = 0, c.heat = !fuel ? 0 : c.mass / 13.8 * 43.5e6 * 0.93 * (1 + parts.uneven_fill * uneven[i]) * c.charge * (12.8 / 14.6);
    }
    if (c.was < 300 && ph >= 300) {
        // No two firings are alike, least of all in the thin, half burnt gas of an idle. A burn is never much shorter than usual: it would crack.
        const double most = parts.uneven_burn + thin * parts.idle_burn;
        c.spark = spark + std::clamp(most * 3 * chance(), -15.0, 15.0), c.burn = burn * std::exp(std::clamp(most * 0.1 * chance(), -0.35, 0.6));
        c.charge = parts.idle_charge > 0 ? std::clamp(1 + thin * parts.idle_charge * chance(), 0.4, 1.4) : 1;
    }
    c.was = ph;
    const double since = now >= lit && now < lit + 220 ? now - lit : -1;
    double heat = 0;
    if (c.burnt < 1 && since >= 0) {
        const double z = since / c.burn, part = z >= 1 ? 1 : 1 - std::exp(-5 * z * z * z);
        heat = c.heat * (part - c.burnt), c.burnt = part;
    }
    if ((strides & 1) == (i & 1)) c.loss = loss_by * power(p / 1000 * (2.28 * 2 * parts.stroke * rpm / 60 + (since >= 0 && ph < 200 ? 5 : 0)), 0.8) * power(t, -0.53);
    const double lost = c.loss * (2.3 * piston + 4 * (v - least) / parts.bore) * (t - 470) * dt;
    const double pn = std::max(4000.0, p + (g - 1) / v * (heat - lost - in_energy[i] * share) - g * p * (v - v0) / v);
    done += (0.5 * (p + pn) - kAir) * (v - v0);
    c.mass = std::max(1e-7, c.mass - in_mass[i] * share), c.pressure = pn, c.volume = v;
    if (shut) return;
    const double lift = exhaust_cam.at(ph - exhaust_middle);
    double d;
    const double h = through(i, pipes[exhaust_pipe[i]], lift > 0 ? parts.exhaust_flow * along(parts.valve_flow, lift / parts.exhaust_valve) : 0, dt, pn, pn * v / (c.mass * kR), v, d);
    c.mass = std::max(1e-7, c.mass - d * dt), c.pressure = std::max(4000.0, pn - (g - 1) / v * d * h * dt);
}

// Two steps of the exhaust and one, as long, of the intake, whose gas is slower and cut into longer slices. A step is as long as the
// exhaust's fastest wave allows, and is lengthened by little at a time: a sudden change of it would be heard.
void GasEngine::Inside::stride() {
    static constexpr int kSteps = 2;
    static constexpr double kLongest = 1 / 40000.;
    const Box& box = boxes[plenum];
    if ((strides++ & 7) == 0) {
        const double load = (box.gamma - 1) * box.energy / box.volume / kAir;
        spark = idling ? parts.idle_spark : along(parts.spark, rpm);
        if (!idling && rpm > 1200) spark += 10 * std::max(0.0, 1 - box.mass / box.volume * kR * 310 / kAir * 1.05); // (thin mixture is lit earlier)
        burn = 52 + 16 * std::max(0.0, 1 - load);
        thin = std::clamp((0.75 - load) / 0.3, 0.0, 1.0);
    }
    pace = std::min({pace * 1.01, kStep / work->look(row[0]), kStep / kSteps / work->look(row[1]), kLongest});
    const double dt = pace, whole = dt * kSteps, w = rpm * kPi / 30, degrees = 180 / kPi, from = angle * degrees, to = (angle + w * whole) * degrees, middle = (from + to) / 2;
    // the intake first; what each cylinder draws is handed over evenly through the exhaust's steps
    for (int i = 0; i < 4; i++) {
        const double ph = std::fmod(middle - parts.fires[i] + 1440, 720);
        double lift = intake_cam.at(ph - intake_middle), d;
        if (ph < 60) lift = std::max(lift, intake_cam.at(ph + 720 - intake_middle));
        const Cylinder& c = cyl[i];
        const double h = through(i + 4, pipes[intake_pipe[i]], lift > 0 ? parts.intake_flow * along(parts.valve_flow, lift / parts.intake_valve) : 0, whole, c.pressure, c.pressure * c.volume / (c.mass * kR), c.volume, d);
        in_mass[i] = d * whole, in_energy[i] = d * h * whole;
    }
    ends(1, whole);

    done = 0;
    bool shut[4];
    for (int i = 0; i < 4; i++) {
        const auto lifted = [&](double turn) { return exhaust_cam.at(std::fmod(turn - parts.fires[i] + 1440, 720) - exhaust_middle) > 0; };
        shut[i] = !lifted(from) && !lifted(to);
        if (shut[i]) turn_cylinder(i, to, whole, 1, true); // (nothing passes between it and the pipe: once a stride does)
    }
    for (int s = 0; s < kSteps; s++) {
        if (s) work->look(row[0]);
        angle += w * dt;
        for (int i = 0; i < 4; i++) {
            double none;
            if (shut[i]) through(i, pipes[exhaust_pipe[i]], 0, dt, 0, 0, 0, none);
            else turn_cylinder(i, angle * degrees, dt, 1. / kSteps, false);
        }
        ends(0, dt);
        const Knot& last = knots[knot_count - 1];
        knots[knot_count++] = {last.at + dt, {left[0], left[1]}};
    }
    // (the intake's flow is spread evenly over its longer step)
    knots[knot_count - 2].left[1] = (knots[knot_count - 3].left[1] + left[1]) / 2;
    if (angle > 4e3 * kPi) angle -= 4e3 * kPi;
    torque += (done / (w * whole) - torque) * 0.0007 * whole * kRate; // the gases' push on the crank, smoothed over about a turn
}

void GasEngine::Inside::step(float* exhaust, float* intake) {
    const double at = 1 / kRate;
    while (knot_count < 4 || knots[knot_count - 2].at < at) stride();
    int k = 1;
    while (knots[k + 1].at < at) k++;
    // what has left the pipes at the sample, on a curve through the steps' ends beside it
    const Knot &a = knots[k - 1], &b = knots[k], &c = knots[k + 1], &d = knots[k + 2];
    const double h = c.at - b.at, x = (at - b.at) / h, before = b.at - a.at, after = d.at - c.at;
    double now[2];
    for (int s = 0; s < 2; s++) {
        const double fa = (b.left[s] - a.left[s]) / before, fb = (c.left[s] - b.left[s]) / h, fc = (d.left[s] - c.left[s]) / after;
        const double m0 = (fa * h + fb * before) / (before + h), m1 = (fb * after + fc * h) / (h + after);
        now[s] = b.left[s] + h * x * (m0 + x * (3 * fb - 2 * m0 - m1 + x * (m0 + m1 - 2 * fb)));
        // the sound a meter off: how fast the flow out of the pipe's end changes
        const double q = now[s] * kRate, y = 1.2 * (q - was[s]) * kRate / (4 * kPi);
        was[s] = q, side[s] += (y - side[s]) * side_by[s], left[s] -= now[s];
    }
    // the knots that are needed again, counted from this sample
    const int past = k - 1;
    for (int i = past; i < knot_count; i++) knots[i - past] = {knots[i].at - at, {knots[i].left[0] - now[0], knots[i].left[1] - now[1]}};
    knot_count -= past;
    *exhaust = float(parts.rush > 0 ? side[0] + rushing(was[0]) : side[0]);
    if (intake) *intake = float(side[1]);
}

GasEngine::GasEngine() : in_(std::make_unique<Inside>()) { build({}); }
GasEngine::~GasEngine() = default;
void GasEngine::build(const EngineParts& parts) { in_->parts = parts, in_->build(); }
void GasEngine::set_revs(double rpm, double throttle) { in_->rpm = rpm, in_->throttle = throttle; }
void GasEngine::use(const RowWork& work) { in_->work = &work; }

void GasEngine::run(float* exhaust, float* intake, int n, double rpm, double throttle, bool fuel, bool idling) {
    [[maybe_unused]] const NoTinyNumbers still;
    Inside& e = *in_;
    const double r0 = e.rpm, t0 = e.throttle;
    e.fuel = fuel, e.idling = idling;
    for (int k = 0; k < n; k++) {
        const double z = (k + 1.) / n;
        e.rpm = r0 + z * (rpm - r0), e.throttle = t0 + z * (throttle - t0);
        e.step(exhaust + k, intake ? intake + k : nullptr);
    }
}
double GasEngine::rpm() const { return in_->rpm; }
double GasEngine::throttle() const { return in_->throttle; }
double GasEngine::torque() const { return in_->torque; }
int GasEngine::slices() const { return in_->row[0].count + in_->row[1].count; }
const char* GasEngine::work() const { return in_->work->name; }

} // namespace gt4r::audio::engine_synth
