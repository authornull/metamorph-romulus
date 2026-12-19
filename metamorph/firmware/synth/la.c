/* LA: Linear Arithmetic synthesis in the manner of the Roland D-5 / D-10 /
 * D-50 family (an independent implementation of the published structure;
 * tones are original, built with the D-50's techniques, not copied patches).
 *
 * A tone is four partials in two pairs. A partial is a PCM sample (one-shot
 * attack or loop) or a synth partial (band-limited saw or pulse into a
 * resonant TVF with its own envelope), with its own TVA envelope and pitch
 * offset. All partials start together on the gate; each pair is combined by
 * its structure (mix, ring, or partial 1 + ring). What makes the sounds
 * believable is tone-level construction, as on the D-50:
 *   - a delayed vibrato LFO that fades in on held notes,
 *   - a pitch envelope (a small scoop onto the note at the attack),
 *   - a per-tone stereo chorus (part of every D-50 tone),
 *   - PCM attacks over a looped or synthesized body, crossfaded by envelopes.
 * Reverb is global, as on the D-50: the FX page.
 *
 * Samples come from the module's sample area (la_samples.c); without them
 * PCM partials are silent and the synth partials still play.
 *
 *   WAVE A = TONE.
 *   TIMBRE = BRIGHT: TVF cutoff of synth partials, tone of PCM partials.
 *   COLOR  = ATTACK: level of the one-shot (attack) partials, 0 .. 2x.
 *   X      = VIBRATO: depth, -1 .. +1 = none .. 2x the tone's.
 *   Y      = CHORUS: amount (down) .. ring modulation of each pair (up).
 * Stereo: MIX OUT / AUDIO MAIN = left of the chorus, AUDIO AUX = right. */
#include "synth/model.h"
#include "la_samples.h"
#include "mathx.h"

enum { OFF, PCM, SAW, PULSE };
enum { MIX, RING, P1_RING };
/* Sample table order (LA.SOUNDS in docs/images.js). */
enum { S_BREATH, S_CONTRABASS, S_CELLO, S_VIOLIN_BOW, S_VIOLINS, S_PIZZ,
       S_CELLO_LOOP, S_VIOLIN_LOOP, S_AAH, S_OOH, S_MALE1, S_MALE2 };

typedef struct {
    uint8_t kind, sample;
    float level, coarse, cents;          /* level 0..1, octaves, cents */
    float a, d, s, r;                    /* TVA: s, s, 0..1, s */
    float cutoff, reso, fenv, fdecay;    /* TVF (synth): Hz at C4, 0..1, octaves of env, s */
} partial_def;

typedef struct {
    const char *name;
    uint8_t structure[2];
    float vib_rate, vib_cents, vib_delay, vib_fade;   /* Hz, cents, s, s */
    float pitch_env_cents, pitch_env_time;            /* start offset, s to settle */
    float chorus_rate, chorus_depth, chorus_mix;      /* Hz, 0..1, 0..1 */
    partial_def p[4];
} la_tone;

/* Partial helpers. One-shot attacks: no sustain. Loops: the body. */
#define ATK(smp, lvl, dec) {PCM, smp, lvl, 0, 0, 0.002f, dec, 0.0f, 0.25f, 0, 0, 0, 0}
#define LOOP(smp, lvl, c, att, sus, rel) {PCM, smp, lvl, 0, c, att, 1.2f, sus, rel, 0, 0, 0, 0}
#define SYN(k, lvl, oct, c, att, dec, sus, rel, fc, q, fe, fd) {k, 0, lvl, oct, c, att, dec, sus, rel, fc, q, fe, fd}
#define NONE {OFF}

static const la_tone tones[] = {
    /* Ensemble: bow noise over a slow-swelling pair of detuned saws, the
       violin loop adding grain; wide chorus. */
    {"STRINGS", {MIX, MIX}, 5.3f, 9.0f, 0.45f, 0.6f, -12.0f, 0.12f, 0.55f, 0.7f, 0.55f,
     {ATK(S_VIOLIN_BOW, 0.45f, 0.4f), LOOP(S_VIOLIN_LOOP, 0.35f, 0, 0.25f, 0.8f, 0.5f),
      SYN(SAW, 0.32f, 0, 6, 0.35f, 1.5f, 0.85f, 0.55f, 2200, 0.12f, 0.4f, 0.8f),
      SYN(SAW, 0.32f, 0, -6, 0.38f, 1.5f, 0.85f, 0.55f, 2200, 0.12f, 0.4f, 0.8f)}},
    /* Solo violin: bow attack straight into the violin loop; a stronger,
       later vibrato and a small scoop. */
    {"SOLO VIOLIN", {MIX, MIX}, 5.7f, 16.0f, 0.3f, 0.35f, -25.0f, 0.1f, 0.3f, 0.35f, 0.25f,
     {ATK(S_VIOLIN_BOW, 0.7f, 0.35f), LOOP(S_VIOLIN_LOOP, 0.8f, 0, 0.05f, 0.9f, 0.3f),
      SYN(SAW, 0.12f, 0, 0, 0.08f, 1.0f, 0.7f, 0.3f, 3200, 0.1f, 0.3f, 0.5f), NONE}},
    {"SOLO CELLO", {MIX, MIX}, 5.0f, 14.0f, 0.35f, 0.4f, -20.0f, 0.12f, 0.3f, 0.35f, 0.25f,
     {ATK(S_CELLO, 0.85f, 0.4f), LOOP(S_CELLO_LOOP, 0.8f, 0, 0.05f, 0.9f, 0.35f),
      SYN(SAW, 0.12f, 0, 0, 0.1f, 1.0f, 0.7f, 0.35f, 1300, 0.12f, 0.4f, 0.4f), NONE}},
    {"CONTRABASS", {MIX, MIX}, 4.6f, 9.0f, 0.45f, 0.5f, -15.0f, 0.1f, 0.25f, 0.3f, 0.2f,
     {ATK(S_CONTRABASS, 1.0f, 0.5f), LOOP(S_CELLO_LOOP, 0.65f, 0, 0.04f, 0.85f, 0.3f), NONE, NONE}},
    {"PIZZICATO", {MIX, MIX}, 5.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.01f, 0.4f, 0.4f, 0.35f,
     {{PCM, S_PIZZ, 1.0f, 0, 0, 0.001f, 0.7f, 0.0f, 0.35f, 0, 0, 0, 0},
      SYN(SAW, 0.12f, 0, 0, 0.001f, 0.18f, 0.0f, 0.15f, 1600, 0.2f, 1.5f, 0.08f), NONE, NONE}},
    /* Choirs: a breath onset, two or three detuned vowel loops swelling in,
       gentle vibrato, plenty of chorus. */
    {"AAH CHOIR", {MIX, MIX}, 5.0f, 8.0f, 0.4f, 0.8f, -10.0f, 0.15f, 0.45f, 0.75f, 0.55f,
     {ATK(S_BREATH, 0.3f, 0.5f), LOOP(S_AAH, 0.7f, 0, 0.22f, 0.9f, 0.8f),
      LOOP(S_AAH, 0.5f, 11, 0.28f, 0.9f, 0.8f), LOOP(S_OOH, 0.25f, -9, 0.35f, 0.9f, 0.8f)}},
    {"OOH CHOIR", {MIX, MIX}, 4.8f, 8.0f, 0.4f, 0.8f, -10.0f, 0.15f, 0.45f, 0.75f, 0.55f,
     {ATK(S_BREATH, 0.22f, 0.5f), LOOP(S_OOH, 0.7f, 0, 0.22f, 0.9f, 0.8f),
      LOOP(S_OOH, 0.5f, 10, 0.28f, 0.9f, 0.8f), LOOP(S_AAH, 0.25f, -9, 0.35f, 0.9f, 0.8f)}},
    {"MALE CHOIR", {MIX, MIX}, 4.6f, 9.0f, 0.4f, 0.8f, -12.0f, 0.15f, 0.4f, 0.7f, 0.5f,
     {ATK(S_BREATH, 0.3f, 0.5f), LOOP(S_MALE1, 0.7f, 0, 0.2f, 0.9f, 0.7f),
      LOOP(S_MALE2, 0.55f, 8, 0.25f, 0.9f, 0.7f), LOOP(S_MALE1, 0.3f, -8, 0.3f, 0.9f, 0.7f)}},
    /* A D-50 style pad: violins attack, string loop and choir, slow saws. */
    {"STRING CHOIR", {MIX, MIX}, 5.1f, 8.0f, 0.5f, 0.8f, -10.0f, 0.15f, 0.5f, 0.75f, 0.55f,
     {ATK(S_VIOLINS, 0.4f, 0.4f), LOOP(S_VIOLIN_LOOP, 0.45f, 0, 0.3f, 0.85f, 0.7f),
      LOOP(S_AAH, 0.5f, 6, 0.4f, 0.9f, 0.9f), SYN(SAW, 0.2f, 0, -6, 0.6f, 1.5f, 0.85f, 0.8f, 1800, 0.1f, 0.3f, 0.8f)}},
    {"BREATH PAD", {MIX, MIX}, 4.8f, 6.0f, 0.6f, 1.0f, 0.0f, 0.1f, 0.5f, 0.8f, 0.6f,
     {ATK(S_BREATH, 0.55f, 0.7f), SYN(SAW, 0.3f, 0, 7, 0.7f, 1.5f, 0.85f, 1.0f, 1100, 0.2f, 0.8f, 1.0f),
      SYN(SAW, 0.3f, 0, -7, 0.8f, 1.5f, 0.85f, 1.0f, 1100, 0.2f, 0.8f, 1.0f), LOOP(S_AAH, 0.3f, 0, 0.6f, 0.9f, 1.0f)}},
    /* Digital LA: ring-modulated pulse and saw over a violin chiff. */
    {"RING BELLS", {P1_RING, MIX}, 5.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.01f, 0.4f, 0.5f, 0.4f,
     {SYN(PULSE, 0.6f, 1, 0, 0.001f, 1.4f, 0.0f, 1.0f, 6000, 0.1f, 0.0f, 1.0f),
      SYN(SAW, 0.6f, 2, 37, 0.001f, 0.9f, 0.0f, 0.8f, 6000, 0.1f, 0.0f, 1.0f),
      ATK(S_VIOLINS, 0.3f, 0.3f), SYN(SAW, 0.2f, 0, 0, 0.01f, 2.0f, 0.2f, 1.2f, 2000, 0.1f, 1.0f, 0.4f)}},
};
#define TONES ((int)(sizeof tones / sizeof tones[0]))

static const char *const tone_names[] = {"STRINGS", "SOLO VIOLIN", "SOLO CELLO", "CONTRABASS", "PIZZICATO",
                                         "AAH CHOIR", "OOH CHOIR", "MALE CHOIR", "STRING CHOIR", "BREATH PAD",
                                         "RING BELLS"};

typedef enum { E_IDLE, E_ATTACK, E_DECAY, E_RELEASE } env_stage_t;

typedef struct {
    env_stage_t stage;
    float env, fenv_level;
    double pos;                 /* PCM position, samples at 32 kHz */
    float phase;                /* synth oscillator */
    float lp, bp;               /* TVF state (PCM tone low-pass in lp) */
} partial_state;

static partial_state ps[4];
static int gate_was, tone_now = -1;
static float note_time, vib_phase;

/* Per-tone stereo chorus: two delay taps modulated in quadrature. */
#define CHO_LEN 4096u
static float cho_buf[CHO_LEN];
static unsigned cho_w;
static float cho_phase;

static void reset(void)
{
    for (int k = 0; k < 4; ++k) ps[k] = (partial_state){E_IDLE, 0, 0, 0, 0, 0, 0};
    for (unsigned i = 0; i < CHO_LEN; ++i) cho_buf[i] = 0.0f;
    gate_was = 0;
    tone_now = -1;
    note_time = vib_phase = cho_phase = 0.0f;
    cho_w = 0;
}

static float blep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

/* One block of one partial, added into buf. pitch_mul: tone-level vibrato and
   pitch envelope as a frequency ratio for this block. */
static void render_partial(const partial_def *d, partial_state *s, const model_frame *f, float *buf,
                           unsigned frames, float bright, float attack_gain, float pitch_mul)
{
    if (d->kind == OFF || s->stage == E_IDLE) return;
    float dt = (float)frames / f->sample_rate;
    float env0 = s->env;
    switch (s->stage) {
    case E_ATTACK:
        s->env += dt / (d->a > 1e-4f ? d->a : 1e-4f);
        if (s->env >= 1.0f) { s->env = 1.0f; s->stage = E_DECAY; }
        break;
    case E_DECAY: {
        float k = dt / (d->d > 1e-4f ? d->d : 1e-4f);
        s->env += (d->s - s->env) * (k > 1.0f ? 1.0f : k);
        if (d->s <= 0.0f && s->env < 1e-4f) s->stage = E_IDLE;
        break;
    }
    case E_RELEASE: {
        float k = dt / (d->r > 1e-4f ? d->r : 1e-4f);
        s->env -= s->env * (k > 1.0f ? 1.0f : k);
        if (s->env < 1e-4f) { s->env = 0.0f; s->stage = E_IDLE; }
        break;
    }
    default: break;
    }
    int one_shot = d->kind == PCM && d->s <= 0.0f;
    float level = d->level * (one_shot ? attack_gain : 1.0f);
    float freq = f->freq_hz * pitch_mul * exp2f_fast(d->coarse + d->cents * (1.0f / 1200.0f));
    float e_step = (s->env - env0) / (float)frames, e = env0;

    if (d->kind == PCM) {
        const la_sample *smp = la_sample_get(d->sample);
        if (!smp) return;
        double inc = (double)(freq / smp->root_hz * (LA_SAMPLE_RATE / f->sample_rate));
        float k = clampf(0.08f + 0.92f * bright, 0.03f, 1.0f);         /* PCM tone: one-pole low-pass */
        for (unsigned i = 0; i < frames; ++i) {
            e += e_step;
            if (s->pos >= (double)smp->length) {
                if (!smp->loop) { s->stage = E_IDLE; break; }
                s->pos -= (double)smp->length * (double)(uint32_t)(s->pos / (double)smp->length);
            }
            uint32_t i0 = (uint32_t)s->pos, i1 = i0 + 1u;
            if (i1 >= smp->length) i1 = smp->loop ? 0u : i0;
            float fr = (float)(s->pos - (double)i0);
            float v = ((float)smp->data[i0] + fr * (float)(smp->data[i1] - smp->data[i0])) * (1.0f / 32768.0f);
            s->lp += k * (v - s->lp);
            buf[i] += s->lp * e * level;
            s->pos += inc;
        }
        return;
    }
    /* Synth partial: band-limited saw or pulse into a TPT SVF (stable). */
    float inc = clampf(freq / f->sample_rate, 0.0f, 0.45f);
    s->fenv_level -= s->fenv_level * clampf(dt / (d->fdecay > 1e-3f ? d->fdecay : 1e-3f), 0.0f, 1.0f);
    float fc = d->cutoff * exp2f_fast(clampf((bright - 0.5f) * 4.0f + d->fenv * s->fenv_level, -6.0f, 6.0f))
             * exp2f_fast(clampf(log2f_fast(f->freq_hz / 261.6f) * 0.5f, -3.0f, 3.0f));   /* half key-follow */
    float wd = clampf(fc / f->sample_rate, 1e-5f, 0.45f) * 0.5f;
    float g = sin2pi(wd) / sin2pi(wd + 0.25f);
    float kq = 2.0f - 1.8f * clampf(d->reso, 0.0f, 1.0f);
    float a1 = 1.0f / (1.0f + g * (g + kq)), a2 = g * a1, a3 = g * a2;
    for (unsigned i = 0; i < frames; ++i) {
        e += e_step;
        float x;
        if (d->kind == SAW) {
            x = 2.0f * s->phase - 1.0f - blep(s->phase, inc);
        } else {
            float t2 = s->phase + 0.5f;
            if (t2 >= 1.0f) t2 -= 1.0f;
            x = (s->phase < 0.5f ? 1.0f : -1.0f) + blep(s->phase, inc) - blep(t2, inc);
        }
        s->phase += inc;
        if (s->phase >= 1.0f) s->phase -= 1.0f;
        float v3 = x - s->bp;                       /* s->lp = ic1, s->bp = ic2 */
        float v1 = a1 * s->lp + a2 * v3;
        float v2 = s->bp + a2 * s->lp + a3 * v3;
        s->lp = 2.0f * v1 - s->lp;
        s->bp = 2.0f * v2 - s->bp;
        buf[i] += clampf(v2, -2.0f, 2.0f) * e * level;
    }
}

static void render(const model_frame *f, float *out, unsigned frames)
{
    int t = f->wave_value[0];
    if (t < 0 || t >= TONES) t = 0;
    const la_tone *tone = &tones[t];
    if (t != tone_now) { reset(); tone_now = t; }
    int gate = f->gate_high || f->gate_rising;
    if (f->gate_rising) {
        for (int k = 0; k < 4; ++k) {
            ps[k].stage = E_ATTACK;
            ps[k].pos = 0.0;
            ps[k].fenv_level = 1.0f;
            if (tone->p[k].kind == PCM) ps[k].env = 0.0f;
        }
        note_time = 0.0f;
    } else if (!gate && gate_was) {
        for (int k = 0; k < 4; ++k) if (ps[k].stage != E_IDLE) ps[k].stage = E_RELEASE;
    }
    gate_was = gate;

    float dt = (float)frames / f->sample_rate;
    note_time += dt;
    /* Tone-level pitch: delayed vibrato fading in, and the attack scoop. */
    float vib_amount = clampf((note_time - tone->vib_delay) / (tone->vib_fade > 0.01f ? tone->vib_fade : 0.01f), 0.0f, 1.0f);
    float vib_scale = 1.0f + clampf(f->x, -1.0f, 1.0f);              /* X: none .. 2x */
    vib_phase += tone->vib_rate * dt;
    if (vib_phase >= 1.0f) vib_phase -= 1.0f;
    float cents = tone->vib_cents * vib_scale * vib_amount * sin2pi(vib_phase);
    if (tone->pitch_env_time > 0.0f && note_time < tone->pitch_env_time * 4.0f)
        cents += tone->pitch_env_cents * exp2f_fast(-note_time / tone->pitch_env_time * 1.4427f);
    float pitch_mul = exp2f_fast(cents * (1.0f / 1200.0f));

    float bright = clampf(f->timbre, 0.0f, 1.0f);
    float attack_gain = 2.0f * clampf(f->color, 0.0f, 1.0f);
    float y = clampf(f->y, -1.0f, 1.0f), ring = y > 0.0f ? y : 0.0f;
    float chorus_mix = clampf(tone->chorus_mix + (y < 0.0f ? -y * 0.5f : 0.0f), 0.0f, 1.0f);
    static float pa[64], pb[64];
    unsigned n = frames > 64u ? 64u : frames;          /* the engine renders 64-frame blocks */
    for (unsigned i = 0; i < n; ++i) out[i] = 0.0f;
    for (int pair = 0; pair < 2; ++pair) {
        for (unsigned i = 0; i < n; ++i) pa[i] = pb[i] = 0.0f;
        render_partial(&tone->p[2 * pair], &ps[2 * pair], f, pa, n, bright, attack_gain, pitch_mul);
        render_partial(&tone->p[2 * pair + 1], &ps[2 * pair + 1], f, pb, n, bright, attack_gain, pitch_mul);
        uint8_t st = tone->structure[pair];
        for (unsigned i = 0; i < n; ++i) {
            float rm = 2.0f * pa[i] * pb[i];
            float v = st == RING ? rm : st == P1_RING ? pa[i] + rm : pa[i] + pb[i];
            out[i] += v + ring * (rm - v);
        }
    }
    /* Stereo chorus: taps at ~7 ms +- depth, LFOs in quadrature. */
    float sr = f->sample_rate;
    float base = 0.007f * sr, swing = 0.0035f * sr * clampf(tone->chorus_depth, 0.0f, 1.0f);
    float cinc = tone->chorus_rate / sr;
    for (unsigned i = 0; i < n; ++i) {
        float dry = 0.6f * out[i];
        cho_buf[cho_w & (CHO_LEN - 1u)] = dry;
        cho_phase += cinc;
        if (cho_phase >= 1.0f) cho_phase -= 1.0f;
        float taps[2];
        for (int c = 0; c < 2; ++c) {
            float dly = base + swing * sin2pi(cho_phase + 0.25f * (float)c);
            float rd = (float)cho_w - dly;
            while (rd < 0.0f) rd += (float)CHO_LEN;
            unsigned r0 = (unsigned)rd;
            float fr = rd - (float)r0;
            float a = cho_buf[r0 & (CHO_LEN - 1u)], b = cho_buf[(r0 + 1u) & (CHO_LEN - 1u)];
            taps[c] = a + fr * (b - a);
        }
        ++cho_w;
        float l = dry + chorus_mix * (taps[0] - dry * 0.5f);
        float r = dry + chorus_mix * (taps[1] - dry * 0.5f);
        out[i] = l / (1.0f + fabsf_fast(l) * 0.3f);
        if (f->aux) f->aux[i] = r / (1.0f + fabsf_fast(r) * 0.3f);
    }
}

const model_desc model_la = {"LA", reset, render, {"BRIGHT", "ATTACK", "VIBRATO", "CHORUS|RING"},
                             {"TONE", 0, 0, 0}, tone_names, TONES};
const char *la_tone_name(int t) { return t >= 0 && t < TONES ? tone_names[t] : "?"; }
