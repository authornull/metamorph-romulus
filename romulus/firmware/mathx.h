/* Small, dependency-free math helpers (no libm). Accuracy noted per function. */
#ifndef MACRO_MATHX_H
#define MACRO_MATHX_H
#include <stdint.h>

static inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
static inline float fabsf_fast(float x) { return x < 0.0f ? -x : x; }

static inline float roundf_fast(float x) { return (float)(int32_t)(x + (x >= 0.0f ? 0.5f : -0.5f)); }

static inline float floorf_fast(float x)
{
    int32_t i = (int32_t)x;
    return (float)(x < (float)i ? i - 1 : i);
}

/* 2^x, relative error < 2e-5 for |x| < 126. */
static inline float exp2f_fast(float x)
{
    if (x < -126.0f) return 0.0f;
    if (x > 126.0f) x = 126.0f;
    float fi = floorf_fast(x), f = x - fi;
    float p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * (0.0096181f + f * 0.0013334f))));
    union { float f; uint32_t u; } v = {p};
    v.u += (uint32_t)((int32_t)fi << 23);
    return v.f;
}

/* log2(x) for x > 0, absolute error < 1e-4. */
static inline float log2f_fast(float x)
{
    union { float f; uint32_t u; } v = {x};
    float e = (float)(int32_t)((v.u >> 23) & 0xffu) - 127.0f;
    v.u = (v.u & 0x007fffffu) | 0x3f800000u;           /* mantissa in [1, 2) */
    float m = v.f, t = (m - 1.0f) / (m + 1.0f), t2 = t * t;
    return e + 2.8853901f * t * (1.0f + t2 * (0.3333333f + t2 * (0.2f + t2 * 0.1428571f)));
}

/* sin(2*pi*p) for any p, absolute error < 2e-4. */
/* Square root: the FPU instruction on the module (no libm, no errno call). */
static inline float sqrtf_fast(float x)
{
#if defined(__arm__)
    float r;
    __asm__("vsqrt.f32 %0, %1" : "=t"(r) : "t"(x));
    return r;
#else
    return __builtin_sqrtf(x);
#endif
}

static inline float sin2pi(float p)
{
    p -= floorf_fast(p);
    float x = (p < 0.5f ? p : p - 1.0f) * 6.2831853f;  /* [-pi, pi) */
    if (x > 1.5707963f) x = 3.1415927f - x;
    if (x < -1.5707963f) x = -3.1415927f - x;
    float x2 = x * x;
    /* Constants as reciprocals: a divide costs ~14 cycles on the M7, and
       this runs several times per sample (FM, CHOIR, LFOs, chorus). */
    return x * (1.0f - x2 * (1.0f / 6.0f) * (1.0f - x2 * (1.0f / 20.0f) * (1.0f - x2 * (1.0f / 42.0f))));
}

#endif
