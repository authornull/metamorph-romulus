/* COMPLEX OSC: a West Coast complex oscillator (after the Buchla 259): a
 * sine modulation oscillator drives a sine carrier, which goes through a
 * wavefolder.
 * TIMBRE = FOLD: the folder's drive (sine fold, 1 .. 8 folds);
 * COLOR = FM INDEX: linear, through-zero FM from the modulator;
 * X = MOD RATIO: modulator / carrier, 1/4 .. 8 (exponential), with sticky
 *   integer and half ratios so a centred joystick rests on 1:1;
 * Y = AM: the modulator also varies the carrier's level (max(0, Y)).
 * AUX: the FM carrier before folding (the alternate signal for stereo). */
#include "synth/model.h"
#include "mathx.h"

static float ph_mod, ph_car, lp, lp_aux;

static void reset(void)
{
    ph_mod = 0.0f;
    ph_car = 0.25f;
    lp = lp_aux = 0.0f;
}

/* X (-1..1) to a ratio of 1/4 .. 8, pulled toward the nearest of
   1/4, 1/2, 1, 3/2, 2, 3, 4, 5, 6, 7, 8 within a small window. */
static float mod_ratio(float x)
{
    static const float snaps[11] = {0.25f, 0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f};
    x = clampf(x, -1.0f, 1.0f);
    float r = exp2f_fast(x < 0.0f ? 2.0f * x : 3.0f * x);   /* -1 -> 1/4, 0 -> 1, 1 -> 8 */
    for (int i = 0; i < 11; ++i) {
        float d = log2f_fast(r / snaps[i]);
        if (d > -0.06f && d < 0.06f) {                       /* within ~1/16 octave: snap smoothly */
            float k = d / 0.06f;
            return snaps[i] * exp2f_fast(0.06f * k * k * k);
        }
    }
    return r;
}

static void render(const model_frame *f, float *out, unsigned frames)
{
    float fold = 1.0f + 7.0f * clampf(f->timbre, 0.0f, 1.0f);
    float index = 4.0f * clampf(f->color, 0.0f, 1.0f) * clampf(f->color, 0.0f, 1.0f);
    float ratio = mod_ratio(f->x), am = clampf(f->y, 0.0f, 1.0f);
    float dc = f->freq_hz / f->sample_rate, dm = clampf(dc * ratio, 0.0f, 0.45f);
    /* Gentle low-pass after the folder: the folds' highest partials alias at
       high pitches; open for low notes. */
    float k = clampf(6.2831853f * 12000.0f / f->sample_rate, 0.0f, 1.0f);
    for (unsigned n = 0; n < frames; ++n) {
        float m = sin2pi(ph_mod);
        ph_mod += dm;
        if (ph_mod >= 1.0f) ph_mod -= 1.0f;
        float c = sin2pi(ph_car);
        ph_car += dc * (1.0f + index * m);                  /* through-zero: may run backwards */
        ph_car -= floorf_fast(ph_car);
        float level = 1.0f - am * (0.5f - 0.5f * m);
        float folded = sin2pi(0.25f * fold * c);             /* sine folder: odd harmonics bloom */
        lp += k * (folded * level - lp);
        lp_aux += k * (c * level - lp_aux);
        out[n] = 0.8f * lp;
        if (f->aux) f->aux[n] = 0.8f * lp_aux;
    }
}

const model_desc model_complex = {"COMPLEX OSC", reset, render, {"FOLD", "FM INDEX", "MOD RATIO", "AM"}, {0, 0, 0, 0}, 0, 0};
