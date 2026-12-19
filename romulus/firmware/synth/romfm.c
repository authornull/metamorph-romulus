/* ROMFM: phase modulation of a sample's read position. The carrier is a GM
 * note (WAVE A = CARRIER: zones, loop and SF2 envelope as on MONOROM); its
 * playhead is pushed back and forth by a modulator at a ratio of the pitch,
 * through zero, so the sample itself is frequency-modulated.
 * TIMBRE = INDEX (0 .. 4 cycles of displacement), COLOR = RATIO
 * (0.5, 1, 1.5, 2, 3, 4, 5, 7), X = MOD WAVE (left half: a sine; towards the
 * right: WAVE B = MODULATOR, another sample playing at the ratio), Y =
 * FEEDBACK (upper half, on the sine). Gate / MIDI note-on starts a note,
 * gate low releases it. */
#include "synth/model.h"
#include "synth/romcore.h"
#include "mathx.h"

typedef struct {
    layer c, m;                    /* carrier (enveloped), modulator sample (free) */
    float fade, fade_rate;
    uint8_t active, released, has_m;
} fm_note;

/* The displaced read point swings around the playhead: a 32-chunk cache
   (direct mapped, 1024 samples) holds the whole swing, capped at +-256
   samples, with room for the playhead and loop wraps, so it is not refetched
   from flash every sample. */
#define WIDE 32u
typedef struct { uint32_t tag[WIDE]; int16_t buf[WIDE][CHUNK]; } wide_cache;
static wide_cache wide[2];

static inline float wide_at(wide_cache *w, uint32_t index)
{
    uint32_t chunk = index / CHUNK;
    unsigned k = chunk % WIDE;
    if (w->tag[k] != chunk) {
        if (!rom_fill_budget) return (float)w->buf[k][index % CHUNK];   /* over budget: stale */
        rom_fill_budget = rom_fill_budget - 1u;
        const volatile uint32_t *src = ROM_FLASH_WORDS(chunk * (2u * CHUNK));
        uint32_t *dst = (uint32_t *)(void *)w->buf[k];
        for (unsigned i = 0; i < CHUNK / 2u; ++i) dst[i] = src[i];
        w->tag[k] = chunk;
        rom_fills = rom_fills + 1u;
    }
    return (float)w->buf[k][index % CHUNK];
}

/* Cubic read at p (float, inside the zone), taps wrapped in the loop;
   linear under the CPU governor. */
static float wide_read(wide_cache *w, const rom_zone *z, float p, int loop)
{
    if (rom_cpu_shed) {
        uint32_t i0 = (uint32_t)p, i1 = i0 + 1u, ls0 = z->loop_start, le0 = z->loop_end;
        if (loop) { while (i1 >= le0) i1 -= le0 - ls0; }
        else if (i1 > z->length - 1u) i1 = z->length - 1u;
        float a = wide_at(w, z->addr / 2u + i0), b = wide_at(w, z->addr / 2u + i1);
        return a + (p - (float)i0) * (b - a);
    }
    uint32_t base = z->addr / 2u, last = z->length - 1u, ls = z->loop_start, le = z->loop_end;
    uint32_t i = (uint32_t)p;
    float fr = p - (float)i, v[4];
    for (int k = 0; k < 4; ++k) {
        int32_t j = (int32_t)i + k - 1;
        uint32_t u = j < 0 ? 0u : (uint32_t)j;
        if (loop) { while (u >= le) u -= le - ls; }
        else if (u > last) u = last;
        v[k] = wide_at(w, base + u);
    }
    float c1 = 0.5f * (v[2] - v[0]), c2 = v[0] - 2.5f * v[1] + 2.0f * v[2] - 0.5f * v[3], c3 = 0.5f * (v[3] - v[0]) + 1.5f * (v[1] - v[2]);
    return ((c3 * fr + c2) * fr + c1) * fr + v[1];
}

static fm_note notes[2];
static int cur;
static float mph, fb_prev, tone_lp;
static const float ratios[8] = {0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 5.0f, 7.0f};

static void reset(void)
{
    notes[0].active = notes[1].active = 0;
    mph = fb_prev = tone_lp = 0.0f;
}

static void start(const model_frame *f, float note, float ratio)
{
    const rom_zone *zs[1];
    if (!rombank_find(f->wave_value[0], rom_key_of(note), f->velocity, zs, 1)) return;
    if (notes[cur].active) notes[cur].fade_rate = -1.0f / 0.004f;
    cur ^= 1;
    fm_note *n = &notes[cur];
    rom_layer_start(&n->c, zs[0], 0, f->velocity, 1);
    for (unsigned k = 0; k < WIDE; ++k) wide[cur].tag[k] = 0xffffffffu;
    float mnote = note + 12.0f * log2f_fast(ratio);
    n->has_m = rombank_find(f->wave_value[1], rom_key_of(mnote), 127, zs, 1);
    if (n->has_m) rom_layer_start(&n->m, zs[0], 0, 127, 0);
    n->fade = 1.0f;
    n->fade_rate = 0.0f;
    n->active = 1;
    n->released = 0;
}

static void render(const model_frame *f, float *out, unsigned frames)
{
    if (rom_silent(out, frames)) return;
    float sr = f->sample_rate, note = rom_note_number(f->freq_hz), dt = (float)frames / sr;
    float ratio = ratios[(int)(clampf(f->color, 0.0f, 1.0f) * 7.0f + 0.5f)];
    float index = 4.0f * clampf(f->timbre, 0.0f, 1.0f);
    float sample_mix = f->x > 0.0f && !rom_cpu_shed ? clampf(f->x, 0.0f, 1.0f) : 0.0f;   /* governor: sine only */
    float fb = f->y > 0.0f ? 0.8f * f->y : 0.0f;
    if (f->gate_rising) start(f, note, ratio);
    if (!f->gate_high)
        for (int k = 0; k < 2; ++k)
            if (notes[k].active && !notes[k].released) notes[k].released = (uint8_t)rom_release_layers(&notes[k].c, 1);
    float acc[frames];
    for (unsigned i = 0; i < frames; ++i) acc[i] = 0.0f;
    float minc = f->freq_hz * ratio / sr;
    for (int k = 0; k < 2; ++k) {
        fm_note *n = &notes[k];
        if (!n->active) continue;
        layer *L = &n->c;
        const rom_zone *z = L->z;
        float a0 = L->amp, a1 = rom_layer_env(L, dt, 1.0f, 1.0f);
        float f0 = n->fade, f1 = clampf(n->fade + n->fade_rate * dt, 0.0f, 1.0f);
        float inc = rom_layer_inc(L, note, sr);
        float span = inc * sr / (f->freq_hz > 1.0f ? f->freq_hz : 1.0f);    /* source samples per cycle */
        float swing = index * span;
        float cap = rom_cpu_shed >= 2 ? 128.0f : 256.0f;                     /* stays inside the cache */
        if (swing > cap) swing = cap;
        float minc_s = n->has_m ? rom_layer_inc(&n->m, note + 12.0f * log2f_fast(ratio), sr) : 0.0f;
        int loop = z->mode == 1 || (z->mode == 3 && !n->released);
        uint32_t last = z->length - 1u, ls = z->loop_start, le = z->loop_end;
        float g = a0 * L->gain * f0, dg = (a1 * L->gain * f1 - g) / (float)frames;
        float ph = mph, fbp = fb_prev;
        for (unsigned i = 0; i < frames && L->stage != ST_DONE; ++i) {
            /* Modulator: sine with feedback, blended towards the sample. */
            float m = sin2pi(ph + fb * fbp);
            fbp = 0.5f * (fbp + m);
            if (sample_mix > 0.0f && n->has_m) {
                const rom_zone *mz = n->m.z;
                float sm = clampf(stream_cubic(&n->m.head[0], n->m.base, n->m.pos, n->m.frac, mz->length - 1u) * (1.0f / 16384.0f), -1.0f, 1.0f);
                m += sample_mix * (sm - m);
                n->m.frac += minc_s;
                uint32_t q = (uint32_t)n->m.frac;
                n->m.pos += q;
                n->m.frac -= (float)q;
                if (n->m.pos >= mz->loop_end || n->m.pos + 1u >= mz->length)
                    n->m.pos = mz->mode ? mz->loop_start : 0u;
            }
            ph += minc;
            if (ph >= 1.0f) ph -= 1.0f;
            /* The displaced read point, kept inside the loop (or the sample). */
            float p = (float)L->pos + L->frac + swing * m;
            if (loop) {
                float l = (float)(le - ls);
                while (p >= (float)le) p -= l;
                if (p < (float)ls && (float)L->pos >= (float)ls) while (p < (float)ls) p += l;
            }
            if (p < 0.0f) p = 0.0f;
            if (p > (float)(last - 1u)) p = (float)(last - 1u);
            uint32_t ip = (uint32_t)p;
            (void)ip;
            acc[i] += wide_read(&wide[k], z, p, loop) * g;
            g += dg;
            /* The undisplaced playhead advances as on MONOROM. */
            L->frac += inc;
            uint32_t s = (uint32_t)L->frac;
            L->pos += s;
            L->frac -= (float)s;
            if (loop) { while (L->pos >= le) L->pos -= le - ls; }
            else if (L->pos + 1u >= z->length) L->stage = ST_DONE;
        }
        if (k == cur) { mph = ph; fb_prev = fbp; }
        n->fade = f1;
        if (L->stage == ST_DONE || (n->fade_rate < 0.0f && f1 <= 0.0f)) n->active = 0;
    }
    rom_tone(&tone_lp, 0.5f, sr, acc, out, frames);
}

const model_desc model_romfm = {
    "ROMFM", reset, render, {"INDEX", "RATIO", "MOD WAVE", "FEEDBACK"}, {"CARRIER", "MODULATOR", 0, 0},
    rombank_names, ROM_PROGRAMS, 0, 0, 0, 0, 0,
};
