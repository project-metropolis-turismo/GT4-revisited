#include "gt4r/audio/engine_synth/exhaust_pipe.h"

#include <algorithm>
#include <cmath>

namespace gt4r::audio::engine_synth {

namespace {

constexpr double kPi = 3.14159265358979323846;

// The pipe. kSpeed: of sound in the hot gas, m/s (about 400 degrees C on average along the pipe); kInlet: what the
// engine's end sends back of a wave (mostly shut valves and the collector), under kInletTop Hz; kBare: the same
// for a bare pipe, with no converter, silencer or cone: straight off its headers' collector, where a wave gets away
// up the other headers; kEndTop: the note
// over which the open end sends little back, against a still, perfect end's (both ends send back the pipe's lowest
// notes and little over them: a real tube does not ring at all its notes); kFlow: what a wave keeps each time along
// the pipe against the stream of gas and the walls' roughness; kWall: the walls' rubbing, which takes the top off
// and more so in a long thin pipe; kFar: the frequency under which the tail gives less and less sound for the same
// puff (an open end hardly radiates low notes); kTop: the frequency over which the gas's own churning takes the
// high notes off; kSeconds: the longest response counted; kQuiet: the share kept of the loudness that silencers,
// converters and the pipe's shape take or give; kBends: how many bends these figures stand for; kBend: what a wave
// keeps at one more bend, where the gas swirls; kDull: how much lower each more bend puts kTop.
constexpr double kSpeed = 520, kInlet = 0.7, kBare = 0.35, kInletTop = 250, kEndTop = 0.25, kFlow = 0.8, kWall = 3.9e-5;
constexpr double kFar = 120, kTop = 5500, kSeconds = 0.5, kQuiet = 0.5, kBends = 4, kBend = 0.97, kDull = 0.08;

// What can stand along the pipe. keeps: what passes of the low notes; top: the share of the high notes that passes
// of that, over the frequency at. A chambered silencer is a box `wider` times the pipe's area and `long` m: a wave
// is sent back where the pipe opens into the box and again where the box narrows. A resonator takes out its note
// (Hz) down to `depth` of its strength, `wide` being the note over the width of the dip.
struct Passed {
    double keeps, top, at;
};
constexpr Passed kCat{0.8, 0.45, 2000}, kThrough{0.93, 0.3, 700}, kChamber{0.85, 0.12, 250};
constexpr double kChamberWider = 4, kChamberLong = 0.4;
constexpr double kResonatorNote = 130, kResonatorDepth = 0.25, kResonatorWide = 3;
// Where they stand, as shares of the pipe's length from the engine: the converters near the engine, the silencers
// from the middle to the tail.
constexpr double kCatPlaces[2] = {0.15, 0.3}, kSilencerPlaces[3] = {0.45, 0.65, 0.9};

// The pipe's width along its length: from each place on (a share of the length), its area against the pipe's own.
struct Cut {
    double at, wide;
};
const std::vector<Cut>& cuts_of(Shape shape) {
    static const std::vector<Cut> plain{}, step{{0.5, 1.4}}, narrow{{0.92, 0.5}};
    static const std::vector<Cut> megaphone{{0.86, 1.35}, {0.89, 1.8}, {0.92, 2.4}, {0.95, 3.1}, {0.98, 4}};
    switch (shape) {
    case Shape::Step: return step;
    case Shape::Megaphone: return megaphone;
    case Shape::Narrow: return narrow;
    default: return plain;
    }
}

// The pipe's own metal: its wall is struck by each pulse and rings, as a struck tube does. notes: the wall's notes
// for a pipe of 57 mm, Hz (they go up as the pipe narrows, by the square of its width); lasts: how long a note
// rings, s; level: the ring's strength against the gas's sound; bright: what it does to the frequency over which
// the high notes go.
struct MetalFigures {
    std::vector<double> notes;
    double lasts, level, bright;
};
const MetalFigures& figures_of(Metal metal) {
    static const MetalFigures steel{{1270, 3600, 6900}, 0.012, 0.12, 1}, worn{{1500, 4200}, 0.004, 0.04, 0.75};
    static const MetalFigures titanium{{900, 2100, 3400, 5200, 7800}, 0.01, 0.45, 1.3};
    switch (metal) {
    case Metal::Worn: return worn;
    case Metal::Titanium: return titanium;
    default: return steel;
    }
}

double clamp(double x, double lo, double hi) { return std::min(hi, std::max(lo, x)); }

double area_at(const std::vector<Cut>& cuts, double x) {
    double area = 1;
    for (const Cut& c : cuts)
        if (x >= c.at) area = c.wide;
    return area;
}

} // namespace

ExhaustPipe::Line::Line(double rate, const PipeSpec& spec) {
    const double a = clamp(spec.diameter, 0.02, 0.15) / 2, whole = clamp(spec.length, 0.3, 8) + 0.61 * a;
    const MetalFigures& metal = figures_of(spec.metal);
    const auto pole = [rate](double hz) { return 1 - std::exp((-2 * kPi * std::min(hz, 0.45 * rate)) / rate); };
    // The parts in their order along the pipe, then the stretches between them. A chamber is a stretch of its own.
    // kind: 1 a converter, 2 a straight-through silencer, 3 a chamber, 4 a resonator, 0 a change of width alone.
    struct Place {
        double at;
        int kind;
    };
    std::vector<Place> places;
    for (int i = 0; i < std::min(2, std::max(0, spec.cats)); i++) places.push_back({kCatPlaces[i], 1});
    int boxes = 0;
    for (int i = 0; i < 3; i++) {
        const Silencer s = spec.silencers[i];
        if (s == Silencer::None) continue;
        places.push_back({kSilencerPlaces[i], s == Silencer::Through ? 2 : s == Silencer::Chamber ? 3 : 4});
        if (s == Silencer::Chamber) boxes++;
    }
    const double open = std::max(0.2, whole - boxes * kChamberLong);
    const std::vector<Cut>& cuts = cuts_of(spec.shape);
    for (const Cut& c : cuts) places.push_back({c.at, 0});
    std::stable_sort(places.begin(), places.end(), [](const Place& p, const Place& q) { return p.at < q.at; });

    struct Plan {
        double length, area;
        int pass;
        bool box;
    };
    std::vector<Plan> plans;
    double from = 0;
    for (const Place& p : places) {
        plans.push_back({std::max(0.02, (p.at - from) * open), area_at(cuts, 0.5 * (from + p.at)), p.kind == 3 ? 0 : p.kind, false});
        if (p.kind == 3) plans.push_back({kChamberLong, kChamberWider * area_at(cuts, p.at), 0, true});
        from = p.at;
    }
    plans.push_back({std::max(0.02, (1 - from) * open), area_at(cuts, 0.5 * (from + 1)), 0, false});

    // (each bend more or fewer than usual: a little of the wave lost in the swirl, and of the high notes)
    const double turns = clamp(spec.bends, 0, 12) - kBends, keeps = kFlow * std::pow(kBend, turns);
    const double mouth = a * std::sqrt(area_at(cuts, 1));
    stretches.resize(plans.size());
    for (std::size_t i = 0; i < plans.size(); i++) {
        const Plan& p = plans[i];
        Stretch& s = stretches[i];
        const double delay = (p.length / kSpeed) * rate;
        s.whole = std::max(1, int(std::floor(delay)));
        s.part = std::max(0.0, delay - s.whole);
        s.size = s.whole + 4;
        s.down.assign(s.size, 0);
        s.up.assign(s.size, 0);
        s.area = p.area;
        s.box = p.box;
        // (what a wave keeps along this stretch: its share of the pipe's, and a box's own soaking up)
        s.gain = std::pow(keeps, p.length / whole) * (p.box ? kChamber.keeps : 1);
        // (the walls' rubbing along the whole pipe is taken once, in the last stretch)
        const double rubbing = (0.36 * a) / (kWall * whole);
        s.wall = p.box ? pole(kChamber.at) : i + 1 == plans.size() ? pole(rubbing * rubbing) : 1;
        s.mix = p.box ? kChamber.top : 0; // (a box soaks up only part of the high notes)
        if (p.pass == 4) {
            // (a dip at one note, the same both ways)
            const double w0 = (2 * kPi * kResonatorNote) / rate, al = std::sin(w0) / (2 * kResonatorWide);
            const double depth = std::sqrt(kResonatorDepth), a0 = 1 + al / depth;
            s.pass = 2;
            s.dip[0] = (1 + al * depth) / a0, s.dip[1] = (-2 * std::cos(w0)) / a0, s.dip[2] = (1 - al * depth) / a0;
            s.dip[3] = (-2 * std::cos(w0)) / a0, s.dip[4] = (1 - al / depth) / a0;
        } else if (p.pass) {
            const Passed& k = p.pass == 1 ? kCat : kThrough;
            s.pass = 1, s.keeps = k.keeps, s.top = k.top, s.pole = pole(k.at);
        }
    }
    // (a wider mouth sends back less of the high notes; what leaves is the air moved: the wave times the mouth's area)
    inlet = bare(spec) ? kBare : kInlet;
    a_end = pole((kEndTop * 1.18 * kSpeed) / (2 * kPi * mouth) / 1.73);
    a_in = pole(kInletTop);
    a_far = pole(kFar);
    a_top = pole((metal.bright * kTop) / (1 + kDull * std::max(-kBends, turns)));
    wide = area_at(cuts, 1);
    // (the wall's notes: each a ring struck by what leaves, dying in its own time)
    for (std::size_t i = 0; i < metal.notes.size(); i++) {
        const double narrow = 0.057 / (2 * a), hz = std::min(0.4 * rate, metal.notes[i] * narrow * narrow);
        const double r = std::exp(-1 / (metal.lasts * rate));
        Note m;
        m.c1 = 2 * r * std::cos((2 * kPi * hz) / rate);
        m.c2 = r * r;
        m.g = std::sin((2 * kPi * hz) / rate) * (1 + 0.3 * (int((i * 7) % 3) - 1));
        notes.push_back(m);
    }
    arrive_down.assign(stretches.size(), 0);
    arrive_up.assign(stretches.size(), 0);
}

void ExhaustPipe::Line::reset() {
    for (Stretch& s : stretches) {
        std::fill(s.down.begin(), s.down.end(), 0.0);
        std::fill(s.up.begin(), s.up.end(), 0.0);
        s.w = 0, s.zd = 0, s.zu = 0, s.pz[0] = 0, s.pz[1] = 0;
        std::fill(std::begin(s.dz), std::end(s.dz), 0.0);
    }
    for (Note& m : notes) m.y1 = 0, m.y2 = 0;
    z_end = 0, z_in = 0, z_far = 0, z_top = 0;
}

void ExhaustPipe::Line::step(double x, double& gas, double& wall) {
    const int count = int(stretches.size());
    // What reaches each stretch's two ends now, less what the stretch took.
    for (int i = 0; i < count; i++) {
        Stretch& s = stretches[i];
        const int at = (s.w - s.whole + 2 * s.size) % s.size, before = (at - 1 + s.size) % s.size;
        const double d = s.down[at] * (1 - s.part) + s.down[before] * s.part;
        const double u = s.up[at] * (1 - s.part) + s.up[before] * s.part;
        s.zd += s.wall * (d - s.zd), s.zu += s.wall * (u - s.zu);
        arrive_down[i] = s.gain * (s.mix * d + (1 - s.mix) * s.zd);
        arrive_up[i] = s.gain * (s.mix * u + (1 - s.mix) * s.zu);
    }
    for (Stretch& s : stretches) s.w = (s.w + 1) % s.size;
    // the engine's end
    z_in += a_in * (arrive_up[0] - z_in);
    stretches[0].down[stretches[0].w] = x + inlet * z_in;
    // (a part passed through: one way 0, the other 1)
    const auto through = [](Stretch& s, double v, int way) {
        if (s.pass == 2) {
            double* z = s.dz + 4 * way;
            const double y = s.dip[0] * v + s.dip[1] * z[0] + s.dip[2] * z[1] - s.dip[3] * z[2] - s.dip[4] * z[3];
            z[1] = z[0], z[0] = v, z[3] = z[2], z[2] = y;
            return y;
        }
        if (s.pass == 1) {
            s.pz[way] += s.pole * (v - s.pz[way]);
            return s.keeps * (s.top * v + (1 - s.top) * s.pz[way]);
        }
        return v;
    };
    // between two stretches: a part to pass through, and where the pipe's width changes, a wave sent back
    for (int i = 0; i + 1 < count; i++) {
        Stretch& s = stretches[i];
        Stretch& t = stretches[i + 1];
        const double back = (s.area - t.area) / (s.area + t.area);
        const double d = through(s, arrive_down[i], 0), u = through(s, arrive_up[i + 1], 1);
        t.down[t.w] = (1 + back) * d - back * u;
        s.up[s.w] = back * d + (1 - back) * u;
    }
    // the tail
    Stretch& last = stretches[count - 1];
    const double arrives = arrive_down[count - 1];
    z_end += a_end * (arrives - z_end);
    last.up[last.w] = -z_end;
    const double leaves = wide * (arrives + z_end); // (what goes out is the wave and its upside-down echo together)
    z_top += a_top * (leaves - z_top);
    z_far += a_far * (z_top - z_far);
    double rings = 0;
    for (Note& m : notes) {
        const double v = leaves + m.c1 * m.y1 - m.c2 * m.y2;
        m.y2 = m.y1, m.y1 = v;
        rings += m.g * v;
    }
    gas = z_top - z_far;
    wall = rings;
}

bool ExhaustPipe::bare(const PipeSpec& spec) {
    bool silenced = false;
    for (Silencer s : spec.silencers) silenced = silenced || s != Silencer::None;
    return !(spec.cats > 0 || silenced || spec.shape != Shape::Plain);
}

bool ExhaustPipe::plain(const PipeSpec& spec) {
    return bare(spec) && spec.bends == kBends && spec.metal == Metal::Steel;
}

double ExhaustPipe::ring(Line& line, double rate, const PipeSpec& spec, double& share, std::vector<float>* kept) {
    const int n = int(std::lround(kSeconds * rate));
    std::vector<float> y(n), struck(n);
    line.reset();
    for (int k = 0; k < n; k++) {
        double gas, wall;
        line.step(k == 0 ? 1 : 0, gas, wall);
        y[k] = float(gas), struck[k] = float(wall);
    }
    line.reset();
    // (the wall's ring joins the gas's sound at its level: its energy against the gas's)
    double gas = 0, wall = 0;
    for (int k = 0; k < n; k++) gas += double(y[k]) * y[k], wall += double(struck[k]) * struck[k];
    share = wall > 0 ? figures_of(spec.metal).level * std::sqrt(gas / wall) : 0;
    double energy = 0;
    for (int k = 0; k < n; k++) {
        y[k] = float(y[k] + share * struck[k]);
        energy += double(y[k]) * y[k];
    }
    if (kept) {
        // (cut where what is left is under a millionth of the whole)
        double left = energy;
        int end = n;
        for (int k = n - 1; k > 16; k--) {
            left -= double(y[k]) * y[k];
            if (energy - left > 1e-6 * energy) {
                end = k + 1;
                break;
            }
        }
        y.resize(end);
        *kept = std::move(y);
    }
    return energy;
}

ExhaustPipe::ExhaustPipe(double rate, const PipeSpec& spec) : line_(rate, spec) {
    const double made = ring(line_, rate, spec, share_, nullptr);
    // (a plain open pipe has unit energy; any other is held against the plain open pipe of its length and width)
    double open = made;
    if (!plain(spec)) {
        PipeSpec usual;
        usual.length = spec.length, usual.diameter = spec.diameter;
        Line line(rate, usual);
        line.inlet = kInlet;
        double unused;
        open = ring(line, rate, usual, unused, nullptr);
    }
    if (open <= 0) open = 1;
    // (of the loudness the parts and the shape take or give, only a share is kept)
    gain_ = std::pow(made / open, -0.5 * (1 - kQuiet)) / std::sqrt(open);
}

void ExhaustPipe::reset() { line_.reset(); }

void ExhaustPipe::run(const float* in, float* out, int n) {
    for (int k = 0; k < n; k++) {
        double gas, wall;
        line_.step(in[k], gas, wall);
        out[k] = float(gain_ * (gas + share_ * wall));
    }
}

std::vector<float> ExhaustPipe::response(double rate, const PipeSpec& spec) {
    ExhaustPipe pipe(rate, spec);
    std::vector<float> y;
    double share;
    ring(pipe.line_, rate, spec, share, &y);
    for (float& v : y) v = float(v * pipe.gain_);
    return y;
}

} // namespace gt4r::audio::engine_synth
