/* TWIN GUIDE: two digital waveguide strings struck by bursts of noise and
 * wave, with feedback that runs from degenerative (short, clanky, inverted)
 * to regenerative (endless, self-oscillating), a friction bow and
 * cross-coupling between the two strings. Background: Karplus-Strong and
 * Jaffe & Smith's extensions; J. O. Smith's bowed-string waveguide (the
 * string split at the bow into a neck and a bridge segment, joined by a
 * friction junction, as in STK's Bowed); coupled strings.
 *
 *   Gate rising edge: strike the next guide (they alternate). A guide takes
 *     the current pitch when struck and keeps it; pitch changes move only the
 *     most recently struck guide, so overlapping notes ring on as a duo.
 *   TIMBRE = GENERATION: 0 = inverted, very short; 0.5 = natural ring;
 *     1 = regenerative, grows into self-oscillation (soft-clipped).
 *   COLOR = MUTATE: the strike burst from noise (0) to wave (1); the wave
 *     burst spans more periods as MUTATE rises, moving the pitch and timbre.
 *   X = TYPE: which wave strikes: scans every member of WAVE A-D.
 *   Y = BOW (down) / COUPLE (up): bowing at 1/8 of the string (bow speed and
 *     pressure from the amount), or each guide's output fed into the other.
 * Lo-fi by design, like a small fixed-point DSP (the reference module is
 * reported to run ~44 kHz / 16-bit with pitch set by buffer length): the
 * strings run at ~44.8 kHz (every 3rd sample at 134 kHz, held between),
 * store 16-bit samples truncated downwards (decays end in crackly limit
 * cycles), use whole-sample lengths (coarse, jumping pitch up high), and
 * above 80% GENERATION the loop wraps around on overflow instead of
 * clipping. Every strike varies its length, colour and wave start.
 * AUX output: guide 2 alone. Lowest pitch ~34 Hz. */
#include "synth/model.h"
#include "synth/basic_waves.h"
#include "mathx.h"

#define BRIDGE 2048u          /* bridge-side segment (7/8 of the string), at the loop rate */
#define NECK 512u             /* neck-side segment (1/8) */
#define LOOP_RATE 44800.0f    /* target rate of the strings */
#define BOW_POS 0.125f

typedef struct {
    int16_t bridge[BRIDGE], neck[NECK];   /* Q15 */
    unsigned lb, ln;          /* segment lengths, whole samples */
    float lp, hp_x, hp_y;     /* loop low-pass, in-loop DC blocker */
    float out;
    int burst_left, burst_len;
    float burst_lp, burst_k, burst_ph;    /* per strike: noise colour, wave start */
} guide;

static guide g[2];
static unsigned w;            /* shared write position */
static int last;              /* most recently struck guide */
static float dc_x, dc_y;
static unsigned dec_n, dec;   /* loop runs every dec_n-th output sample */
static float held_main, held_aux;
static uint32_t rng = 0x2468aceu;

static float noise(void)
{
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return (float)(rng >> 8) * (2.0f / 16777216.0f) - 1.0f;
}

static void reset(void)
{
    for (int k = 0; k < 2; ++k) {
        guide *s = &g[k];
        for (unsigned i = 0; i < BRIDGE; ++i) s->bridge[i] = 0;
        for (unsigned i = 0; i < NECK; ++i) s->neck[i] = 0;
        s->lb = 175u; s->ln = 25u;
        s->lp = s->hp_x = s->hp_y = s->out = 0.0f;
        s->burst_left = 0; s->burst_len = 1; s->burst_lp = 0.0f; s->burst_k = 0.6f; s->burst_ph = 0.0f;
    }
    w = 0; last = 1; dc_x = dc_y = 0.0f; dec = 0; held_main = held_aux = 0.0f;
}

/* Round-trip length in samples, split at the bow point. */
static void set_length(guide *s, float freq, float rate)
{
    float l = rate / clampf(freq, 34.0f, 0.3f * rate) - 1.0f;    /* loop filters add ~1 sample */
    if (l > (float)(BRIDGE + NECK - 4u)) l = (float)(BRIDGE + NECK - 4u);
    if (l < 8.0f) l = 8.0f;
    unsigned total = (unsigned)(l + 0.5f);
    unsigned n = (unsigned)((float)total * BOW_POS + 0.5f);
    if (n < 2u) n = 2u;
    if (n > NECK - 1u) n = NECK - 1u;
    s->ln = n;
    s->lb = total - n > BRIDGE - 1u ? BRIDGE - 1u : total - n;
}

/* Friction: how strongly the bow grips at differential velocity dv
   (1 when sticking, falling off as it slips; STK's bow table). */
static float bow_table(float dv, float slope)
{
    float t = (dv < 0.0f ? -dv : dv) * slope + 0.75f;
    float t2 = t * t;
    float r = 1.0f / (t2 * t2);
    return r > 1.0f ? 1.0f : r;
}

/* Wave sample for TYPE position 0..1 across all WAVE A-D members, at phase 0..1. */
static float type_wave(const model_frame *f, float type, float phase)
{
    if (f->seq_count <= 0) return noise();
    float pos = type * (float)(f->seq_count - 1);
    int a = (int)pos;
    if (a >= f->seq_count - 1) a = f->seq_count - 1;
    int b = a + 1 < f->seq_count ? a + 1 : a;
    float k = pos - (float)a;
    float x = phase * (float)WAVE_LEN;
    unsigned i = (unsigned)x;
    if (i >= WAVE_LEN) i = WAVE_LEN - 1u;
    float q = x - (float)i;
    float va = f->seq[a][i] + q * (f->seq[a][i + 1] - f->seq[a][i]);
    float vb = f->seq[b][i] + q * (f->seq[b][i + 1] - f->seq[b][i]);
    return va + k * (vb - va);
}

static float soft_clip(float x)        /* unity at 0, flat at +-1.5 -> +-1 */
{
    x = x > 1.5f ? 1.5f : (x < -1.5f ? -1.5f : x);
    return x - 0.1481f * x * x * x;
}

#define FROM_Q15(v) ((float)(v) * (1.0f / 32768.0f))
/* Store as Q15, truncating downwards (floor), as a fixed-point DSP would:
   small signals settle into limit cycles instead of decaying smoothly.
   wrap: overflow wraps around (two's complement) instead of saturating. */
static int16_t to_q15(float x, int wrap)
{
    float y = x * 32768.0f;
    if (!wrap) y = y > 32767.0f ? 32767.0f : (y < -32768.0f ? -32768.0f : y);
    else y = y > 1.0e6f ? 1.0e6f : (y < -1.0e6f ? -1.0e6f : y);
    int32_t n = (int32_t)y;
    if ((float)n > y) --n;
    return (int16_t)(uint16_t)(uint32_t)n;
}

static float rand01(void) { return 0.5f * (noise() + 1.0f); }

static void render(const model_frame *f, float *out, unsigned frames)
{
    float gen = 2.0f * clampf(f->timbre, 0.0f, 1.0f) - 1.0f;
    float mutate = clampf(f->color, 0.0f, 1.0f);
    float type = 0.5f * (clampf(f->x, -1.0f, 1.0f) + 1.0f);
    float y = clampf(f->y, -1.0f, 1.0f);
    float bow = y < 0.0f ? -y : 0.0f, couple = y > 0.0f ? y : 0.0f;
    float bow_vel = 0.03f + 0.2f * bow, bow_slope = 5.0f - 3.0f * bow;

    /* Loop gain: -0.45 (inverted, short) .. 0.993 (natural) .. 1.06 (grows);
       above 80% the loop wraps on overflow. */
    float gain = gen < 0.0f ? 0.993f + gen * 1.443f : 0.993f + 0.067f * gen;
    int wrap = gen > 0.6f;
    dec_n = (unsigned)(f->sample_rate / LOOP_RATE + 0.5f);
    if (dec_n < 1u) dec_n = 1u;
    float rate = f->sample_rate / (float)dec_n;              /* loop rate */
    float damp = 0.8f - 0.3f * mutate;                       /* loop low-pass */
    float hp_r = 1.0f - 125.7f / rate;                       /* ~20 Hz in-loop DC block */

    if (f->gate_rising) {
        last ^= 1;
        guide *s = &g[last];
        set_length(s, f->freq_hz, rate);
        /* Each strike differs: length +-30%, noise colour, wave start. */
        float len = (float)((s->lb + s->ln) * (1u + (unsigned)(mutate * 3.0f)));
        s->burst_len = (int)(len * (0.7f + 0.6f * rand01())) + 1;
        s->burst_left = s->burst_len;
        s->burst_k = 0.2f + 0.7f * rand01();
        s->burst_ph = rand01();
    } else {
        set_length(&g[last], f->freq_hz, rate);             /* pitch follows the latest guide */
    }

    for (unsigned i = 0; i < frames; ++i) {
        if (++dec < dec_n) {                                  /* hold between loop samples */
            out[i] = held_main;
            if (f->aux) f->aux[i] = held_aux;
            continue;
        }
        dec = 0;
        float o0 = g[0].out, o1 = g[1].out;
        for (int k = 0; k < 2; ++k) {
            guide *s = &g[k];
            float b_out = FROM_Q15(s->bridge[(w - s->lb) & (BRIDGE - 1u)]);
            float n_out = FROM_Q15(s->neck[(w - s->ln) & (NECK - 1u)]);
            /* Bridge: loss, generation and DC block; inverting reflection. */
            s->lp += damp * (b_out - s->lp);
            float hp = s->lp - s->hp_x + hp_r * s->hp_y;
            s->hp_x = s->lp; s->hp_y = hp;
            float bridge_refl = wrap ? -gain * hp : -soft_clip(gain * hp);
            float nut_refl = -n_out;                          /* rigid nut */
            float v = 0.0f;                                   /* injected velocity */
            if (bow > 0.0f) {
                float dv = bow_vel - (bridge_refl + nut_refl);
                v += dv * bow_table(dv, bow_slope);
            }
            if (s->burst_left > 0) {
                float phase = 1.0f - (float)s->burst_left / (float)s->burst_len + s->burst_ph;
                if (phase >= 1.0f) phase -= 1.0f;
                s->burst_lp += s->burst_k * (noise() - s->burst_lp);
                v += 0.45f * ((1.0f - mutate) * s->burst_lp + mutate * type_wave(f, type, phase));
                --s->burst_left;
            }
            if (couple > 0.0f) v += 0.3f * couple * (k ? o0 : o1);
            s->neck[w & (NECK - 1u)] = to_q15(bridge_refl + v, wrap);
            s->bridge[w & (BRIDGE - 1u)] = to_q15(nut_refl + v, wrap);
            s->out = b_out;
        }
        w = w + 1u;
        float mix = 0.5f * (g[0].out + g[1].out);
        dc_y = mix - dc_x + 0.9995f * dc_y;                   /* output DC block */
        dc_x = mix;
        held_main = out[i] = clampf(1.2f * dc_y, -1.0f, 1.0f);
        held_aux = clampf(0.8f * g[1].out, -1.0f, 1.0f);
        if (f->aux) f->aux[i] = held_aux;
    }
}

const model_desc model_twin = {"TWIN GUIDE", reset, render, {"GENERATION", "MUTATE", "TYPE", "BOW|COUPLE"},
                               {"EXCITE A", "EXCITE B", "EXCITE C", "EXCITE D"}, basic_wave_names, BASIC_WAVES, 0, 0};
