/* FX section: stereo chorus into reverb, after LEVEL.
 *
 * Ported to C from Mutable Instruments code (Emilie Gillet, MIT license):
 * the FxEngine delay-memory framework and the Rings chorus
 * (rings/dsp/fx/chorus.h, fx_engine.h), and the reverb from Leandro B's
 * Warps "Symbiote" firmware (warps/dsp/fx/reverb.h, MIT, based on the
 * Rings / Clouds / Elements reverbs: a Griesinger plate as described by
 * Dattorro, with four voicings). Constants and parameter mappings are kept
 * as in those sources (github.com/pichenettes/eurorack and
 * github.com/leandrob13/eurorack).
 *
 * Both effects run at ~33.6 kHz (the sources' rate is 32-48 kHz): the dry
 * signal is averaged down, the effects produce their wet signal there, and
 * the wet signal is interpolated back and mixed with the full-rate dry.
 * The delay memories are in DTCM: the reverb touches ~60 scattered words
 * per sample, and from SRAM2 (through the 16 KB D-cache) it cost ~11% CPU
 * on the module. */
#include "fx.h"
#include "mathx.h"
#include "victor_dev.h"
#include "delay.h"

#define FX_RATE 33600.0f      /* every 4th sample at 134 kHz; Clouds and Elements run at 32 kHz */

/* ---- FxEngine (16-bit delay memory, two slow cosine LFOs) ---- */
typedef struct {
    int16_t *buf;
    uint32_t mask;
    int32_t wp;
    float lfo_y0[2], lfo_y1[2], lfo_k[2], lfo_value[2];
} fx_engine;

typedef struct { float acc, prev; } fx_ctx;

static int16_t compress(float v)
{
    float s = v * 32768.0f;
    s = s > 32767.0f ? 32767.0f : (s < -32768.0f ? -32768.0f : s);
    return (int16_t)s;
}
static float decompress(int16_t v) { return (float)v * (1.0f / 32768.0f); }

static void lfo_init(fx_engine *e, int i, float frequency)   /* stmlib CosineOscillator, approximate */
{
    float f = frequency * 32.0f, sign = 16.0f;               /* updated every 32 samples */
    f -= 0.25f;
    if (f < 0.0f) f = -f;
    else if (f > 0.5f) f -= 0.5f;
    else sign = -16.0f;
    e->lfo_k[i] = sign * f * (1.0f - 2.0f * f);
    e->lfo_y1[i] = e->lfo_k[i] * 0.25f;
    e->lfo_y0[i] = 0.5f;
}
static float lfo_next(fx_engine *e, int i)
{
    float t = e->lfo_y0[i];
    e->lfo_y0[i] = e->lfo_k[i] * e->lfo_y0[i] - e->lfo_y1[i];
    e->lfo_y1[i] = t;
    return t + 0.5f;
}
static void engine_init(fx_engine *e, int16_t *buf, uint32_t size)
{
    e->buf = buf; e->mask = size - 1u; e->wp = 0;
    for (uint32_t i = 0; i < size; ++i) buf[i] = 0;
    for (int i = 0; i < 2; ++i) { e->lfo_k[i] = 0.0f; e->lfo_y0[i] = 0.5f; e->lfo_y1[i] = 0.0f; e->lfo_value[i] = 0.5f; }
}
static void engine_start(fx_engine *e, fx_ctx *c)
{
    if (--e->wp < 0) e->wp += (int32_t)(e->mask + 1u);
    c->acc = 0.0f; c->prev = 0.0f;
    for (int i = 0; i < 2; ++i)
        e->lfo_value[i] = (e->wp & 31) == 0 ? lfo_next(e, i) : e->lfo_y1[i] + 0.5f;
}
/* Delay line d = {base, length}. TAIL reads the last sample. */
typedef struct { int32_t base, len; } line;
#define AT(e, x) (e)->buf[(uint32_t)((e)->wp + (x)) & (e)->mask]
static void rd(fx_engine *e, fx_ctx *c, line d, int32_t off, float scale)
{
    float r = decompress(AT(e, d.base + (off < 0 ? d.len - 1 : off)));
    c->prev = r;
    c->acc += r * scale;
}
static void wr(fx_engine *e, fx_ctx *c, line d, int32_t off, float scale)
{
    AT(e, d.base + (off < 0 ? d.len - 1 : off)) = compress(c->acc);
    c->acc *= scale;
}
static void wr_allpass(fx_engine *e, fx_ctx *c, line d, float scale)
{
    wr(e, c, d, 0, scale);
    c->acc += c->prev;
}
static void interp(fx_engine *e, fx_ctx *c, line d, float offset, int lfo, float amp, float scale)
{
    if (lfo >= 0) offset += amp * e->lfo_value[lfo];
    int32_t oi = (int32_t)offset;
    float of = offset - (float)oi;
    float a = decompress(AT(e, oi + d.base)), b = decompress(AT(e, oi + d.base + 1));
    float x = a + (b - a) * of;
    c->prev = x;
    c->acc += x * scale;
}
static void lp(fx_ctx *c, float *state, float k) { *state += k * (c->acc - *state); c->acc = *state; }

/* ---- reverb (Symbiote, four voicings) ---- */
#define REVERB_SIZE 32768u
static int16_t reverb_mem[REVERB_SIZE] VICTOR_DTCM;   /* zero-wait: the reverb is memory-bound */
static fx_engine rev;
static line ap1, ap2, ap3, ap4, dap1a, dap1b, del1, dap2a, dap2b, del2;
static struct {
    int type;
    float input_gain, time, diffusion, lpk, feedback, lp1, lp2;
    int frozen;
} rv;

static void reverb_layout(void)
{
    static const int32_t lens[10] = {150, 214, 319, 527, 2182, 2690, 4501, 2525, 2197, 6312};
    line *l[10] = {&ap1, &ap2, &ap3, &ap4, &dap1a, &dap1b, &del1, &dap2a, &dap2b, &del2};
    int32_t base = 0;
    for (int i = 0; i < 10; ++i) { l[i]->base = base; l[i]->len = lens[i]; base += lens[i] + 1; }
}

static void reverb_set(int type, float amount, float time, float diffusion, float filter)
{
    rv.type = type;
    rv.input_gain = 0.2f;
    /* set_lp */
    if (type == FX_REVERB_RINGS) rv.lpk = 0.3f + filter * 0.6f;
    else if (type == FX_REVERB_ELEMENTS) rv.lpk = rv.frozen ? 1.0f : filter;
    else if (type == FX_REVERB_CLOUDS) { rv.feedback = filter; rv.lpk = 0.6f + 0.37f * rv.feedback; }
    else rv.lpk = filter;
    /* AMOUNT is a plain dry/wet control here (fx_process), not Symbiote's
       per-voicing mapping, whose floors made the level jump off zero. */
    (void)amount;
    if (type == FX_REVERB_ELEMENTS && rv.frozen) rv.input_gain = 0.0f;
    /* set_diffusion */
    rv.diffusion = rv.frozen ? 0.625f : diffusion;
    /* set_time */
    rv.frozen = 0;
    if (type == FX_REVERB_CAVEMAN) rv.time = 0.5f + 0.49f * time;
    else if (type == FX_REVERB_RINGS || type == FX_REVERB_CLOUDS) rv.time = 0.35f + 0.63f * time;
    else {
        rv.frozen = time >= 0.95f;
        rv.time = rv.frozen ? 1.0f : 0.35f + 1.2f * (time >= 0.4f ? 0.4f : time);
    }
}

/* One stereo sample in; the reverb's wet signal out (mixed at full rate in
   fx_process, send-style). */
static void reverb_tick(float in_l, float in_r, float *wet_l, float *wet_r)
{
    fx_ctx c;
    const float kap = rv.diffusion, klp = rv.lpk, krt = rv.time, gain = rv.input_gain;
    int clouds = rv.type == FX_REVERB_CLOUDS, elements = rv.type == FX_REVERB_ELEMENTS;
    float apout, wet;
    engine_start(&rev, &c);
    if (clouds || elements) {                          /* smear AP1 inside the loop */
        interp(&rev, &c, ap1, 10.0f, 0, clouds ? 60.0f : 80.0f, 1.0f);
        wr(&rev, &c, ap1, 100, 0.0f);
    }
    c.acc += in_l * gain;
    rd(&rev, &c, ap1, -1, kap); wr_allpass(&rev, &c, ap1, -kap);
    rd(&rev, &c, ap2, -1, kap); wr_allpass(&rev, &c, ap2, -kap);
    rd(&rev, &c, ap3, -1, kap); wr_allpass(&rev, &c, ap3, -kap);
    rd(&rev, &c, ap4, -1, kap); wr_allpass(&rev, &c, ap4, -kap);
    apout = c.acc;
    c.acc = apout;
    if (clouds || elements) interp(&rev, &c, del2, clouds ? 4680.0f : 6211.0f, 1, 100.0f, krt);
    else interp(&rev, &c, del2, 6261.0f, 1, 50.0f, krt);
    lp(&c, &rv.lp1, klp);
    rd(&rev, &c, dap1a, -1, -kap); wr_allpass(&rev, &c, dap1a, kap);
    rd(&rev, &c, dap1b, -1, kap); wr_allpass(&rev, &c, dap1b, -kap);
    wr(&rev, &c, del1, 0, 2.0f);
    wet = c.acc; c.acc = 0.0f;
    *wet_l = wet;

    c.acc += in_r * gain;
    rd(&rev, &c, ap1, -1, kap); wr_allpass(&rev, &c, ap1, -kap);
    rd(&rev, &c, ap2, -1, kap); wr_allpass(&rev, &c, ap2, -kap);
    rd(&rev, &c, ap3, -1, kap); wr_allpass(&rev, &c, ap3, -kap);
    rd(&rev, &c, ap4, -1, kap); wr_allpass(&rev, &c, ap4, -kap);
    apout = c.acc;
    c.acc = apout;
    if (clouds || elements) rd(&rev, &c, del1, -1, krt);
    else interp(&rev, &c, del1, 4460.0f, 0, 40.0f, krt);
    lp(&c, &rv.lp2, klp);
    rd(&rev, &c, dap2a, -1, kap); wr_allpass(&rev, &c, dap2a, -kap);
    rd(&rev, &c, dap2b, -1, -kap); wr_allpass(&rev, &c, dap2b, kap);
    wr(&rev, &c, del2, 0, 2.0f);
    wet = c.acc;
    *wet_r = wet;
}

/* ---- chorus (Rings), with RATE added ---- */
#define CHORUS_SIZE 2048u
static int16_t chorus_mem[CHORUS_SIZE] VICTOR_DTCM;
static fx_engine cho;
static line cho_line;
static float cho_ph1, cho_ph2, cho_depth, cho_rate;

static void chorus_tick(float in_l, float in_r, float *wet_l, float *wet_r)
{
    fx_ctx c;
    engine_start(&cho, &c);
    cho_ph1 += 4.17e-06f * cho_rate;  if (cho_ph1 >= 1.0f) cho_ph1 -= 1.0f;
    cho_ph2 += 5.417e-06f * cho_rate; if (cho_ph2 >= 1.0f) cho_ph2 -= 1.0f;
    float s1 = sin2pi(cho_ph1), c1 = sin2pi(cho_ph1 + 0.25f), s2 = sin2pi(cho_ph2), c2 = sin2pi(cho_ph2 + 0.25f);
    c.acc = 0.5f * in_l + 0.5f * in_r;
    wr(&cho, &c, cho_line, 0, 0.0f);
    interp(&cho, &c, cho_line, s1 * cho_depth + 1200.0f, -1, 0.0f, 0.5f);
    interp(&cho, &c, cho_line, s2 * cho_depth + 800.0f, -1, 0.0f, 0.5f);
    *wet_l = c.acc; c.acc = 0.0f;
    interp(&cho, &c, cho_line, c1 * cho_depth + 800.0f, -1, 0.0f, 0.5f);
    interp(&cho, &c, cho_line, c2 * cho_depth + 1200.0f, -1, 0.0f, 0.5f);
    *wet_r = c.acc;
}

/* ---- section ---- */
static unsigned dec_n, dec;
static float sum_l, sum_r;
#ifndef FX_WET_CAVEMAN
#define FX_WET_CAVEMAN 1.64f
#define FX_WET_RINGS 1.82f
#define FX_WET_CLOUDS 3.67f
#define FX_WET_ELEMENTS 1.48f
#endif
static float cw_prev[2], cw_now[2], rw_prev[2], rw_now[2], dw_prev[2], dw_now[2];   /* wet, low rate, for interpolation */

void fx_init(void)
{
    engine_init(&rev, reverb_mem, REVERB_SIZE);
    lfo_init(&rev, 0, 0.5f / 48000.0f);
    lfo_init(&rev, 1, 0.3f / 48000.0f);
    reverb_layout();
    rv.lp1 = rv.lp2 = 0.0f; rv.frozen = 0; rv.feedback = 0.0f;
    engine_init(&cho, chorus_mem, CHORUS_SIZE);
    cho_line.base = 0; cho_line.len = 2047;
    cho_ph1 = cho_ph2 = 0.0f;
    dec = 0; sum_l = sum_r = 0.0f;
    for (int i = 0; i < 2; ++i) cw_prev[i] = cw_now[i] = rw_prev[i] = rw_now[i] = dw_prev[i] = dw_now[i] = 0.0f;
    delay_init(FX_RATE);
}

void fx_process(const fx_settings *s, float *l, float *r, unsigned frames, float sample_rate)
{
    float cmix = clampf(s->chorus_mix, 0.0f, 1.0f), ramount = clampf(s->reverb_amount, 0.0f, 1.0f);
    float dmix = clampf(s->delay_mix, 0.0f, 1.0f);
    int chorus_on = cmix > 0.0f, reverb_on = ramount > 0.0f, delay_on = dmix > 0.0f && delay_ok();
    static int delay_was_on;
    if (delay_on && !delay_was_on) delay_clear();          /* no stale echoes when it comes back */
    delay_was_on = delay_on;
    if (!chorus_on && !reverb_on && !delay_on) return;     /* bypass: dry stays untouched */
    delay_settings ds = {s->delay_type, s->delay_time_s, s->delay_feedback, s->delay_tone, s->delay_mod};
    /* Delay MIX: equal-power dry / wet (0 = dry, 1 = repeats only). */
    float ddry = __builtin_sqrtf(1.0f - dmix), dwet = __builtin_sqrtf(dmix);
    dec_n = (unsigned)(sample_rate / FX_RATE + 0.5f);
    if (dec_n < 1u) dec_n = 1u;
    cho_rate = 0.25f * exp2f_fast(6.0f * clampf(s->chorus_rate, 0.0f, 1.0f));   /* x0.25 .. x16 of Rings' rate */
    cho_depth = clampf(s->chorus_depth, 0.0f, 1.0f) * 384.0f;
    int type = s->reverb_type < 0 ? 0 : (s->reverb_type > 3 ? 3 : s->reverb_type);
    reverb_set(type, ramount, clampf(s->reverb_time, 0.0f, 1.0f),
               clampf(s->reverb_diffusion, 0.0f, 1.0f), clampf(s->reverb_filter, 0.0f, 1.0f));
    /* AMOUNT: equal-power dry/wet, 0 = dry, 1 = wet only, starting from zero
       (no jump off the bypass). The tail is level-matched to the dry signal
       per voicing (measured with the browser engine; Symbiote's own mix is a linear
       crossfade with per-voicing floors and a much quieter tail). */
    static const float wet_gain[4] = {FX_WET_CAVEMAN, FX_WET_RINGS, FX_WET_CLOUDS, FX_WET_ELEMENTS};
    float rdry = __builtin_sqrtf(1.0f - ramount), rwet = __builtin_sqrtf(ramount) * wet_gain[type];
    float cdry = 1.0f - cmix * 0.5f, inv_n = 1.0f / (float)dec_n;
    for (unsigned i = 0; i < frames; ++i) {
        sum_l += l[i]; sum_r += r[i];
        if (++dec >= dec_n) {                              /* one low-rate step */
            float in_l = sum_l * inv_n, in_r = sum_r * inv_n;
            sum_l = sum_r = 0.0f; dec = 0;
            cw_prev[0] = cw_now[0]; cw_prev[1] = cw_now[1];
            rw_prev[0] = rw_now[0]; rw_prev[1] = rw_now[1];
            dw_prev[0] = dw_now[0]; dw_prev[1] = dw_now[1];
            if (chorus_on) {
                chorus_tick(in_l, in_r, &cw_now[0], &cw_now[1]);
                in_l = cw_now[0] * cmix + in_l * cdry;
                in_r = cw_now[1] * cmix + in_r * cdry;
            }
            if (delay_on) {                                /* chorus -> delay -> reverb */
                delay_tick(&ds, in_l, in_r, &dw_now[0], &dw_now[1]);
                in_l = in_l * ddry + dw_now[0] * dwet;
                in_r = in_r * ddry + dw_now[1] * dwet;
            }
            if (reverb_on) reverb_tick(in_l, in_r, &rw_now[0], &rw_now[1]);
        }
        float t = (float)(dec + 1u) * inv_n;               /* interpolate the wet signals */
        float x = l[i], y = r[i];
        if (chorus_on) {
            x = (cw_prev[0] + t * (cw_now[0] - cw_prev[0])) * cmix + x * cdry;
            y = (cw_prev[1] + t * (cw_now[1] - cw_prev[1])) * cmix + y * cdry;
        }
        if (delay_on) {
            x = x * ddry + (dw_prev[0] + t * (dw_now[0] - dw_prev[0])) * dwet;
            y = y * ddry + (dw_prev[1] + t * (dw_now[1] - dw_prev[1])) * dwet;
        }
        if (reverb_on) {
            x = x * rdry + (rw_prev[0] + t * (rw_now[0] - rw_prev[0])) * rwet;
            y = y * rdry + (rw_prev[1] + t * (rw_now[1] - rw_prev[1])) * rwet;
        }
        l[i] = x;
        r[i] = y;
    }
}
