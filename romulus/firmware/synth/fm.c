/* FM: two-operator phase modulation with modulator feedback.
 * TIMBRE = INDEX (0 .. 6 rad, limited at high pitch to curb aliasing);
 * COLOR = RATIO, modulator:carrier in musical steps
 *   0.5, 1, 1.5, 2, 3, 4, 5, 6, 7, 8;
 * X = FEEDBACK on the modulator, max(0, X);
 * Y = WAVE: carrier blend from sine (Y <= 0) to the CARRIER wave (WAVE A,
 *   a generated wave, basic_waves.h) at Y = 1, read at the modulated phase. */
#include "synth/model.h"
#include "synth/basic_waves.h"
#include "mathx.h"

static float pc, pm, fb_prev;
static const float ratios[10] = {0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f};

static void reset(void)
{
    pc = pm = fb_prev = 0.0f;
}

static inline float lookup(const float *t, float p)
{
    p -= floorf_fast(p);
    float pos = p * WAVE_LEN;
    unsigned k = (unsigned)pos;
    if (k >= WAVE_LEN) k = WAVE_LEN - 1;
    return t[k] + (pos - (float)k) * (t[k + 1] - t[k]);
}

static void render(const model_frame *f, float *out, unsigned frames)
{
    float ratio = ratios[(int)(clampf(f->color, 0.0f, 1.0f) * 9.0f + 0.5f)];
    float inc_c = f->freq_hz / f->sample_rate, inc_m = inc_c * ratio;
    /* Carson's rule: bandwidth ~ 2 (index + 1) fm; keep it below 0.45 fs. */
    float max_index = clampf(0.45f * f->sample_rate / (2.0f * f->freq_hz * ratio) - 1.0f, 0.0f, 6.0f);
    float index = clampf(f->timbre, 0.0f, 1.0f) * 6.0f;
    if (index > max_index) index = max_index;
    float fb = 0.6f * (f->x > 0.0f ? f->x : 0.0f);
    float wave = f->y > 0.0f ? f->y : 0.0f;
    const float *carrier = f->seq_count > 0 ? f->seq[0] : 0;
    if (!carrier) wave = 0.0f;
    for (unsigned i = 0; i < frames; ++i) {
        float m = sin2pi(pm + fb * fb_prev);
        fb_prev = 0.5f * (fb_prev + m);                 /* averaged feedback, steadier */
        float p = pc + index * m * 0.15915494f;         /* radians -> cycles */
        float s = sin2pi(p);
        if (wave > 0.0f) s = (1.0f - wave) * s + wave * 2.0f * lookup(carrier, p);
        out[i] = 0.5f * s;
        if (f->aux) f->aux[i] = 0.5f * m;               /* aux: the modulator */
        pc += inc_c; if (pc >= 1.0f) pc -= 1.0f;
        pm += inc_m; if (pm >= 1.0f) pm -= floorf_fast(pm);
    }
}

const model_desc model_fm = {"FM", reset, render, {"INDEX", "RATIO", "FEEDBACK", "WAVE"},
                              {"CARRIER", 0, 0, 0}, basic_wave_names, BASIC_WAVES, 0, 0};
