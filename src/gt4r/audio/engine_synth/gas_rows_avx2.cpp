// The passes over the pipes for processors with AVX2 and FMA, called only where the processor has them. The two are turned on for this
// file's own functions alone, so the program still runs on a processor without them; nothing else may live here.
#include "gt4r/audio/engine_synth/gas_rows.h"

#if defined(__x86_64__) || defined(_M_X64)
#include <cmath>
#include <immintrin.h>
#define GAS_AVX2
#if defined(__clang__)
#pragma clang attribute push(__attribute__((target("avx2,fma"))), apply_to = function)
#elif defined(__GNUC__)
#pragma GCC push_options
#pragma GCC target("avx2,fma")
#endif
#include "gt4r/audio/engine_synth/gas_rows.inl"
#if defined(__clang__)
#pragma clang attribute pop
#elif defined(__GNUC__)
#pragma GCC pop_options
#endif

const gt4r::audio::engine_synth::RowWork* gt4r::audio::engine_synth::row_work_avx2() {
    static const RowWork w{"AVX2, 8 slices at a time", look, faces, move, shells};
    return &w;
}
#else
const gt4r::audio::engine_synth::RowWork* gt4r::audio::engine_synth::row_work_avx2() { return nullptr; }
#endif
