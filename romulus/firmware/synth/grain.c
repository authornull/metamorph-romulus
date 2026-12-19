/* GRAIN and TIME: windowed grains read from a GM sample (WAVE A =
 * INSTRUMENT, the zone for the played key), free-running like an oscillator
 * (the patch's ENV / LEVEL shape them). Grains are Hann-windowed, read with
 * cubic interpolation at the played pitch, and panned across the stereo pair
 * (AUX).
 *
 * GRAIN   a cloud: TIMBRE = POSITION in the sample, COLOR = SIZE (5 ms ..
 *         320 ms), X = DENSITY (4 .. 512 grains/s, centre ~45), Y = SCATTER:
 *         |Y| randomises position (up to a quarter of the sample), pitch
 *         (up to +-7 semitones) and pan; Y below centre also plays that
 *         share of grains backwards. A gate spawns a grain at once.
 * TIME    pitch and time apart: grains overlap two to one at a playhead
 *         moving at its own speed, so V/OCT sets pitch while TIMBRE =
 *         STRETCH sets time (0 % = as recorded, 100 % = frozen), COLOR =
 *         grain SIZE (10 .. 200 ms; short = clearer pitch, long = smoother),
 *         X = START (right half: where a gate starts the playhead), Y =
 *         JITTER (|Y|: position randomness, smears the stretch). A gate
 *         restarts the playhead. Loops follow the SF2 loop; one-shots hold
 *         their end. */
#include "synth/model.h"
#include "synth/romcore.h"
#include "mathx.h"

#define GRAINS 8
#define WIN 256

typedef struct {
    stream s;
    const rom_zone *z;
    float pos, inc;              /* source samples; inc < 0 plays backwards */
    uint32_t age, len;           /* output samples */
    float gain, pan;
    uint8_t on;
} grain;

static grain g[GRAINS];
static float win[WIN + 1];
static float spawn, play, tone_lp;
static uint32_t rng = 0x2545f491u;
static int next;

static float rnd(void)                     /* 0..1 */
{
    rng = rng * 1664525u + 1013904223u;
    return (float)(rng >> 8) * (1.0f / 16777216.0f);
}

static void reset(void)
{
    for (int i = 0; i < GRAINS; ++i) g[i].on = 0;
    for (int i = 0; i <= WIN; ++i) { float s = sin2pi(0.5f * (float)i / (float)WIN); win[i] = s * s; }
    spawn = 1.0f;
    play = 0.0f;
    tone_lp = 0.0f;
    next = 0;
}

/* Keep a position inside the zone: the SF2 loop if it has one, else clamp. */
static float wrap(const rom_zone *z, float p)
{
    if (z->mode && p >= (float)z->loop_end) {
        float l = (float)(z->loop_end - z->loop_start);
        while (p >= (float)z->loop_end) p -= l;
    }
    float last = (float)(z->length - 2u);
    return p < 0.0f ? 0.0f : (p > last ? last : p);
}

static void start_grain(const rom_zone *z, float pos, float inc, uint32_t len, float gain, float pan)
{
    int live = 0, cap = rom_cpu_shed >= 2 ? 3 : (rom_cpu_shed ? 5 : GRAINS);
    for (int i = 0; i < GRAINS; ++i) live += g[i].on;
    if (live >= cap) return;                       /* governor: fewer grains */
    grain *q = &g[next];
    next = (next + 1) % GRAINS;
    if (q->z != z) stream_reset(&q->s);
    q->z = z;
    q->pos = wrap(z, pos);
    q->inc = inc;
    q->age = 0;
    q->len = len < 64u ? 64u : len;
    q->gain = gain;
    q->pan = pan;
    q->on = 1;
}

static void render_grains(float *out, float *aux, unsigned frames)
{
    for (unsigned i = 0; i < frames; ++i) out[i] = aux[i] = 0.0f;
    for (int k = 0; k < GRAINS; ++k) {
        grain *q = &g[k];
        if (!q->on) continue;
        const rom_zone *z = q->z;
        uint32_t last = z->length - 1u, base = z->addr / 2u;
        float wstep = (float)WIN / (float)q->len;
        float l = q->pan > 0.0f ? 1.0f - q->pan : 1.0f, r = q->pan < 0.0f ? 1.0f + q->pan : 1.0f;   /* centre: both full */
        for (unsigned i = 0; i < frames; ++i) {
            if (q->age >= q->len) { q->on = 0; break; }
            float wp = (float)q->age * wstep;
            unsigned wi = (unsigned)wp;
            float w = win[wi] + (wp - (float)wi) * (win[wi + 1] - win[wi]);
            uint32_t ip = (uint32_t)q->pos;
            float v = stream_cubic(&q->s, base, ip, q->pos - (float)ip, last) * w * q->gain;
            out[i] += v * l;
            aux[i] += v * r;
            q->pos = wrap(z, q->pos + q->inc);
            ++q->age;
        }
    }
}

static const rom_zone *zone_for(const model_frame *f, float note)
{
    const rom_zone *zs[1];
    return rombank_find(f->wave_value[0], rom_key_of(note), f->velocity, zs, 1) ? zs[0] : 0;
}

static void render_grain(const model_frame *f, float *out, unsigned frames)
{
    if (rom_silent(out, frames)) { if (f->aux) for (unsigned i = 0; i < frames; ++i) f->aux[i] = 0.0f; return; }
    float note = rom_note_number(f->freq_hz);
    const rom_zone *z = zone_for(f, note);
    float aux[frames], acc[frames];
    if (z) {
        float sr = f->sample_rate, len = (float)z->length;
        float size_s = 0.005f * exp2f_fast(6.0f * clampf(f->color, 0.0f, 1.0f));
        float density = 4.0f * exp2f_fast(3.5f * (clampf(f->x, -1.0f, 1.0f) + 1.0f));
        float scatter = fabsf_fast(clampf(f->y, -1.0f, 1.0f)), reverse = f->y < 0.0f ? -f->y : 0.0f;
        float inc = rom_zone_inc(z, note, sr), gain = 1.0f / (32768.0f * sqrtf_fast(density * size_s > 1.0f ? density * size_s : 1.0f));
        uint32_t glen = (uint32_t)(size_s * sr);
        if (f->gate_rising) spawn = 1.0f;
        spawn += density * (float)frames / sr;
        for (int n = 0; spawn >= 1.0f && n < 4; ++n) {    /* at most 4 per block */
            spawn -= 1.0f;
            float pos = clampf(f->timbre, 0.0f, 1.0f) * (len - 1.0f) + (rnd() - 0.5f) * 0.5f * scatter * len;
            float k = inc * exp2f_fast((rnd() - 0.5f) * 2.0f * scatter * 7.0f / 12.0f);
            if (rnd() < reverse) k = -k;
            start_grain(z, pos, k, glen, gain, (rnd() - 0.5f) * (0.6f + scatter));
        }
        if (spawn > 1.0f) spawn = 1.0f;
    }
    render_grains(acc, aux, frames);
    rom_tone(&tone_lp, 0.5f, f->sample_rate, acc, out, frames);
    if (f->aux) for (unsigned i = 0; i < frames; ++i) f->aux[i] = aux[i];
}

static void render_time(const model_frame *f, float *out, unsigned frames)
{
    if (rom_silent(out, frames)) { if (f->aux) for (unsigned i = 0; i < frames; ++i) f->aux[i] = 0.0f; return; }
    float note = rom_note_number(f->freq_hz);
    const rom_zone *z = zone_for(f, note);
    float aux[frames], acc[frames];
    if (z) {
        float sr = f->sample_rate, len = (float)z->length;
        float stretch = clampf(f->timbre, 0.0f, 1.0f), speed = (1.0f - stretch) * (1.0f - stretch);
        float size_s = 0.010f * exp2f_fast(4.32f * clampf(f->color, 0.0f, 1.0f));
        float jitter = fabsf_fast(clampf(f->y, -1.0f, 1.0f));
        uint32_t glen = (uint32_t)(size_s * sr);
        if (f->gate_rising) {
            play = (f->x > 0.0f ? f->x : 0.0f) * (len - 1.0f);
            spawn = 1.0f;
        }
        /* The playhead moves in recorded time: speed x the zone's own rate. */
        play += speed * (float)z->rate * (float)frames / sr;
        if (z->mode) play = wrap(z, play);
        else if (play > len - (float)glen * 0.5f) play = len - (float)glen * 0.5f;
        spawn += 2.0f * (float)frames / ((float)glen > 1.0f ? (float)glen : 1.0f);   /* two grains per grain length */
        for (int n = 0; spawn >= 1.0f && n < 2; ++n) {
            spawn -= 1.0f;
            float pos = play + (rnd() - 0.5f) * jitter * (float)glen;
            start_grain(z, pos, rom_zone_inc(z, note, sr), glen, 1.0f / 32768.0f, (rnd() - 0.5f) * 0.3f);
        }
        if (spawn > 1.0f) spawn = 1.0f;
    }
    render_grains(acc, aux, frames);
    rom_tone(&tone_lp, 0.5f, f->sample_rate, acc, out, frames);
    if (f->aux) for (unsigned i = 0; i < frames; ++i) f->aux[i] = aux[i];
}

const model_desc model_grain = {
    "GRAIN", reset, render_grain, {"POSITION", "SIZE", "DENSITY", "SCATTER"}, {"INSTRUMENT", 0, 0, 0},
    rombank_names, ROM_PROGRAMS, 0, 0, 0, 0, 0,
};
const model_desc model_time = {
    "TIME", reset, render_time, {"STRETCH", "SIZE", "START", "JITTER"}, {"INSTRUMENT", 0, 0, 0},
    rombank_names, ROM_PROGRAMS, 0, 0, 0, 0, 0,
};
