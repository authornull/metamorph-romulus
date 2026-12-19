#include "filter.h"
#include "mathx.h"
#include "victor_dev.h"

/* Topologies, all stable under fast modulation:
 *   LP12 / BP / HP / NOTCH: the zero-delay-feedback state-variable filter
 *     (Zavalishin, "The Art of VA Filter Design"), 12 dB/oct, clean;
 *   LADDER: a 4-pole transistor-ladder model (24 dB/oct), ZDF, with the
 *     drive's saturation inside the feedback loop, and some passband gain back
 *     as resonance rises (the ladder thins out);
 *   FORMANT: three parallel band-pass SVFs (vowel-like peaks at 1 : 1.9 : 3.6
 *     of CUTOFF at SPREAD 50%, merged at 0%, twice as wide in octaves at
 *     100%), RESONANCE sets their sharpness;
 *   COMB: a feedback comb tuned to CUTOFF (delay = 1 / cutoff, 40 Hz and up),
 *     RESONANCE = feedback, SPREAD = damping (a low-pass in the loop);
 *   PHASER: six first-order all-pass stages around CUTOFF, spaced by SPREAD,
 *     with feedback (RESONANCE), mixed 50/50 with the input (notches).
 * Cost at 134 kHz, both channels: SVF ~1.5 %, ladder ~4 %, formant ~4.5 %,
 * comb ~2 %, phaser ~4 % CPU, only while TYPE is not OFF. */

typedef struct { float s1, s2; } svf_state;
typedef struct { float s[4]; } ladder_state;

static svf_state svf[2], fmt[2][3];
static ladder_state lad[2];
static float ap[2][6], ph_fb[2], comb_lp[2];
static float g_prev = -1.0f;

#define COMB_LEN 4096u                             /* 40 Hz at 134 kHz needs 3360 */
static int16_t comb_buf[2][COMB_LEN] VICTOR_DMA;   /* SRAM1 (the other RAMs are full), +-2 full scale */
#define COMB_SCALE 16383.0f
static unsigned comb_w;

/* Soft saturation, unity slope at 0, approaching +-1 (rational tanh). */
static inline float sat(float x)
{
    x = clampf(x, -3.0f, 3.0f);
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

/* tan(pi f / fs), the prewarped integrator gain. */
static inline float prewarp(float hz, float rate)
{
    float p = clampf(hz, 16.0f, 0.42f * rate) / rate * 0.5f;
    return sin2pi(p) / sin2pi(p + 0.25f);
}

void filter_reset(void)
{
    for (int c = 0; c < 2; ++c) {
        svf[c].s1 = svf[c].s2 = 0.0f;
        for (int k = 0; k < 3; ++k) fmt[c][k].s1 = fmt[c][k].s2 = 0.0f;
        for (int k = 0; k < 4; ++k) lad[c].s[k] = 0.0f;
        for (int k = 0; k < 6; ++k) ap[c][k] = 0.0f;
        ph_fb[c] = comb_lp[c] = 0.0f;
        for (unsigned i = 0; i < COMB_LEN; ++i) comb_buf[c][i] = 0;
    }
    comb_w = 0;
    g_prev = -1.0f;
}

static void run_svf(svf_state *st, int type, float *x, unsigned n, float g0, float g1, float k, float pre)
{
    float s1 = st->s1, s2 = st->s2, dg = (g1 - g0) / (float)n, g = g0;
    for (unsigned i = 0; i < n; ++i) {
        g += dg;
        float a1 = 1.0f / (1.0f + g * (g + k));
        float in = pre > 1.0f ? sat(x[i] * pre) : x[i];
        float hp = (in - (g + k) * s1 - s2) * a1;
        float v1 = g * hp, bp = v1 + s1;
        s1 = bp + v1;
        float v2 = g * bp, lp = v2 + s2;
        s2 = lp + v2;
        x[i] = type == FILTER_LP12 ? lp : type == FILTER_BP ? bp : type == FILTER_HP ? hp : lp + hp;
    }
    st->s1 = s1; st->s2 = s2;
}

static void run_ladder(ladder_state *st, float *x, unsigned n, float g0, float g1, float k, float pre, float makeup)
{
    float s0 = st->s[0], s1 = st->s[1], s2 = st->s[2], s3 = st->s[3];
    float dg = (g1 - g0) / (float)n, gg = g0;
    for (unsigned i = 0; i < n; ++i) {
        gg += dg;
        float G = gg / (1.0f + gg), G2 = G * G, G3 = G2 * G, G4 = G2 * G2;
        /* Feedback estimate from the stage states (linear ZDF solution). */
        float S = (G3 * s0 + G2 * s1 + G * s2 + s3) / (1.0f + gg);
        float u = sat((x[i] * pre - k * S) / (1.0f + k * G4));
        float v = (u - s0) * G, y0 = v + s0; s0 = y0 + v;
        v = (y0 - s1) * G; float y1 = v + s1; s1 = y1 + v;
        v = (y1 - s2) * G; float y2 = v + s2; s2 = y2 + v;
        v = (y2 - s3) * G; float y3 = v + s3; s3 = y3 + v;
        x[i] = y3 * makeup;
    }
    st->s[0] = s0; st->s[1] = s1; st->s[2] = s2; st->s[3] = s3;
}

/* Three band-pass peaks, summed with falling gains (per block coefficients). */
static void run_formant(svf_state *st, float *x, unsigned n, const float *g, float k, float pre)
{
    static const float gain[3] = {1.0f, 0.7f, 0.45f};
    float a1[3];
    for (int f = 0; f < 3; ++f) a1[f] = 1.0f / (1.0f + g[f] * (g[f] + k));
    float norm = 1.2f * k;                            /* a BP's peak gain is ~1/k: peaks stay level */
    for (unsigned i = 0; i < n; ++i) {
        float in = pre > 1.0f ? sat(x[i] * pre) : x[i], y = 0.0f;
        for (int f = 0; f < 3; ++f) {
            float hp = (in - (g[f] + k) * st[f].s1 - st[f].s2) * a1[f];
            float v1 = g[f] * hp, bp = v1 + st[f].s1;
            st[f].s1 = bp + v1;
            float v2 = g[f] * bp;
            st[f].s2 = v2 + st[f].s2 + v2;
            y += gain[f] * bp;
        }
        x[i] = y * norm;
    }
}

static void run_comb(int c, float *x, unsigned n, float delay, float fb, float damp, float pre, unsigned w0)
{
    int16_t *buf = comb_buf[c];
    float lp = comb_lp[c];
    unsigned w = w0;
    for (unsigned i = 0; i < n; ++i) {
        float rp = (float)w - delay;
        if (rp < 0.0f) rp += (float)COMB_LEN;
        unsigned k0 = (unsigned)rp, k1 = (k0 + 1u) & (COMB_LEN - 1u);
        float frac = rp - (float)k0, d = ((float)buf[k0] + frac * (float)(buf[k1] - buf[k0])) * (1.0f / COMB_SCALE);
        lp += damp * (d - lp);                         /* damping in the loop */
        float in = pre > 1.0f ? sat(x[i] * pre) : x[i];
        float y = in + fb * sat(lp);
        buf[w] = (int16_t)(clampf(y, -1.99f, 1.99f) * COMB_SCALE);
        w = (w + 1u) & (COMB_LEN - 1u);
        x[i] = 0.5f * y;
    }
    comb_lp[c] = lp;
}

static void run_phaser(int c, float *x, unsigned n, const float *a, float fb, float pre)
{
    float *z = ap[c], f = ph_fb[c];
    for (unsigned i = 0; i < n; ++i) {
        float in = pre > 1.0f ? sat(x[i] * pre) : x[i];
        float v = in + fb * f;
        for (int k = 0; k < 6; ++k) {                  /* first-order all-pass: y = a v + z; z = v - a y */
            float y = a[k] * v + z[k];
            z[k] = v - a[k] * y;
            v = y;
        }
        f = sat(v);
        x[i] = 0.5f * (in + v);
    }
    ph_fb[c] = f;
}

void filter_process(const filter_settings *s, float *l, float *r, unsigned frames, float rate, int stereo)
{
    if (s->type <= FILTER_OFF || s->type >= FILTER_TYPES) { g_prev = -1.0f; return; }
    float fc = clampf(s->cutoff_hz, 16.0f, 0.42f * rate);
    float g = prewarp(fc, rate);
    float g0 = g_prev < 0.0f ? g : g_prev;             /* glide across the block: no zipper */
    g_prev = g;
    float res = clampf(s->resonance, 0.0f, 1.0f), spread = clampf(s->spread, 0.0f, 1.0f);
    float in_gain = clampf(s->input, 0.0f, 1.0f);           /* INPUT: attenuate before the filter */
    static float prev = 1.0f;                              /* ramp across the block: no zipper */
    if (in_gain < 1.0f || prev < 1.0f) {
        float step = (in_gain - prev) / (float)frames;
        for (unsigned i = 0; i < frames; ++i) {
            float gi = prev + step * (float)(i + 1);
            l[i] *= gi;
            if (stereo) r[i] *= gi;
        }
        prev = in_gain;
    }
    float pre = 1.0f + 9.0f * clampf(s->drive, 0.0f, 1.0f);
    int channels = stereo ? 2 : 1;
    float *ch[2] = {l, r};
    switch (s->type) {
    case FILTER_LADDER: {
        float k = 4.0f * res * 1.02f;                  /* just past 4: self-oscillates at the top */
        float makeup = (1.0f + 0.5f * k) / (pre > 1.0f ? 0.5f * (pre + 1.0f) : 1.0f);
        for (int c = 0; c < channels; ++c) run_ladder(&lad[c], ch[c], frames, g0, g, k, pre, makeup);
        break;
    }
    case FILTER_FORMANT: {
        /* Peaks at CUTOFF x ratio^(2 SPREAD): merged at 0, vowel-like at 50%. */
        static const float ratio[3] = {1.0f, 1.9f, 3.6f};
        float gf[3];
        for (int f = 0; f < 3; ++f) gf[f] = prewarp(fc * exp2f_fast(2.0f * spread * log2f_fast(ratio[f])), rate);
        float k = 1.4f - 1.32f * res;                  /* Q ~0.7 .. 12 */
        for (int c = 0; c < channels; ++c) run_formant(fmt[c], ch[c], frames, gf, k, pre);
        break;
    }
    case FILTER_COMB: {
        float delay = clampf(rate / clampf(fc, 40.0f, 0.42f * rate), 2.0f, (float)(COMB_LEN - 2u));
        float fb = 0.98f * res;
        float damp = 1.0f - 0.9f * spread;             /* loop low-pass: 1 = bright */
        unsigned w0 = comb_w;
        for (int c = 0; c < channels; ++c) run_comb(c, ch[c], frames, delay, fb, damp, pre, w0);
        comb_w = (w0 + frames) & (COMB_LEN - 1u);
        break;
    }
    case FILTER_PHASER: {
        /* Stage break frequencies spread around CUTOFF over +-SPREAD x 2 octaves. */
        float a[6];
        for (int k = 0; k < 6; ++k) {
            float t = prewarp(fc * exp2f_fast(spread * 2.0f * ((float)k - 2.5f) / 2.5f), rate);
            a[k] = (t - 1.0f) / (t + 1.0f);
        }
        float fb = 0.9f * res;
        for (int c = 0; c < channels; ++c) run_phaser(c, ch[c], frames, a, fb, pre);
        break;
    }
    default: {                                          /* LP12, BP, HP, NOTCH */
        float k = 2.0f - 2.0f * res;                    /* damping: 0 = self-oscillation */
        for (int c = 0; c < channels; ++c) run_svf(&svf[c], s->type, ch[c], frames, g0, g, k, pre);
        break;
    }
    }
    if (!stereo) for (unsigned i = 0; i < frames; ++i) r[i] = l[i];
}
