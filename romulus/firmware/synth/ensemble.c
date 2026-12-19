/* ENSEMBLE: six copies of a GM note (WAVE A = INSTRUMENT), detuned or
 * stacked into a chord, spread across the stereo pair (AUX), sharing one
 * SF2 volume envelope. Each copy finds its own zone for its pitch and reads
 * with cubic interpolation.
 * TIMBRE = DETUNE (0 .. +-50 cents across the copies), COLOR = MIX (inner
 * copies only .. all equal), X = SPREAD (stereo width; centre = half), Y =
 * CHORD (upper half: OCTAVE, FIFTH, MAJOR, MINOR, MAJ 7, MIN 7, SUS 4; the
 * chord tones repeat across the six). Gate / MIDI note-on starts a note, gate
 * low releases it. */
#include "synth/model.h"
#include "synth/romcore.h"
#include "mathx.h"

#define COPIES 6

typedef struct {
    stream s;
    const rom_zone *z;
    uint32_t pos;
    float frac;
    float interval;               /* semitones above the played note */
    int8_t wait;                  /* blocks before it starts (first reads spread out) */
} copy;

typedef struct {
    layer env;                    /* envelope and gain only (from the first copy's zone) */
    copy c[COPIES];
    float fade, fade_rate;
    uint8_t active, released;
} enote;

static enote notes[2];
static int cur;
static float tone_lp, tone_rp;
static const float spread_at[COPIES] = {-1.0f, 0.6f, -0.2f, 0.2f, -0.6f, 1.0f};      /* detune and pan order */
static const int8_t chords[8][4] = {
    {0, 0, 0, 0}, {0, 12, 0, 12}, {0, 7, 0, 7}, {0, 4, 7, 0}, {0, 3, 7, 0}, {0, 4, 7, 11}, {0, 3, 7, 10}, {0, 5, 7, 0},
};
static const uint8_t chord_size[8] = {1, 2, 2, 3, 3, 4, 4, 3};

static void reset(void)
{
    notes[0].active = notes[1].active = 0;
    tone_lp = tone_rp = 0.0f;
}

static void render(const model_frame *f, float *out, unsigned frames)
{
    if (rom_silent(out, frames)) { if (f->aux) for (unsigned i = 0; i < frames; ++i) f->aux[i] = 0.0f; return; }
    float sr = f->sample_rate, note = rom_note_number(f->freq_hz), dt = (float)frames / sr;
    float detune = 0.5f * clampf(f->timbre, 0.0f, 1.0f);                    /* semitones at the outer copies */
    float mix = clampf(f->color, 0.0f, 1.0f), width = 0.5f * (clampf(f->x, -1.0f, 1.0f) + 1.0f);
    int chord = f->y > 0.0f ? 1 + (int)(clampf(f->y, 0.0f, 0.999f) * 7.0f) : 0;
    if (f->gate_rising) {
        const rom_zone *zs[1];
        if (rombank_find(f->wave_value[0], rom_key_of(note), f->velocity, zs, 1)) {
            if (notes[cur].active) notes[cur].fade_rate = -1.0f / 0.004f;
            cur ^= 1;
            enote *n = &notes[cur];
            rom_layer_start(&n->env, zs[0], 0, f->velocity, 1);
            for (int k = 0; k < COPIES; ++k) {
                copy *c = &n->c[k];
                c->interval = (float)chords[chord][k % chord_size[chord]];
                const rom_zone *cz[1];
                c->z = rombank_find(f->wave_value[0], rom_key_of(note + c->interval), f->velocity, cz, 1) ? cz[0] : zs[0];
                c->pos = 0;
                c->frac = 0.0f;
                c->wait = (int8_t)k;
                stream_reset(&c->s);
            }
            n->fade = 1.0f;
            n->fade_rate = 0.0f;
            n->active = 1;
            n->released = 0;
        }
    }
    if (!f->gate_high)
        for (int k = 0; k < 2; ++k)
            if (notes[k].active && !notes[k].released) notes[k].released = (uint8_t)rom_release_layers(&notes[k].env, 1);
    float l[frames], r[frames];
    for (unsigned i = 0; i < frames; ++i) l[i] = r[i] = 0.0f;
    for (int k = 0; k < 2; ++k) {
        enote *n = &notes[k];
        if (!n->active) continue;
        float a0 = n->env.amp, a1 = rom_layer_env(&n->env, dt, 1.0f, 1.0f);
        float f0 = n->fade, f1 = clampf(n->fade + n->fade_rate * dt, 0.0f, 1.0f);
        float norm = 1.4f / sqrtf_fast(2.0f + 4.0f * mix * mix);          /* copies add incoherently */
        int alive = n->env.stage != ST_DONE;
        int fast = n->fade_rate < 0.0f || rom_quality() != Q_SINC;   /* linear while fading or loaded */
        for (int j = 0; j < COPIES && alive; ++j) {
            copy *c = &n->c[j];
            const rom_zone *z = c->z;
            float level = (j == 2 || j == 3) ? 1.0f : mix;
            if (c->wait > 0) { --c->wait; continue; }
            /* Governor: inner copies first (2, 3), then 1, 4, then 0, 5. */
            int keep = rom_cpu_shed >= 2 ? 2 : (rom_cpu_shed ? 4 : COPIES), rank = j == 2 || j == 3 ? 0 : (j == 1 || j == 4 ? 1 : 2);
            if (rank * 2 >= keep) continue;
            if (level <= 0.0f) continue;
            float inc = rom_zone_inc(z, note + c->interval + detune * spread_at[j], sr);
            float pan = spread_at[j] * width, gl = pan > 0.0f ? 1.0f - pan : 1.0f, gr = pan < 0.0f ? 1.0f + pan : 1.0f;
            float g = a0 * n->env.gain * f0 * level * norm, dg = (a1 * n->env.gain * f1 * level * norm - g) / (float)frames;
            int loop = z->mode == 1 || (z->mode == 3 && !n->released);
            uint32_t last = z->length - 1u, base = z->addr / 2u;
            for (unsigned i = 0; i < frames; ++i) {
                if (!loop && c->pos + 2u >= z->length) break;
                float v;
                if (fast && c->pos + 1u <= last) {
                    float a = stream_at(&c->s, base + c->pos), b = stream_at(&c->s, base + c->pos + 1u);
                    v = (a + c->frac * (b - a)) * g;
                } else v = stream_cubic(&c->s, base, c->pos, c->frac, last) * g;
                l[i] += v * gl;
                r[i] += v * gr;
                g += dg;
                c->frac += inc;
                uint32_t s = (uint32_t)c->frac;
                c->pos += s;
                c->frac -= (float)s;
                if (loop) { while (c->pos >= z->loop_end) c->pos -= z->loop_end - z->loop_start; }
            }
        }
        n->fade = f1;
        if (!alive || (n->fade_rate < 0.0f && f1 <= 0.0f)) n->active = 0;
    }
    rom_tone(&tone_lp, 0.5f, sr, l, out, frames);
    if (f->aux) rom_tone(&tone_rp, 0.5f, sr, r, f->aux, frames);
}

const model_desc model_ensemble = {
    "ENSEMBLE", reset, render, {"DETUNE", "MIX", "SPREAD", "CHORD"}, {"INSTRUMENT", 0, 0, 0},
    rombank_names, ROM_PROGRAMS, 0, 0, 0, 0, 0,
};
