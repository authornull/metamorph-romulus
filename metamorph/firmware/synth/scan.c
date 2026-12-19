/* SCAN: wavetable scanning across the sequence of families A, B, C, D (each
 * family's members dark to bright). TIMBRE = position, crossfading between
 * neighbouring tables; COLOR = tone (one-pole low-pass); X = SPREAD: two
 * extra voices detuned up to +-0.3 semitone, mixed in with |X|; Y = SUB: an
 * octave-down copy of the scanned wave, level max(0, Y). Tables are the
 * engine's band-limited copies. */
#include "synth/model.h"
#include "waves.h"
#include "mathx.h"

static float phase[4], lp, lp2;

static void reset(void)
{
    for (int i = 0; i < 4; ++i) phase[i] = 0.25f * (float)i;
    lp = 0.0f;
}

static inline float lookup(const float *t, float p)
{
    float pos = p * WAVE_LEN;
    unsigned k = (unsigned)pos;
    if (k >= WAVE_LEN) k = WAVE_LEN - 1;
    return t[k] + (pos - (float)k) * (t[k + 1] - t[k]);
}

static void render(const model_frame *f, float *out, unsigned frames)
{
    int n = f->seq_count > 0 ? f->seq_count : 1;
    float pos = clampf(f->timbre, 0.0f, 1.0f) * (float)(n - 1);
    int i0 = (int)pos;
    if (i0 >= n - 1) i0 = n > 1 ? n - 2 : 0;
    const float *ta = f->seq[i0], *tb = f->seq[n > 1 ? i0 + 1 : 0];
    float b = n > 1 ? pos - (float)i0 : 0.0f;
    float spread = f->x < 0 ? -f->x : f->x, sub = f->y > 0 ? f->y : 0.0f;
    float detune = exp2f_fast(0.3f * spread / 12.0f);
    float inc[4] = {f->freq_hz / f->sample_rate, 0, 0, 0};
    inc[1] = inc[0] * detune;
    inc[2] = inc[0] / detune;
    inc[3] = inc[0] * 0.5f;
    float gain = 1.0f / (1.0f + 0.7f * spread + 0.5f * sub);
    float fc = 150.0f * exp2f_fast(7.1f * clampf(f->color, 0.0f, 1.0f));
    float a = clampf(6.2831853f * fc / f->sample_rate, 0.0f, 1.0f);
    for (unsigned i = 0; i < frames; ++i) {
        float s = 0.0f, s2 = 0.0f;
        for (int v = 0; v < 4; ++v) {
            float level = v == 0 ? 1.0f : (v < 3 ? 0.35f * spread : sub);
            if (level > 0.0f) {
                float vv = level * ((1.0f - b) * lookup(ta, phase[v]) + b * lookup(tb, phase[v]));
                /* main: centre, sub and the upper voice; aux: centre, sub and
                   the lower voice; the detuned pair spreads across X/MIX. */
                if (v != 2) s += vv;
                if (v != 1) s2 += vv;
            }
            phase[v] += inc[v];
            if (phase[v] >= 1.0f) phase[v] -= 1.0f;
        }
        lp += a * (s * gain - lp);
        out[i] = lp;
        lp2 += a * (s2 * gain - lp2);
        if (f->aux) f->aux[i] = lp2;
    }
}

const model_desc model_scan = {"SCAN", reset, render, {"POSITION", "TONE", "SPREAD", "SUB"},
                                {"SEQ 1", "SEQ 2", "SEQ 3", "SEQ 4"}};
