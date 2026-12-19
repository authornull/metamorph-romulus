/* VECTOR: four factory waves at the cardinal points (A west, B north,
 * C east, D south). The joystick square is rotated 45 degrees onto the
 * sources and interpolated bilinearly with clamping: an edge midpoint is a
 * pure source, a corner an even mix of its two neighbours, the centre an
 * equal mix of all four.
 * TIMBRE (applied by the engine) scans each source's wave family from dark
 * to bright; the model receives the two neighbouring members and a blend.
 * COLOR is a one-pole low-pass, about 150 Hz (0%) to fully open (100%).
 * Each wave has its own phase and tuning (WAVE A-D COARSE / FINE, as on the
 * original Victor; frame->ratio); untuned, all four stay in step. */
#include "synth/model.h"
#include "waves.h"
#include "mathx.h"

static float phase[4], lp, lp2;

static void reset(void)
{
    for (int n = 0; n < 4; ++n) phase[n] = 0.0f;
    lp = 0.0f;
}

void vector_weights(float x, float y, float w[4])
{
    float u = clampf(0.5f * (1.0f + x + y), 0.0f, 1.0f);   /* towards B/C */
    float v = clampf(0.5f * (1.0f + y - x), 0.0f, 1.0f);   /* towards A/B */
    w[0] = (1.0f - u) * v;          /* A */
    w[1] = u * v;                   /* B */
    w[2] = u * (1.0f - v);          /* C */
    w[3] = (1.0f - u) * (1.0f - v); /* D */
}

static void render(const model_frame *f, float *out, unsigned frames)
{
    float w[4];
    vector_weights(f->x, f->y, w);
    /* Stereo: the right side has the same X/Y mix (so the joystick works
       fully in mono) and scans the family half a member ahead of the left:
       a timbral spread that glides as smoothly as the left (the engine gives
       the member after table_hi as table_next). */
    const float *ta[4], *tb[4];
    float ga[4], gb[4];
    for (int s = 0; s < 4; ++s) {
        ta[s] = f->table_lo[s];
        tb[s] = f->table_hi[s];
        ga[s] = w[s] * (1.0f - f->blend[s]);
        gb[s] = w[s] * f->blend[s];
    }
    float inc[4];
    for (int n = 0; n < 4; ++n)                              /* ratio 0: a caller without tuning */
        inc[n] = f->freq_hz * (f->ratio[n] > 0.0f ? f->ratio[n] : 1.0f) / f->sample_rate;
    /* Tone: cutoff 150 Hz * 2^(7.1 * color) up to ~20 kHz; one-pole coefficient. */
    float fc = 150.0f * exp2f_fast(7.1f * clampf(f->color, 0.0f, 1.0f));
    float a = clampf(6.2831853f * fc / f->sample_rate, 0.0f, 1.0f);
    for (unsigned i = 0; i < frames; ++i) {
        unsigned kk[4];
        float ff[4], s = 0.0f;
        for (int n = 0; n < 4; ++n) {                       /* each wave at its own phase */
            float pos = phase[n] * WAVE_LEN;
            unsigned k = (unsigned)pos;
            if (k >= WAVE_LEN) k = WAVE_LEN - 1;
            float frac = pos - (float)k;
            kk[n] = k; ff[n] = frac;
            if (ga[n] != 0.0f) s += ga[n] * (ta[n][k] + frac * (ta[n][k + 1] - ta[n][k]));
            if (gb[n] != 0.0f) s += gb[n] * (tb[n][k] + frac * (tb[n][k + 1] - tb[n][k]));
            phase[n] += inc[n];
            if (phase[n] >= 1.0f) phase[n] -= 1.0f;
        }
        lp += a * (s - lp);
        out[i] = lp;
        if (f->aux) {
            float s2 = 0.0f;
            for (int n = 0; n < 4; ++n) {
                if (w[n] == 0.0f) continue;
                unsigned k = kk[n];
                float frac = ff[n];
                float bl = f->blend[n] + 0.5f;                  /* half a member ahead */
                const float *p0 = ta[n], *p1 = tb[n];
                if (bl >= 1.0f) { bl -= 1.0f; p0 = tb[n]; p1 = f->table_next[n] ? f->table_next[n] : tb[n]; }
                float v0 = p0[k] + frac * (p0[k + 1] - p0[k]), v1 = p1[k] + frac * (p1[k + 1] - p1[k]);
                s2 += w[n] * (v0 + bl * (v1 - v0));
            }
            lp2 += a * (s2 - lp2);
            f->aux[i] = lp2;
        }
    }
}

const model_desc model_vector = {"VECTOR", reset, render, {"SCAN", "TONE", "VECTOR X", "VECTOR Y"},
                                  {"WAVE A", "WAVE B", "WAVE C", "WAVE D"}};
