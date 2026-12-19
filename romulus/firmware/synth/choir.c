/* CHOIR: synthetic optical/tape choir, no sampled choir data.
 * VOWEL morphs OO/OH/AH/EH/EE; AIR adds breath; X spreads the singers;
 * Y varies the depth of the slow, modulated ensemble delay. LEVEL and its
 * modulation shape amplitude; this oscillator does not gate itself. */
#include "synth/model.h"
#include "mathx.h"

#define VOICES 4
#define DELAY 4096u
static float phase[VOICES], drift_phase[VOICES], chorus_phase;
/* SRAM1 is separate from the nearly full AXI SRAM stack region.
 * The NOLOAD region is explicitly cleared by reset(). */
static float delay_line[DELAY] __attribute__((section(".dma"), aligned(32)));
static unsigned write_pos;
static uint32_t rng;
static float x1, x2, y1[3], y2[3], breath_lp;

static void reset(void)
{
    for (unsigned i = 0; i < VOICES; ++i) {
        phase[i] = 0.173f * (float)i;
        drift_phase[i] = 0.227f * (float)i;
    }
    for (unsigned i = 0; i < DELAY; ++i) delay_line[i] = 0.0f;
    for (unsigned i = 0; i < 3; ++i) y1[i] = y2[i] = 0.0f;
    x1 = x2 = breath_lp = chorus_phase = 0.0f;
    write_pos = 0; rng = 0x6d2b79f5u;
}

/* polyBLEP suppresses the discontinuity of each glottal-like saw source. */
static inline float blep(float p, float dt)
{
    if (p < dt) { p /= dt; return p + p - p * p - 1.0f; }
    if (p > 1.0f - dt) { p = (p - 1.0f) / dt; return p * p + p + p + 1.0f; }
    return 0.0f;
}

static void render(const model_frame *f, float *out, unsigned frames)
{
    /* Approximate adult-vowel formants in Hz, with smooth interpolation. */
    static const float formants[5][3] = {
        {300,  870, 2240}, {500,  900, 2400}, {730, 1090, 2440},
        {530, 1840, 2480}, {270, 2290, 3010}
    };
    static const float bandwidth[3] = {95, 130, 190};
    static const float offsets[VOICES] = {-1.0f, -0.32f, 0.37f, 1.0f};
    static const float rates[VOICES] = {0.19f, 0.27f, 0.33f, 0.23f};
    float sr = f->sample_rate;
    float v = 4.0f * clampf(f->timbre, 0.0f, 1.0f);
    unsigned vi = (unsigned)v;
    if (vi > 3) vi = 3;
    float mix = v - (float)vi;
    float coeff[3], radius2[3], gain[3];
    for (unsigned j = 0; j < 3; ++j) {
        float hz = formants[vi][j] + mix * (formants[vi + 1][j] - formants[vi][j]);
        float r = exp2f_fast(-4.53236f * bandwidth[j] / sr);
        /* At low formant frequencies, a small cosine error shifts the
           resonance audibly. The small-angle polynomial is accurate here. */
        float angle = 6.2831853f * hz / sr, a2 = angle * angle;
        float cosine = 1.0f - 0.5f * a2 + (a2 * a2) / 24.0f;
        coeff[j] = 2.0f * r * cosine;
        radius2[j] = r * r;
        gain[j] = 1.0f - r;
    }
    float spread = 0.5f * (clampf(f->x, -1.0f, 1.0f) + 1.0f);
    float depth = 0.5f * (clampf(f->y, -1.0f, 1.0f) + 1.0f);
    float air = clampf(f->color, 0.0f, 1.0f);
    float base_dt = clampf(f->freq_hz / sr, 0.00001f, 0.12f);
    float inc[VOICES];
    for (unsigned j = 0; j < VOICES; ++j) {
        float cents = offsets[j] * (2.0f + 12.0f * spread) + 2.5f * sin2pi(drift_phase[j]);
        inc[j] = base_dt * exp2f_fast(cents / 1200.0f);
        drift_phase[j] += rates[j] * (float)frames / sr;
        if (drift_phase[j] >= 1.0f) drift_phase[j] -= 1.0f;
    }
    float chorus_inc = 0.31f / sr;
    for (unsigned i = 0; i < frames; ++i) {
        float source = 0.0f;
        for (unsigned j = 0; j < VOICES; ++j) {
            source += (2.0f * phase[j] - 1.0f - blep(phase[j], inc[j])) * 0.25f;
            phase[j] += inc[j];
            if (phase[j] >= 1.0f) phase[j] -= 1.0f;
        }
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        float n = (float)(rng >> 8) * (2.0f / 16777216.0f) - 1.0f;
        breath_lp += 0.12f * (n - breath_lp);
        source += air * 0.85f * breath_lp;
        float diff = source - x2;
        x2 = x1; x1 = source;
        float voice = 0.0f;
        for (unsigned j = 0; j < 3; ++j) {
            float y = gain[j] * diff + coeff[j] * y1[j] - radius2[j] * y2[j];
            y2[j] = y1[j]; y1[j] = y;
            voice += y * (j == 0 ? 1.0f : (j == 1 ? 0.72f : 0.42f));
        }
        /* A single modulated delay gives slow tape/optical ensemble smear. */
        float delay = clampf(sr * (0.008f + 0.0025f * depth * sin2pi(chorus_phase)), 1.0f, (float)(DELAY - 2));
        float read = (float)write_pos - delay;
        if (read < 0.0f) read += (float)DELAY;
        unsigned a = (unsigned)read;
        float frac = read - (float)a;
        float delayed = delay_line[a] + frac * (delay_line[(a + 1u) & (DELAY - 1u)] - delay_line[a]);
        delay_line[write_pos] = voice;
        write_pos = (write_pos + 1u) & (DELAY - 1u);
        chorus_phase += chorus_inc;
        if (chorus_phase >= 1.0f) chorus_phase -= 1.0f;
        out[i] = clampf(0.8f * (voice + (0.25f + 0.35f * depth) * delayed), -1.0f, 1.0f);
    }
}

const model_desc model_choir = {"CHOIR", reset, render, {"VOWEL", "AIR", "SPREAD", "SMEAR"}, {0, 0, 0, 0}, 0, 0, 0, 1};

