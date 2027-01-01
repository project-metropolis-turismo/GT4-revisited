#include "gt4r/audio/engine_synth/gas_rows.inl"

#include <algorithm>
#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace gt4r::audio::engine_synth {

void Row::clear() {
   // every slice still, thin and at one atmosphere: the empty ones stay so, since nothing leaves them
    for (float* p : {flow, energy, speed, pressure, half_d, half_u, half_p, next_d, next_u, next_p, face_m, face_i, face_e, area, per_volume, per_length, rub, narrow, heat, wall, seep, beside, shell_d, shell_e})
        std::fill(p, p + kMost + kSpare, 0.0f);
    std::fill(density, density + kMost + kSpare, 1.0f);
    std::fill(inverse, inverse + kMost + kSpare, 1.0f);
    std::fill(energy, energy + kMost + kSpare, 101325.0f / (gamma - 1));
    std::fill(pressure, pressure + kMost + kSpare, 101325.0f);
    std::fill(next_d, next_d + kMost + kSpare, 1.0f);
    std::fill(next_p, next_p + kMost + kSpare, 101325.0f);
    count = 0;
}

const RowWork& row_work_base() {
#if defined(GAS_SSE2)
    static const RowWork w{"SSE2, 4 slices at a time", look, faces, move, shells};
#elif defined(GAS_NEON)
    static const RowWork w{"NEON, 4 slices at a time", look, faces, move, shells};
#else
    static const RowWork w{"one slice at a time", look, faces, move, shells};
#endif
    return w;
}

static bool has_avx2() {
#if defined(_MSC_VER) && defined(_M_X64)
    int r[4];
    __cpuid(r, 1);
    const bool os = (r[2] & (1 << 27)) && (r[2] & (1 << 28)) && (r[2] & (1 << 12)) && (_xgetbv(0) & 6) == 6; // (Windows keeps the wide registers; FMA)
    __cpuidex(r, 7, 0);
    return os && (r[1] & (1 << 5));
#elif defined(__x86_64__)
    return __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma");
#else
    return false;
#endif
}

const RowWork& best_row_work() {
    const RowWork* wide = row_work_avx2();
    return wide && has_avx2() ? *wide : row_work_base();
}

} // namespace gt4r::audio::engine_synth
