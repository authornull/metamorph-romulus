#include "delay.h"
#include "mathx.h"
#include "victor_dev.h"

/* Storage: two 16-bit lines written every second tick (16.8 kHz at the
 * 33.6 kHz effects rate), read with linear interpolation at fractional
 * positions every tick. Full scale +-2 (feedback can build up). */
#define LEN 16384u
#define MASK (LEN - 1u)
#define SCALE 16383.0f
static int16_t line[2][LEN] VICTOR_SRAM4;

static float rate, srate;                  /* tick rate, storage rate */
static unsigned w;                         /* next storage write index */
static int half;                           /* tick phase within a storage sample */
static float acc[2];                       /* input summed over the two ticks */
static float d_smooth;                     /* delay in storage samples, gliding */
static float lp1[2], lp2[2];               /* tone / BBD filters */
static float lfo1, lfo2;                   /* modulation phases (cycles) */
static float rev_phase, rev_len, shim_phase;
static int stutter_on, stutter_left;
static float stutter_start, stutter_len, stutter_pos, stutter_count, stutter_fade = 64.0f, stutter_mix;
static uint32_t rng = 0x9e3779b9u;
static int ok;

static float rnd(void) { rng = rng * 1664525u + 1013904223u; return (float)(rng >> 8) * (1.0f / 16777216.0f); }

static inline float sat(float x) { x = clampf(x, -3.0f, 3.0f); return x * (27.0f + x * x) / (27.0f + 9.0f * x * x); }

void delay_clear(void)
{
    if (!ok) return;
    for (unsigned c = 0; c < 2; ++c)
        for (unsigned i = 0; i < LEN; ++i) line[c][i] = 0;
    acc[0] = acc[1] = 0.0f;
    lp1[0] = lp1[1] = lp2[0] = lp2[1] = 0.0f;
    stutter_on = 0;
    stutter_mix = 0.0f;
}

void delay_init(float tick_rate)
{
    rate = tick_rate;
    srate = tick_rate * 0.5f;
    /* SRAM4 sanity check: patterns at both ends (a missing or unclocked RAM
       reads back wrong, and the delay then stays off). */
    volatile int16_t *a = &line[0][0], *b = &line[1][MASK];
    *a = 0x5a5a; *b = (int16_t)0xa5a5;
    ok = *a == 0x5a5a && *b == (int16_t)0xa5a5;
    w = 0; half = 0; d_smooth = 0.25f * srate;
    rev_phase = shim_phase = 0.0f; rev_len = 0.25f * srate;
    delay_clear();
}

int delay_ok(void) { return ok; }

/* Read channel c at d storage samples behind the current write position. */
static float rd(int c, float d)
{
    float pos = (float)w - d - (half ? 0.0f : 0.5f);
    while (pos < 0.0f) pos += (float)LEN;
    unsigned i0 = (unsigned)pos & MASK, i1 = (i0 + 1u) & MASK;
    float f = pos - floorf_fast(pos);
    return ((float)line[c][i0] + f * (float)(line[c][i1] - line[c][i0])) * (1.0f / SCALE);
}

static void write(float l, float r)
{
    acc[0] += l; acc[1] += r;
    if (half) {
        line[0][w] = (int16_t)(clampf(acc[0] * 0.5f, -1.99f, 1.99f) * SCALE);
        line[1][w] = (int16_t)(clampf(acc[1] * 0.5f, -1.99f, 1.99f) * SCALE);
        acc[0] = acc[1] = 0.0f;
        w = (w + 1u) & MASK;
    }
    half = !half;
}

void delay_tick(const delay_settings *s, float in_l, float in_r, float *wet_l, float *wet_r)
{
    if (!ok) { *wet_l = *wet_r = 0.0f; return; }
    int type = s->type < 0 ? 0 : (s->type >= DLY_TYPES ? DLY_TYPES - 1 : s->type);
    float fb = clampf(s->feedback, 0.0f, 1.0f) * 1.02f, tone = clampf(s->tone, 0.0f, 1.0f), mod = clampf(s->mod, 0.0f, 1.0f);
    float maxd = type == DLY_REVERSE ? 0.48f * (float)LEN : (float)LEN - 4.0f - (type == DLY_SHIMMER ? 2048.0f : 0.0f);
    float target = clampf(s->time_s * srate, 8.0f, maxd);
    d_smooth += 0.0006f * (target - d_smooth);           /* glide: time changes bend the pitch, as tape */
    float d = d_smooth;
    /* Tone: a one-pole low-pass, 700 Hz .. 8 kHz. */
    float fc = 700.0f * exp2f_fast(tone * 3.5f);
    if (type == DLY_BBD) fc *= clampf(sqrtf_fast(0.25f * srate / (d + 1.0f)), 0.35f, 1.0f);   /* darker when long */
    float k = clampf(6.2831853f * fc / rate, 0.0f, 1.0f);
    lfo1 += 0.6f / rate; if (lfo1 >= 1.0f) lfo1 -= 1.0f;
    lfo2 += 7.0f / rate; if (lfo2 >= 1.0f) lfo2 -= 1.0f;
    float yl, yr, fl, fr;                                  /* wet out, feedback in */
    switch (type) {
    case DLY_BBD: case DLY_TAPE: case DLY_DIGITAL: default: {
        float m = type == DLY_TAPE ? mod * (0.004f * srate * sin2pi(lfo1) + 0.0004f * srate * sin2pi(lfo2))
                : type == DLY_BBD ? mod * 0.003f * srate * (2.0f * (lfo1 < 0.5f ? lfo1 : 1.0f - lfo1) * 2.0f - 1.0f)
                : mod * 0.0005f * srate * sin2pi(lfo1);
        float a = rd(0, d + m), b = rd(1, d - m * (type == DLY_TAPE ? 0.7f : 1.0f));
        lp1[0] += k * (a - lp1[0]); lp1[1] += k * (b - lp1[1]);
        if (type == DLY_BBD) { lp2[0] += k * (lp1[0] - lp2[0]); lp2[1] += k * (lp1[1] - lp2[1]); yl = lp2[0]; yr = lp2[1]; }
        else if (type == DLY_TAPE) { yl = lp1[0]; yr = lp1[1]; }
        else { yl = a; yr = b; }
        float t = type == DLY_DIGITAL ? 1.0f : 1.3f;
        fl = type == DLY_DIGITAL ? lp1[0] : sat(yl * t) / t;
        fr = type == DLY_DIGITAL ? lp1[1] : sat(yr * t) / t;
        write(in_l + fb * fl, in_r + fb * fr);
        break;
    }
    case DLY_PINGPONG: {
        /* Mono in on the left; the repeats cross sides. MOD narrows (0) to full width (1). */
        float a = rd(0, d), b = rd(1, d);
        lp1[0] += k * (a - lp1[0]); lp1[1] += k * (b - lp1[1]);
        float width = 0.5f + 0.5f * mod;
        yl = a * (0.5f + 0.5f * width) + b * (0.5f - 0.5f * width);
        yr = b * (0.5f + 0.5f * width) + a * (0.5f - 0.5f * width);
        write(0.5f * (in_l + in_r) + fb * lp1[1], fb * lp1[0]);
        break;
    }
    case DLY_MULTITAP: {
        /* Four taps, even (MOD 0) to swung (MOD 1) spacing, panned L R L centre. */
        static const float even[4] = {0.25f, 0.5f, 0.75f, 1.0f}, swing[4] = {0.333f, 0.5f, 0.833f, 1.0f};
        static const float gain[4] = {0.55f, 0.65f, 0.6f, 0.8f};
        float t[4];
        for (int n = 0; n < 4; ++n) t[n] = rd(n & 1, d * (even[n] + mod * (swing[n] - even[n]))) * gain[n];
        yl = t[0] + t[2] + 0.5f * t[3];
        yr = t[1] + 0.5f * t[3] + 0.3f * t[0];
        float last = 0.5f * (rd(0, d) + rd(1, d));
        lp1[0] += k * (last - lp1[0]);
        write(in_l + fb * lp1[0], in_r + fb * lp1[0]);
        break;
    }
    case DLY_REVERSE: {
        /* Two heads read backwards through windows of TIME, Hann-crossfaded
           half a window apart; MOD jitters each window's length. */
        rev_phase += 0.5f / rev_len;
        if (rev_phase >= 1.0f) {
            rev_phase -= 1.0f;
            rev_len = clampf(d * (1.0f - 0.6f * mod * rnd()), 32.0f, maxd);
        }
        yl = yr = 0.0f;
        for (int h = 0; h < 2; ++h) {
            float ph = rev_phase + 0.5f * (float)h;
            if (ph >= 1.0f) ph -= 1.0f;
            float win = sin2pi(0.5f * ph), off = 2.0f * ph * rev_len;
            win *= win;
            yl += win * rd(0, off + 2.0f);
            yr += win * rd(1, off + 2.0f);
        }
        lp1[0] += k * (yl - lp1[0]); lp1[1] += k * (yr - lp1[1]);
        write(in_l + fb * 0.8f * lp1[0], in_r + fb * 0.8f * lp1[1]);
        yl = lp1[0]; yr = lp1[1];
        break;
    }
    case DLY_STUTTER: {
        /* An ordinary delay that, every TIME with probability MOD, grabs the
           last 1/1 .. 1/8 of TIME and repeats it 2-8 times. Declicked the
           usual way, by crossfading instead of cutting: the stutter fades in
           and out of the plain delay, and each repeat's end crossfades into
           its start (a second head), over a quarter slice, at most 10 ms. */
        float a = rd(0, d), b = rd(1, d);
        stutter_count += 0.5f;
        if (!stutter_on && stutter_mix <= 0.0f && stutter_count >= d) {
            stutter_count = 0.0f;
            if (rnd() < mod) {
                stutter_on = 1;
                stutter_len = d / (float)(1u << (unsigned)(rnd() * 3.99f));
                stutter_fade = clampf(0.25f * stutter_len, 8.0f, 168.0f);
                stutter_left = 2 + (int)(rnd() * 6.99f);
                stutter_start = stutter_len;               /* the slice's oldest sample, behind the write head */
                stutter_pos = 0.0f;
            }
        }
        stutter_mix = clampf(stutter_mix + (stutter_on ? 0.5f : -0.5f) / stutter_fade, 0.0f, 1.0f);
        if (stutter_mix > 0.0f) {
            float back = stutter_start - stutter_pos, x0 = stutter_len - stutter_fade;
            float sl = rd(0, back), sr = rd(1, back);
            if (stutter_pos > x0) {                        /* end -> start crossfade */
                float g = (stutter_pos - x0) / stutter_fade, q = stutter_start - (stutter_pos - x0);
                sl += g * (rd(0, q) - sl); sr += g * (rd(1, q) - sr);
            }
            a += stutter_mix * (sl - a); b += stutter_mix * (sr - b);
            stutter_pos += 0.5f;
            stutter_start += 0.5f;                         /* the slice stays put as writing moves on */
            if (stutter_pos >= stutter_len) {              /* the crossfade already played the first part */
                stutter_pos = stutter_fade;
                if (stutter_on && --stutter_left <= 0) stutter_on = 0;
            }
            /* Leave (fading) before writing reaches the slice. */
            if (stutter_start > (float)LEN - 16.0f - 2.0f * stutter_fade) stutter_on = 0;
        }
        lp1[0] += k * (a - lp1[0]); lp1[1] += k * (b - lp1[1]);
        yl = a; yr = b;
        write(in_l + fb * lp1[0], in_r + fb * lp1[1]);
        break;
    }
    case DLY_SHIMMER: {
        /* The delayed signal plus an octave-up copy (two heads at double
           speed, Hann-crossfaded over 120 ms); MOD sets the octave's share,
           and it feeds back, stacking octaves. */
        const float win_len = 2048.0f;
        shim_phase += 0.5f / win_len;
        if (shim_phase >= 1.0f) shim_phase -= 1.0f;
        float up_l = 0.0f, up_r = 0.0f;
        for (int h = 0; h < 2; ++h) {
            float ph = shim_phase + 0.5f * (float)h;
            if (ph >= 1.0f) ph -= 1.0f;
            float win = sin2pi(0.5f * ph), off = d + (1.0f - ph) * win_len;
            win *= win;
            up_l += win * rd(0, off); up_r += win * rd(1, off);
        }
        float a = rd(0, d), b = rd(1, d);
        yl = a + mod * (up_l - a);
        yr = b + mod * (up_r - b);
        lp1[0] += k * (yl - lp1[0]); lp1[1] += k * (yr - lp1[1]);
        write(in_l + fb * 0.9f * lp1[0], in_r + fb * 0.9f * lp1[1]);
        break;
    }
    }
    *wet_l = yl;
    *wet_r = yr;
}
