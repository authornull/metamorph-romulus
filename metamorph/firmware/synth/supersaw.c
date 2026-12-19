/* SUPERSAW: seven detuned saws (JP-8000 style) with stereo spread and a sub.
 * TIMBRE = DETUNE: unison .. wide, on the JP-8000's curve (Adam Szabo's
 *   analysis: per-voice offsets and a non-linear amount);
 * COLOR = MIX: centre saw alone .. side saws dominant (the same analysis);
 * X = SPREAD: |X| pans the six detuned voices across left / right
 *   (alternating sides); (L + R) / 2 is the full stack at any spread;
 * Y = SUB: saw one octave down, level max(0, Y).
 * Saws are polyBLEP band-limited and start at random phases (as the
 * original's free-running oscillators). AUX is the right channel. */
#include "synth/model.h"
#include "mathx.h"

#define VOICES 7
static const float offsets[VOICES] = {-0.11002313f, -0.06288439f, -0.01952356f, 0.0f, 0.01991221f, 0.06216538f, 0.10745242f};
static const float side_pan[VOICES] = {-1.0f, 0.66f, -0.33f, 0.0f, 0.33f, -0.66f, 1.0f};
static float ph[VOICES], ph_sub, hp_l, hp_r;
static uint32_t rng = 0x5eed1234u;

static float rand01(void)
{
    rng = rng * 1664525u + 1013904223u;
    return (float)(rng >> 8) * (1.0f / 16777216.0f);
}

static void reset(void)
{
    for (int i = 0; i < VOICES; ++i) ph[i] = rand01();
    ph_sub = 0.0f;
    hp_l = hp_r = 0.0f;
}

static inline float blep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

static inline float saw(float p, float dt) { return 2.0f * p - 1.0f - blep(p, dt); }

static void render(const model_frame *f, float *out, unsigned frames)
{
    float d = clampf(f->timbre, 0.0f, 1.0f), m = clampf(f->color, 0.0f, 1.0f);
    /* Detune amount: Szabo's 11th-order fit of the JP-8000 knob (once per block). */
    static const float c[12] = {10028.7312891634f, -50818.8652045924f, 111363.4808729368f, -138150.6761080548f,
                                106649.6679158292f, -53046.9642751875f, 17019.9518580080f, -3425.0836591318f,
                                404.2703938388f, -24.1878824391f, 0.6717417634f, 0.0030115596f};
    float amount = 0.0f;
    for (int i = 0; i < 12; ++i) amount = amount * d + c[i];
    amount = clampf(amount, 0.0f, 1.0f);
    float centre = -0.55366f * m + 0.99785f, side = -0.73764f * m * m + 1.2841f * m + 0.044372f;
    float spread = clampf(f->x < 0.0f ? -f->x : f->x, 0.0f, 1.0f), sub = clampf(f->y, 0.0f, 1.0f);
    float base = f->freq_hz / f->sample_rate, dt[VOICES], gl[VOICES], gr[VOICES];
    for (int i = 0; i < VOICES; ++i) {
        dt[i] = clampf(base * (1.0f + amount * offsets[i]), 0.0f, 0.45f);
        float g = (i == 3 ? centre : side) * 0.28f, pan = side_pan[i] * spread;
        gl[i] = g * (1.0f - pan);                          /* (gl + gr) / 2 = g at any pan */
        gr[i] = g * (1.0f + pan);
    }
    float dts = base * 0.5f, gsub = sub * 0.35f;
    /* One-pole high-pass at the fundamental, as the original (thins the
       detuned beating's low end). */
    float hk = clampf(6.2831853f * f->freq_hz / f->sample_rate, 0.0f, 0.5f);
    for (unsigned n = 0; n < frames; ++n) {
        float l = 0.0f, r = 0.0f;
        for (int i = 0; i < VOICES; ++i) {
            float s = saw(ph[i], dt[i]);
            l += gl[i] * s;
            r += gr[i] * s;
            ph[i] += dt[i];
            if (ph[i] >= 1.0f) ph[i] -= 1.0f;
        }
        if (gsub > 0.0f) { float s = gsub * saw(ph_sub, dts); l += s; r += s; }
        ph_sub += dts;
        if (ph_sub >= 1.0f) ph_sub -= 1.0f;
        hp_l += hk * (l - hp_l);
        hp_r += hk * (r - hp_r);
        out[n] = clampf(l - hp_l, -1.0f, 1.0f);
        if (f->aux) f->aux[n] = clampf(r - hp_r, -1.0f, 1.0f);
    }
}

const model_desc model_supersaw = {"SUPERSAW", reset, render, {"DETUNE", "MIX", "SPREAD", "SUB"}, {0, 0, 0, 0}, 0, 0};
