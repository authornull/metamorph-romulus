/* ANALOG: virtual-analogue oscillator with polyBLEP band-limited steps.
 * TIMBRE = SHAPE: saw (0) -> square (0.5) -> narrow pulse (1);
 * COLOR = CUTOFF of a 2-pole state-variable low-pass (40 Hz .. ~20 kHz);
 * X = DETUNE: second oscillator, detune up to 0.5 semitone, level |X|;
 * Y = SUB: square one octave down, level max(0, Y).
 * polyBLEP: standard two-sample polynomial correction of the naive
 * discontinuities (Valimaki & Huovilainen). */
#include "synth/model.h"
#include "mathx.h"

static float ph1, ph2, ph3, phs, lp, bp, lp2, bp2;

static void reset(void)
{
    ph1 = 0.0f; ph2 = 0.37f; ph3 = 0.71f; phs = 0.0f; lp = bp = 0.0f;
}

static inline float blep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

/* Morph saw -> square -> pulse at phase p with increment dt. */
static inline float shape(float p, float dt, float morph)
{
    float saw = 2.0f * p - 1.0f - blep(p, dt);
    float width = morph <= 0.5f ? 0.5f : 0.5f - 0.9f * (morph - 0.5f);   /* 0.5 .. 0.05 */
    float q = p - width;
    if (q < 0.0f) q += 1.0f;
    float sq = (p < width ? 1.0f : -1.0f) + blep(p, dt) - blep(q, dt);
    float mix = morph <= 0.5f ? morph * 2.0f : 1.0f;
    return (1.0f - mix) * saw + mix * sq;
}

static void render(const model_frame *f, float *out, unsigned frames)
{
    float morph = clampf(f->timbre, 0.0f, 1.0f);
    float dt1 = f->freq_hz / f->sample_rate;
    float detune = f->x < 0 ? -f->x : f->x, sub = f->y > 0 ? f->y : 0.0f;
    float dt2 = dt1 * exp2f_fast(0.5f * detune / 12.0f), dt3 = dt1 * exp2f_fast(-0.5f * detune / 12.0f), dts = dt1 * 0.5f;
    float fc = 40.0f * exp2f_fast(9.0f * clampf(f->color, 0.0f, 1.0f));
    float g = 2.0f * sin2pi(clampf(fc / f->sample_rate, 0.0f, 0.16f) * 0.5f);   /* SVF coefficient */
    const float damp = 1.2f;                                                     /* moderate resonance */
    float gain = 0.45f / (1.0f + 0.6f * detune + 0.5f * sub);
    for (unsigned i = 0; i < frames; ++i) {
        /* Stereo: both sides have the main and sub oscillators; DETUNE adds
           one oscillator detuned up on the left and one down on the right
           (the mono sum is a three-oscillator stack, nothing cancels). */
        float s = shape(ph1, dt1, morph), s2 = s;
        if (detune > 0.0f) { s += detune * shape(ph2, dt2, morph); s2 += detune * shape(ph3, dt3, morph); }
        if (sub > 0.0f) {
            float o = sub * ((phs < 0.5f ? 1.0f : -1.0f) + blep(phs, dts) - blep(phs < 0.5f ? phs + 0.5f : phs - 0.5f, dts));
            s += o; s2 += o;
        }
        ph1 += dt1; if (ph1 >= 1.0f) ph1 -= 1.0f;
        ph2 += dt2; if (ph2 >= 1.0f) ph2 -= 1.0f;
        ph3 += dt3; if (ph3 >= 1.0f) ph3 -= 1.0f;
        phs += dts; if (phs >= 1.0f) phs -= 1.0f;
        /* Chamberlin state-variable filter, low-pass output. */
        lp += g * bp;
        float hp = s * gain - lp - damp * bp;
        bp += g * hp;
        out[i] = lp;
        if (f->aux) {
            lp2 += g * bp2;
            float hp2 = s2 * gain - lp2 - damp * bp2;
            bp2 += g * hp2;
            f->aux[i] = lp2;
        }
    }
}

const model_desc model_analog = {"ANALOG", reset, render, {"SHAPE", "CUTOFF", "DETUNE", "SUB"}, {0, 0, 0, 0}, 0, 0, 0, 1};
