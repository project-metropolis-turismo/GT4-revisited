// The passes, written once; gas_rows_base.cpp and gas_rows_avx2.cpp each include this with their own simd.h.
#include "gt4r/audio/engine_synth/gas_rows.h"
#include "gt4r/audio/engine_synth/simd.h"

namespace {
using gt4r::audio::engine_synth::Row;
constexpr float kR = 287.0f;

float look(Row& x) {
    const V g = x.gamma, g1 = x.gamma - 1, half = 0.5f, least = 2000.0f;
    V top = 0.0f;
    for (int i = 0; i < x.count; i += V::N) {
        const V iv = load(x.inverse + i), m = load(x.flow + i), u = m * iv, p = vmax(g1 * fnma(half * m, u, load(x.energy + i)), least), c = vsqrt(g * p * iv);
        store(x.speed + i, u);
        store(x.pressure + i, p);
        store(x.sound + i, c);
        top = vmax(top, (vabs(u) + c) * load(x.per_length + i));
    }
    alignas(32) float each[V::N];
    store(each, top);
    float most = 0;
    for (float v : each) most = v > most ? v : most;
    return most;
}

// a slope that makes no new peak
inline V slope(V a, V b) {
    const V size = vmin(V(0.5f) * vabs(a + b), vmin(V(2.0f) * vabs(a), V(2.0f) * vabs(b)));
    return keep(above_zero(a * b), signed_as(size, a));
}

void faces(Row& x, float dt) {
    const V g = x.gamma, half = 0.5f, h = 0.5f * dt, ig = 1 / (x.gamma - 1), thin = 0.01f, least = 2000.0f, zero = 0.0f, one = 1.0f;
    const int n = x.count;
    for (int i = 1; i < n - 1; i += V::N) {
        const V d = load(x.density + i), u = load(x.speed + i), p = load(x.pressure + i);
        const V sd = slope(d - load(x.density + i - 1), load(x.density + i + 1) - d), su = slope(u - load(x.speed + i - 1), load(x.speed + i + 1) - u),
                        sp = slope(p - load(x.pressure + i - 1), load(x.pressure + i + 1) - p), l = h * load(x.per_length + i);
        store(x.half_d + i, half * sd);
        store(x.half_u + i, half * su);
        store(x.half_p + i, half * sp);
        store(x.next_d + i, fnma(l, fma(u, sd, d * su), d));
        store(x.next_u + i, fnma(l, fma(u, su, sp * load(x.inverse + i)), u));
        store(x.next_p + i, fnma(l, fma(u, sp, g * p * su), p));
    }
    // each face between two slices: the two waves that part them and the contact between (HLLC)
    for (int i = 2; i < n - 1; i += V::N) {
        const V dl = vmax(load(x.next_d + i - 1) + load(x.half_d + i - 1), thin), ul = load(x.next_u + i - 1) + load(x.half_u + i - 1),
                        pl = vmax(load(x.next_p + i - 1) + load(x.half_p + i - 1), least), dr = vmax(load(x.next_d + i) - load(x.half_d + i), thin),
                        ur = load(x.next_u + i) - load(x.half_u + i), pr = vmax(load(x.next_p + i) - load(x.half_p + i), least);
        const V cl = load(x.sound + i - 1), cr = load(x.sound + i), wl = vmin(ul - cl, ur - cr), wr = vmax(ul + cl, ur + cr);
        const V ml = dl * (wl - ul), mr = dr * (wr - ur), middle = (pr - pl + ul * ml - ur * mr) / (ml - mr);
        const M left = above_zero(middle);
        const V d = pick(left, dl, dr), u = pick(left, ul, ur), p = pick(left, pl, pr), mk = pick(left, ml, mr), w = pick(left, wl, wr);
        const V by = pick(left, vmin(wl, zero), vmax(wr, zero)), du = d * u, e = fma(p, ig, half * du * u), past = middle - u;
        const V share = one / (w - middle), star = mk * share, energy = fma(share, fma(e, w - u, past * p), star * past * middle);
        store(x.face_m + i, fma(by, star - d, du));
        store(x.face_i + i, fma(by, fma(star, middle, zero - du), fma(du, u, p)));
        store(x.face_e + i, fma(u, e + p, by * (energy - e)));
    }
}

void move(Row& x, float dt) {
    const V t = dt, gr = (x.gamma - 1) / kR, half = 0.5f, one = 1.0f, thin = 0.02f, still = 15.0f;
    for (int i = 1; i < x.count - 1; i += V::N) {
        const V k = t * load(x.per_volume + i), a = load(x.area + i), b = load(x.area + i + 1);
        const V d = vmax(fnma(k, load(x.face_m + i + 1) * b - load(x.face_m + i) * a, load(x.density + i)), thin);
        const V m = fnma(k, load(x.face_i + i + 1) * b - load(x.face_i + i) * a - load(x.pressure + i) * (b - a), load(x.flow + i));
        const V e = fnma(k, load(x.face_e + i + 1) * b - load(x.face_e + i) * a, load(x.energy + i));
        const V iv = one / d, u = m * iv, su = vabs(u), temperature = gr * fnma(half * m, u, e) * iv;
        const V held = vmin(t * fma(load(x.rub + i), su, load(x.narrow + i) * iv), half); // (little: 1 / (1 + held) without a division)
        store(x.density + i, d);
        store(x.inverse + i, iv);
        store(x.flow + i, m * fma(held, held - one, one));
        store(x.energy + i, fnma(load(x.heat + i) * d * (su + still) * (temperature - load(x.wall + i)), t, e));
    }
}

// A perforated wall: gas goes in and out of the shell round it through packing that resists it.
void shells(Row& x, int from, int to, float dt) {
    const V t = dt, g = x.gamma, g1 = x.gamma - 1, half = 0.5f, twelfth = 1 / 12.f, one = 1.0f, heats = kR / (x.gamma - 1), cools = dt * 60 < 1 ? dt * 60 : 1.0f;
    for (int i = from; i < to; i += V::N) {
        const V d = load(x.density + i), m = load(x.flow + i), e = load(x.energy + i), sd = load(x.shell_d + i), se = load(x.shell_e + i);
        const V inside = g1 * fnma(half * m, m * load(x.inverse + i), e), outside = g1 * se, over = inside - outside, high = vmax(inside, outside);
        // both sides settle towards each other as exp(-by); its mean over the step is 1 / (1 + by / 2 + by^2 / 12)
        const V ready = t * load(x.seep + i), beside = load(x.beside + i), by = ready * g * high * (one + beside);
        const V part = ready * over / fma(by, fma(by, twelfth, half), one), mass = part * pick(above_zero(over), d, sd), heat = part * high * g / g1;
        const V left = d - mass, held = fma(mass, beside, sd), warm = fma(heat, beside, se);
        store(x.density + i, left);
        store(x.inverse + i, one / left);
        store(x.energy + i, e - heat);
        store(x.shell_d + i, held);
        store(x.shell_e + i, fma(cools, fma(held * heats, load(x.wall + i), V(0.0f) - warm), warm));
    }
}
} // namespace
