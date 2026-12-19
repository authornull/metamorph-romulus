/* STRING: Karplus-Strong plucked/bowed string.
 * Excitation (separate from output amplitude, which LEVEL/VCA routes shape):
 *   a gate rising edge plucks: one period of filtered noise is added to the
 *   delay line; X = PLUCK sets the noise colour (dark .. bright).
 *   Y = BOW: continuous noise excitation, level max(0, Y), so the string can
 *   sustain without gates.
 * TIMBRE = BRIGHTNESS of the loop low-pass; COLOR = DECAY (T60 0.1 .. 13 s).
 * Delay: 4096 samples (lowest pitch ~33 Hz at 134 kHz), linear interpolation. */
#include "synth/model.h"
#include "mathx.h"

#define LINE 4096u
static float line[LINE];
static unsigned w;
static float loop_lp, pluck_lp;
static uint32_t rng = 0x1234567u;
static int pluck_left;
static float pluck_color;

static float noise(void)
{
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return (float)(rng >> 8) * (2.0f / 16777216.0f) - 1.0f;
}

static void reset(void)
{
    for (unsigned i = 0; i < LINE; ++i) line[i] = 0.0f;
    w = 0; loop_lp = pluck_lp = 0.0f; pluck_left = 0;
}

static void render(const model_frame *f, float *out, unsigned frames)
{
    float freq = clampf(f->freq_hz, 34.0f, 0.2f * f->sample_rate);
    float delay = f->sample_rate / freq - 0.5f;          /* loop filter adds ~half a sample */
    float bright = 0.08f + 0.92f * clampf(f->timbre, 0.0f, 1.0f);
    float t60 = 0.1f * exp2f_fast(7.0f * clampf(f->color, 0.0f, 1.0f));
    float g = exp2f_fast(-9.966f / (t60 * freq));        /* 10^(-3 / (t60 f)) per round trip */
    float bow = f->y > 0.0f ? 0.02f * f->y : 0.0f;
    if (f->gate_rising) {
        pluck_left = (int)delay;
        pluck_color = 0.05f + 0.95f * 0.5f * (clampf(f->x, -1.0f, 1.0f) + 1.0f);
    }
    for (unsigned i = 0; i < frames; ++i) {
        float rd = (float)w - delay;
        while (rd < 0.0f) rd += (float)LINE;
        unsigned r0 = (unsigned)rd;
        float frac = rd - (float)r0, a = line[r0 & (LINE - 1)], b = line[(r0 + 1) & (LINE - 1)];
        float y = a + frac * (b - a);
        loop_lp += bright * (y - loop_lp);
        float in = bow * noise();
        if (pluck_left > 0) {
            pluck_lp += pluck_color * (noise() - pluck_lp);
            in += 0.8f * pluck_lp;
            --pluck_left;
        }
        line[w] = g * loop_lp + in;
        w = (w + 1u) & (LINE - 1u);
        out[i] = 0.7f * y;
        if (f->aux) {                                   /* aux: a second pickup, 0.37 of the string */
            float rd2 = (float)w - 0.37f * delay;
            while (rd2 < 0.0f) rd2 += (float)LINE;
            unsigned q0 = (unsigned)rd2;
            float q = rd2 - (float)q0, c0 = line[q0 & (LINE - 1)], c1 = line[(q0 + 1) & (LINE - 1)];
            f->aux[i] = 0.7f * (c0 + q * (c1 - c0));
        }
    }
}

const model_desc model_string = {"STRING", reset, render, {"BRIGHTNESS", "DECAY", "PLUCK", "BOW"}, {0, 0, 0, 0}};
