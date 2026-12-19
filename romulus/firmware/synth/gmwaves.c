/* GM WAVES: the GM programs as a wavetable bank. Most SF2 loops in the bank
 * are a cycle or a few (median 72 samples), so each program's loop (at key
 * 60) is resampled into a 256-point table holding k whole cycles and played
 * as an oscillator. Four parts (WAVE A-D, each with COARSE / FINE) are mixed
 * by X / Y as on VECTOR; TIMBRE = SCAN crossfades each part through four
 * consecutive programs from its own (A = 0 plays WAVE A's program, 100 % its
 * program + 3); COLOR = TONE.
 * One-shot programs (no loop) use whole cycles from a quarter of the way in,
 * with the seam crossfaded. Tables are built in the main loop (service), a
 * part at a time, into a second buffer that is swapped in when complete;
 * each has three versions, smoothed for higher notes (anti-aliasing). */
#include "synth/model.h"
#include "synth/romcore.h"
#include "mathx.h"
#include "victor_dev.h"

#define TBL 256
#define SPAN 4
#define LEVELS 3
#define PARTS 4

static int16_t tables[2][PARTS][SPAN][LEVELS][TBL] VICTOR_SRAM2;
static float cycles[2][PARTS][SPAN];          /* k: cycles held in each table */
static volatile uint8_t active[PARTS];        /* buffer the audio reads */
static volatile int16_t built[2][PARTS];      /* first program in each buffer, -1 = none */
static volatile int want[PARTS];              /* from the last render */
static float phase[PARTS], tone_lp;
static uint32_t cyc[PARTS];

#ifndef GMWAVES_READ
#define GMWAVES_READ(addr) (*(const volatile int16_t *)(QSPI_MAPPED + (addr)))
#endif

static float src(const rom_zone *z, float p)
{
    uint32_t i = (uint32_t)p;
    if (i + 1u >= z->length) i = z->length - 2u;
    float a = (float)GMWAVES_READ(z->addr + 2u * i), b = (float)GMWAVES_READ(z->addr + 2u * (i + 1u));
    return a + (p - (float)i) * (b - a);
}

/* One table from a program's loop; returns its cycle count (0: none). */
static float build_table(int program, int16_t out[LEVELS][TBL])
{
    const rom_zone *zs[1];
    float t[TBL], u[TBL];
    if (program > 127) program = 127;
    if (!rombank_find(program, 60, 127, zs, 1)) {
        for (int l = 0; l < LEVELS; ++l) for (int i = 0; i < TBL; ++i) out[l][i] = 0;
        return 0.0f;
    }
    const rom_zone *z = zs[0];
    float period = rom_zone_period(z), start, len, k;
    if (period < 2.0f) period = 2.0f;
    int native = z->mode && (z->loop_end - z->loop_start) <= 1024u;
    if (native) {                                   /* short SF2 loop: made seamless by its author */
        start = (float)z->loop_start;
        len = (float)(z->loop_end - z->loop_start);
        k = (float)(int)(len / period + 0.5f);
        if (k < 1.0f) k = 1.0f;
    } else {
        /* Two cycles from the loop start (one-shots: a quarter in), ending
           where the wave best matches its start (+-1/4 period), seam faded. */
        start = z->mode ? (float)z->loop_start : 0.25f * (float)z->length;
        k = 2.0f;
        float best = 1e30f, guess = k * period;
        len = guess;
        for (float d = -0.25f * period; d <= 0.25f * period; d += 0.25f) {
            float l = guess + d, err = 0.0f;
            if (start + l + 18.0f >= (float)z->length) continue;
            for (int i = 0; i < 16; ++i) { float e = src(z, start + (float)i) - src(z, start + l + (float)i); err += e * e; }
            if (err < best) { best = err; len = l; }
        }
        if (start + len + 2.0f >= (float)z->length) { start = 0.0f; len = (float)z->length - 2.0f; }
    }
    float mean = 0.0f;
    for (int i = 0; i < TBL; ++i) { t[i] = src(z, start + len * (float)i / (float)TBL); mean += t[i]; }
    mean /= (float)TBL;
    if (!native) {                                  /* fold the seam: crossfade the last 24 points into the start */
        for (int i = 0; i < 24; ++i) {
            float w = (float)(i + 1) / 25.0f;
            float before = src(z, start - len * (float)(24 - i) / (float)TBL);
            t[TBL - 24 + i] = t[TBL - 24 + i] * (1.0f - w) + before * w;
        }
    }
    float peak = 1e-6f;
    for (int i = 0; i < TBL; ++i) { t[i] -= mean; if (fabsf_fast(t[i]) > peak) peak = fabsf_fast(t[i]); }
    for (int l = 0; l < LEVELS; ++l) {
        if (l) {                                    /* [1 2 1] / 4, circular: 4 passes, then 16 */
            for (int pass = 0; pass < (l == 1 ? 4 : 12); ++pass) {
                for (int i = 0; i < TBL; ++i) u[i] = 0.25f * (t[(i + TBL - 1) % TBL] + 2.0f * t[i] + t[(i + 1) % TBL]);
                for (int i = 0; i < TBL; ++i) t[i] = u[i];
            }
        }
        for (int i = 0; i < TBL; ++i) out[l][i] = (int16_t)(clampf(t[i] / peak, -1.0f, 1.0f) * 32767.0f);
    }
    return k;
}

static void service(void)
{
    for (int p = 0; p < PARTS; ++p) {
        int w = want[p];
        if (w < 0 || built[active[p]][p] == w) continue;
        int b = active[p] ^ 1;
        for (int s = 0; s < SPAN; ++s) {
            cycles[b][p][s] = build_table(w + s, tables[b][p][s]);
            victor_watchdog_kick();
        }
        built[b][p] = (int16_t)w;
        VICTOR_DMB();
        active[p] = (uint8_t)b;
        return;                                     /* one part per main-loop frame */
    }
}

static void reset(void)
{
    for (int p = 0; p < PARTS; ++p) { phase[p] = 0.0f; cyc[p] = 0; want[p] = -1; }
    tone_lp = 0.0f;
    static int once;
    if (!once) { once = 1; for (int p = 0; p < PARTS; ++p) built[0][p] = built[1][p] = -1; }
}

static inline float lookup(const int16_t *t, float pos)
{
    unsigned i = (unsigned)pos;
    float f = pos - (float)i, a = t[i & (TBL - 1)], b = t[(i + 1u) & (TBL - 1)];
    return a + f * (b - a);
}

static void render(const model_frame *f, float *out, unsigned frames)
{
    float acc[frames], w[4];
    for (unsigned i = 0; i < frames; ++i) acc[i] = 0.0f;
    vector_weights(f->x, f->y, w);
    float scan = clampf(f->timbre, 0.0f, 1.0f) * (float)(SPAN - 1);
    int s0 = (int)scan;
    if (s0 >= SPAN - 1) s0 = SPAN - 2;
    float blend = scan - (float)s0;
    for (int p = 0; p < PARTS; ++p) {
        want[p] = f->wave_value[p];
        int b = active[p];
        if (built[b][p] < 0) continue;
        float freq = f->freq_hz * f->ratio[p], inc = freq / f->sample_rate;
        float hmax = 0.45f * f->sample_rate / (freq > 1.0f ? freq : 1.0f);   /* harmonics that fit */
        const int16_t *ta, *tb;
        float ka = cycles[b][p][s0], kb = cycles[b][p][s0 + 1];
        int la = ka <= 0.0f || 128.0f / ka <= hmax ? 0 : (48.0f / ka <= hmax ? 1 : 2);
        int lb = kb <= 0.0f || 128.0f / kb <= hmax ? 0 : (48.0f / kb <= hmax ? 1 : 2);
        ta = tables[b][p][s0][la];
        tb = tables[b][p][s0 + 1][lb];
        if (ka < 1.0f) ka = 1.0f;
        if (kb < 1.0f) kb = 1.0f;
        float ga = w[p] * (1.0f - blend) * 0.5f, gb = w[p] * blend * 0.5f;
        float ph = phase[p];
        uint32_t c = cyc[p];
        unsigned na = (unsigned)ka, nb = (unsigned)kb;
        for (unsigned i = 0; i < frames; ++i) {
            /* Table position: which of its k cycles, plus the phase. */
            float va = lookup(ta, ((float)(c % na) + ph) * ((float)TBL / ka));
            float vb = lookup(tb, ((float)(c % nb) + ph) * ((float)TBL / kb));
            acc[i] += (va * ga + vb * gb) * (1.0f / 32768.0f);
            ph += inc;
            if (ph >= 1.0f) { ph -= 1.0f; ++c; }
        }
        phase[p] = ph;
        cyc[p] = c;
    }
    rom_tone(&tone_lp, f->color, f->sample_rate, acc, out, frames);
}

const model_desc model_gmwaves = {
    "GM WAVES", reset, render, {"SCAN", "TONE", "VECTOR X", "VECTOR Y"}, {"WAVES A", "WAVES B", "WAVES C", "WAVES D"},
    rombank_names, ROM_PROGRAMS, 4, 0, service, 0, 0,
};
