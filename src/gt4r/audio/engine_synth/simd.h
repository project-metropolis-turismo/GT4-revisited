// Several floats at a time, the same code for every processor: AVX2 (8), SSE2 or NEON (4), or one by one.
// Each source file that includes this gets the widest its own compiler flags allow, in a namespace of its own.
#pragma once
#include <cmath>
#if defined(GAS_AVX2)
#include <immintrin.h>
#elif defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#define GAS_SSE2
#elif defined(__ARM_NEON) && defined(__aarch64__)
#include <arm_neon.h>
#define GAS_NEON
#endif

namespace {
#if defined(GAS_AVX2)
struct V { __m256 v; static constexpr int N = 8; V(__m256 x) : v(x) {} V(float x) : v(_mm256_set1_ps(x)) {} };
using M = V;
inline V load(const float* p) { return _mm256_loadu_ps(p); }
inline void store(float* p, V a) { _mm256_storeu_ps(p, a.v); }
inline V operator+(V a, V b) { return _mm256_add_ps(a.v, b.v); }
inline V operator-(V a, V b) { return _mm256_sub_ps(a.v, b.v); }
inline V operator*(V a, V b) { return _mm256_mul_ps(a.v, b.v); }
inline V operator/(V a, V b) { return _mm256_div_ps(a.v, b.v); }
inline V fma(V a, V b, V c) { return _mm256_fmadd_ps(a.v, b.v, c.v); }   // a b + c
inline V fnma(V a, V b, V c) { return _mm256_fnmadd_ps(a.v, b.v, c.v); } // c - a b
inline V vmin(V a, V b) { return _mm256_min_ps(a.v, b.v); }
inline V vmax(V a, V b) { return _mm256_max_ps(a.v, b.v); }
inline V vsqrt(V a) { return _mm256_sqrt_ps(a.v); }
inline V vabs(V a) { return _mm256_andnot_ps(_mm256_set1_ps(-0.0f), a.v); }
inline V signed_as(V size, V a) { return _mm256_or_ps(size.v, _mm256_and_ps(_mm256_set1_ps(-0.0f), a.v)); }
inline M above_zero(V a) { return _mm256_cmp_ps(a.v, _mm256_setzero_ps(), _CMP_GT_OQ); }
inline V pick(M m, V a, V b) { return _mm256_blendv_ps(b.v, a.v, m.v); }
inline V keep(M m, V a) { return _mm256_and_ps(m.v, a.v); }
#elif defined(GAS_SSE2)
struct V { __m128 v; static constexpr int N = 4; V(__m128 x) : v(x) {} V(float x) : v(_mm_set1_ps(x)) {} };
using M = V;
inline V load(const float* p) { return _mm_loadu_ps(p); }
inline void store(float* p, V a) { _mm_storeu_ps(p, a.v); }
inline V operator+(V a, V b) { return _mm_add_ps(a.v, b.v); }
inline V operator-(V a, V b) { return _mm_sub_ps(a.v, b.v); }
inline V operator*(V a, V b) { return _mm_mul_ps(a.v, b.v); }
inline V operator/(V a, V b) { return _mm_div_ps(a.v, b.v); }
inline V fma(V a, V b, V c) { return a * b + c; }
inline V fnma(V a, V b, V c) { return c - a * b; }
inline V vmin(V a, V b) { return _mm_min_ps(a.v, b.v); }
inline V vmax(V a, V b) { return _mm_max_ps(a.v, b.v); }
inline V vsqrt(V a) { return _mm_sqrt_ps(a.v); }
inline V vabs(V a) { return _mm_andnot_ps(_mm_set1_ps(-0.0f), a.v); }
inline V signed_as(V size, V a) { return _mm_or_ps(size.v, _mm_and_ps(_mm_set1_ps(-0.0f), a.v)); }
inline M above_zero(V a) { return _mm_cmpgt_ps(a.v, _mm_setzero_ps()); }
inline V pick(M m, V a, V b) { return _mm_or_ps(_mm_and_ps(m.v, a.v), _mm_andnot_ps(m.v, b.v)); }
inline V keep(M m, V a) { return _mm_and_ps(m.v, a.v); }
#elif defined(GAS_NEON)
struct V { float32x4_t v; static constexpr int N = 4; V(float32x4_t x) : v(x) {} V(float x) : v(vdupq_n_f32(x)) {} };
struct M { uint32x4_t v; M(uint32x4_t x) : v(x) {} };
inline V load(const float* p) { return vld1q_f32(p); }
inline void store(float* p, V a) { vst1q_f32(p, a.v); }
inline V operator+(V a, V b) { return vaddq_f32(a.v, b.v); }
inline V operator-(V a, V b) { return vsubq_f32(a.v, b.v); }
inline V operator*(V a, V b) { return vmulq_f32(a.v, b.v); }
inline V operator/(V a, V b) { return vdivq_f32(a.v, b.v); }
inline V fma(V a, V b, V c) { return vfmaq_f32(c.v, a.v, b.v); }
inline V fnma(V a, V b, V c) { return vfmsq_f32(c.v, a.v, b.v); }
inline V vmin(V a, V b) { return vminq_f32(a.v, b.v); }
inline V vmax(V a, V b) { return vmaxq_f32(a.v, b.v); }
inline V vsqrt(V a) { return vsqrtq_f32(a.v); }
inline V vabs(V a) { return vabsq_f32(a.v); }
inline V signed_as(V size, V a) { return vbslq_f32(vdupq_n_u32(0x80000000u), a.v, size.v); }
inline M above_zero(V a) { return vcgtq_f32(a.v, vdupq_n_f32(0)); }
inline V pick(M m, V a, V b) { return vbslq_f32(m.v, a.v, b.v); }
inline V keep(M m, V a) { return vreinterpretq_f32_u32(vandq_u32(m.v, vreinterpretq_u32_f32(a.v))); }
#else
struct V { float v; static constexpr int N = 1; V(float x) : v(x) {} };
struct M { bool v; };
inline V load(const float* p) { return *p; }
inline void store(float* p, V a) { *p = a.v; }
inline V operator+(V a, V b) { return a.v + b.v; }
inline V operator-(V a, V b) { return a.v - b.v; }
inline V operator*(V a, V b) { return a.v * b.v; }
inline V operator/(V a, V b) { return a.v / b.v; }
inline V fma(V a, V b, V c) { return a.v * b.v + c.v; }
inline V fnma(V a, V b, V c) { return c.v - a.v * b.v; }
inline V vmin(V a, V b) { return a.v < b.v ? a.v : b.v; }
inline V vmax(V a, V b) { return a.v > b.v ? a.v : b.v; }
inline V vsqrt(V a) { return std::sqrt(a.v); }
inline V vabs(V a) { return std::fabs(a.v); }
inline V signed_as(V size, V a) { return std::copysign(size.v, a.v); }
inline M above_zero(V a) { return {a.v > 0}; }
inline V pick(M m, V a, V b) { return m.v ? a : b; }
inline V keep(M m, V a) { return m.v ? a : V(0.0f); }
#endif
} // namespace
