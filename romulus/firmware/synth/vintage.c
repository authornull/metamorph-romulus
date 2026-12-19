/* VINTAGE: the GM ROM through an old sampler's converters. Notes, layers,
 * velocity and SF2 envelopes as on MONOROM (WAVE A = INSTRUMENT); each layer
 * is read the way the machine read its sample memory: one word per
 * converter clock, quantised as it stored it (linear bits or 8-bit mu-law),
 * held until the next clock (no interpolation), then the machine's output
 * filter. Variable-clock machines (one clock per voice, its rate following
 * the pitch) keep their aliasing in tune; fixed-clock machines drop or repeat
 * words (aliasing that moves against the pitch).
 * TIMBRE = MACHINE (named steps), COLOR = DRIVE (into the converter, clipping
 * at full scale; 50 % = unity), X = RATE (converter clock x0.5 .. x2), Y = AGE
 * (upper half: hiss, wow and flutter). These are approximations of the
 * machines' converter chains, not measurements. */
#include "synth/model.h"
#include "synth/romcore.h"
#include "mathx.h"

typedef struct {
    const char *name;
    float rate;            /* converter clock, Hz */
    uint8_t bits, mulaw, varclock;
    float lpf, hpf;        /* output filter corners, Hz (0 = none) */
} machine;

#define MACHINES 7
static const machine machines[MACHINES] = {
    {"MPC60",       40000.0f, 12, 0, 0, 16000.0f, 0.0f},
    {"SP-1200",     26040.0f, 12, 0, 0, 13000.0f, 0.0f},
    {"EMULATOR II", 27700.0f,  8, 1, 0, 11000.0f, 0.0f},
    {"FAIRLIGHT",   30200.0f,  8, 0, 1, 10000.0f, 0.0f},
    {"MIRAGE",      33000.0f,  8, 0, 1,  7000.0f, 0.0f},
    {"PC 11K",      11025.0f,  8, 0, 0,  5000.0f, 0.0f},
    {"PHONE 8K",     8000.0f,  8, 1, 0,  3400.0f, 300.0f},
};
static const char *const machine_names[MACHINES] = {"MPC60", "SP-1200", "EMULATOR II", "FAIRLIGHT", "MIRAGE", "PC 11K", "PHONE 8K"};

typedef struct {
    layer l[LAYERS];
    float clk[LAYERS], held[LAYERS];
    int n;
    float fade, fade_rate;
    uint8_t active, released;
} vnote;

static vnote notes[2];
static int cur;
static float lp1, lp2, hp_x, hp_y, wow, tone_lp;
static uint32_t rng = 0x9e3779b9u;

static void reset(void)
{
    notes[0].active = notes[1].active = 0;
    lp1 = lp2 = hp_x = hp_y = wow = tone_lp = 0.0f;
}

static float noise(void)
{
    rng = rng * 1664525u + 1013904223u;
    return (float)(int32_t)rng * (1.0f / 2147483648.0f);
}

/* The machine's storage: clip, then quantise (linear bits or 8-bit mu-law). */
static float store(const machine *m, float v)
{
    v = clampf(v, -1.0f, 1.0f);
    if (m->mulaw) {
        float a = fabsf_fast(v), c = log2f_fast(1.0f + 255.0f * a) * (1.0f / 8.0f);   /* 0..1 */
        c = (float)(int)(c * 127.0f + 0.5f) * (1.0f / 127.0f);
        a = (exp2f_fast(c * 8.0f) - 1.0f) * (1.0f / 255.0f);
        return v < 0.0f ? -a : a;
    }
    float q = (float)(1 << (m->bits - 1));
    return (float)(int32_t)(v * q + (v < 0.0f ? -0.5f : 0.5f)) / q;
}

static void render(const model_frame *f, float *out, unsigned frames)
{
    if (rom_silent(out, frames)) return;
    float sr = f->sample_rate, note = rom_note_number(f->freq_hz), dt = (float)frames / sr;
    const machine *m = &machines[(int)(clampf(f->timbre, 0.0f, 1.0f) * (float)(MACHINES - 1) + 0.5f)];
    float drive = exp2f_fast((clampf(f->color, 0.0f, 1.0f) - 0.5f) * 4.0f) * (1.0f / 32768.0f);
    float rate = m->rate * exp2f_fast(clampf(f->x, -1.0f, 1.0f));
    float age = f->y > 0.0f ? clampf(f->y, 0.0f, 1.0f) : 0.0f;
    if (f->gate_rising) {
        const rom_zone *zs[LAYERS];
        int n = rombank_find(f->wave_value[0], rom_key_of(note), f->velocity, zs, rom_layer_cap());
        if (n) {
            if (notes[cur].active) notes[cur].fade_rate = -1.0f / 0.004f;
            cur ^= 1;
            vnote *v = &notes[cur];
            v->n = n;
            for (int i = 0; i < n; ++i) { rom_layer_start(&v->l[i], zs[i], 0, f->velocity, 1); v->clk[i] = 1.0f; v->held[i] = 0.0f; }
            v->fade = 1.0f;
            v->fade_rate = 0.0f;
            v->active = 1;
            v->released = 0;
        }
    }
    if (!f->gate_high)
        for (int k = 0; k < 2; ++k)
            if (notes[k].active && !notes[k].released)
                notes[k].released = (uint8_t)rom_release_layers(notes[k].l, notes[k].n);
    /* Wow and flutter: a slow drift of the clocks. */
    wow += dt * 0.7f;
    if (wow >= 1.0f) wow -= 1.0f;
    float flutter = 1.0f + age * (0.006f * sin2pi(wow) + 0.002f * sin2pi(wow * 9.0f));
    float acc[frames];
    for (unsigned i = 0; i < frames; ++i) acc[i] = 0.0f;
    for (int k = 0; k < 2; ++k) {
        vnote *v = &notes[k];
        if (!v->active) continue;
        float f0 = v->fade, f1 = clampf(v->fade + v->fade_rate * dt, 0.0f, 1.0f);
        int alive = 0;
        for (int j = 0; j < v->n; ++j) {
            layer *L = &v->l[j];
            if (L->stage == ST_DONE) continue;
            const rom_zone *z = L->z;
            float a0 = L->amp, a1 = rom_layer_env(L, dt, 1.0f, 1.0f);
            float inc = rom_layer_inc(L, note, sr) * flutter;     /* source samples per output sample */
            /* Converter clocks per output sample, and source words per clock. */
            float clock = m->varclock ? rate * inc * sr / (float)z->rate : rate;
            float tick = clock / sr * flutter, step = inc * sr / clock;
            float g = a0 * L->gain * 32768.0f * f0, dg = (a1 * L->gain * 32768.0f * f1 - g) / (float)frames;
            int loop = z->mode == 1 || (z->mode == 3 && !v->released);
            for (unsigned i = 0; i < frames && L->stage != ST_DONE; ++i) {
                v->clk[j] += tick;
                if (v->clk[j] >= 1.0f) {                    /* a converter clock: next word */
                    v->clk[j] -= (float)(int)v->clk[j];
                    v->held[j] = store(m, stream_at(&L->head[0], L->base + L->pos) * drive);
                    L->frac += step;
                    uint32_t s = (uint32_t)L->frac;
                    L->pos += s;
                    L->frac -= (float)s;
                    if (loop) { while (L->pos >= z->loop_end) L->pos -= z->loop_end - z->loop_start; }
                    else if (L->pos + 1u >= z->length) L->stage = ST_DONE;
                }
                acc[i] += v->held[j] * g;
                g += dg;
            }
            alive |= L->stage != ST_DONE;
        }
        v->fade = f1;
        if (!alive || (v->fade_rate < 0.0f && f1 <= 0.0f)) v->active = 0;
    }
    /* Output filter: two one-pole low-passes (and the phone's high-pass), hiss. */
    float k1 = clampf(6.2831853f * m->lpf / sr, 0.0f, 1.0f);
    float kh = m->hpf > 0.0f ? 6.2831853f * m->hpf / sr : 0.0f;
    for (unsigned i = 0; i < frames; ++i) {
        float x = acc[i] + age * 0.004f * noise();
        lp1 += k1 * (x - lp1);
        lp2 += k1 * (lp1 - lp2);
        x = lp2;
        if (kh > 0.0f) { float y = x - hp_x + (1.0f - kh) * hp_y; hp_x = x; hp_y = y; x = y; }
        acc[i] = x;
    }
    rom_tone(&tone_lp, 0.5f, sr, acc, out, frames);
}

const model_desc model_vintage = {
    "VINTAGE", reset, render, {"MACHINE", "DRIVE", "RATE", "AGE"}, {"INSTRUMENT", 0, 0, 0},
    rombank_names, ROM_PROGRAMS, 0, 0, 0, machine_names, MACHINES,
};
