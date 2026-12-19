/* FOLD: wavefolder with phase distortion.
 * X = SINE/TRI: input blend, triangle (-1) .. sine (+1);
 * Y = WARP: phase distortion, moves the half-cycle point (0.05 .. 0.95);
 * TIMBRE = FOLD: input gain 1 .. 9, reduced at high pitch so the folded
 *   harmonics stay mostly below Nyquist;
 * COLOR = BIAS: DC offset into the folder (asymmetric folding, even
 *   harmonics). A sine folder y = sin(pi/2 * (g*x + bias)); DC blocked. */
#include "synth/model.h"
#include "mathx.h"

static float phase, dc_in, dc_out;

static void reset(void)
{
    phase = 0.0f; dc_in = dc_out = 0.0f;
}

static void render(const model_frame *f, float *out, unsigned frames)
{
    float inc = f->freq_hz / f->sample_rate;
    float blend = 0.5f * (clampf(f->x, -1.0f, 1.0f) + 1.0f);
    float knee = 0.5f - 0.45f * clampf(f->y, -1.0f, 1.0f);
    float max_gain = clampf(f->sample_rate / (10.0f * f->freq_hz), 1.0f, 9.0f);
    float gain = 1.0f + clampf(f->timbre, 0.0f, 1.0f) * (max_gain - 1.0f);
    float bias = (clampf(f->color, 0.0f, 1.0f) - 0.5f) * 1.2f;
    for (unsigned i = 0; i < frames; ++i) {
        float p = phase < knee ? 0.5f * phase / knee : 0.5f + 0.5f * (phase - knee) / (1.0f - knee);
        float tri = p < 0.5f ? (p < 0.25f ? 4.0f * p : 2.0f - 4.0f * p) : (p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f);
        float x = (1.0f - blend) * tri + blend * sin2pi(p);
        float y = sin2pi(0.25f * (gain * x + bias));          /* sin(pi/2 * u) */
        float d = y - dc_in + 0.9995f * dc_out;               /* DC blocker */
        dc_in = y;
        dc_out = d;
        out[i] = 0.5f * d;
        if (f->aux) f->aux[i] = 0.5f * x;               /* aux: the unfolded input */
        phase += inc;
        if (phase >= 1.0f) phase -= 1.0f;
    }
}

const model_desc model_fold = {"FOLD", reset, render, {"FOLD", "BIAS", "SINE/TRI", "WARP"}, {0, 0, 0, 0}};
