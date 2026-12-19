/* Shared sample-playback core for the Romulus models (implemented in
 * synth/rom.c): flash read heads with a small chunk cache, 8-point sinc
 * interpolation, SF2 zone layers with their volume envelopes, pitch helpers
 * and the TONE tilt. Samples are read in place from memory-mapped QSPI; no
 * model may read while flash_guard_busy() (use rom_silent()). */
#ifndef ROMULUS_ROMCORE_H
#define ROMULUS_ROMCORE_H
#include <stdint.h>
#include "rombank.h"
#include "qspi.h"
#include "mathx.h"

#ifndef ROM_FLASH_WORDS
#define ROM_FLASH_WORDS(offset) ((const volatile uint32_t *)(QSPI_MAPPED + (offset)))
#endif

#define LAYERS 3                  /* SF2 zones stacked on one note */
#define CHUNK 32u                 /* samples per flash read */

/* A read head's cache: 4 chunks, least recently used replaced. The 8
   interpolation taps can need 3 at once at a loop seam (two at the loop end,
   one at its start); with fewer, short loops refetched flash every sample. */
#define STREAM_SLOTS 4
typedef struct {
    uint32_t tag[STREAM_SLOTS];
    uint32_t used[STREAM_SLOTS];
    uint32_t clock;
    int16_t buf[STREAM_SLOTS][CHUNK];
} stream;

/* VARI loop window, in samples from the zone start. */
typedef struct { uint32_t start, end, len, xf; float inv_xf; } window;

enum { ST_DELAY, ST_ATTACK, ST_HOLD, ST_DECAY, ST_SUSTAIN, ST_RELEASE, ST_DONE };

typedef struct {
    const rom_zone *z;
    uint32_t base;                /* sample index of the zone's start in flash (addr / 2) */
    uint32_t pos;
    float frac;
    float gain;                   /* attenuation (and velocity), int16 -> float scale included */
    float amp;                    /* envelope at the end of the last block */
    float att;                    /* centibels, decay and release */
    float t;
    float delay, attack, hold, decay_rate, sustain, release_s;
    uint8_t stage, env;           /* env 0: constant (VARI) */
    /* VARI: the window in use, latched at each loop seam so a cycle never
       changes under the crossfade. A seam that lands outside the new window
       fades the old continuation out over JUMP_SAMPLES. */
    window w;
    uint8_t w_valid;
    uint32_t jpos;
    float jfrac;
    uint32_t jleft;
    stream head[3];               /* 0 playback, 1 the loop crossfade, 2 the jump fade (VARI) */
} layer;

void stream_reset(stream *s);
void stream_fill(stream *s, unsigned k, uint32_t chunk);
/* Chunk fetches left in this audio block (engine.c resets it every block).
   At 0 a missing chunk is not fetched: the read gets the slot's old data. */
extern volatile uint32_t rom_fill_budget;
#define ROM_FILL_BUDGET 32u

/* The cached copy of a chunk (fetched if missing). */
static inline const int16_t *stream_chunk(stream *s, uint32_t chunk)
{
    unsigned k = 0;
    for (; k < STREAM_SLOTS; ++k) if (s->tag[k] == chunk) break;
    if (k == STREAM_SLOTS) {
        k = 0;
        for (unsigned j = 1; j < STREAM_SLOTS; ++j) if (s->used[j] < s->used[k]) k = j;
        if (rom_fill_budget) { rom_fill_budget = rom_fill_budget - 1u; stream_fill(s, k, chunk); }
    }
    s->used[k] = ++s->clock;
    return s->buf[k];
}

/* One sample (int16 as float) at a flash sample index (zone base + offset). */
static inline float stream_at(stream *s, uint32_t index)
{
    return (float)stream_chunk(s, index / CHUNK)[index % CHUNK];
}

/* 4-point cubic (Hermite) read at pos + frac, clamped to 0 .. last: cheaper
   than rom_interp, for models that run many heads. */
static inline float stream_cubic(stream *s, uint32_t base, uint32_t pos, float frac, uint32_t last)
{
    if (pos >= 1u && pos + 2u <= last) {                 /* fast path: four taps in one chunk */
        uint32_t g = base + pos - 1u, o = g % CHUNK;
        if (o + 4u <= CHUNK) {
            const int16_t *p = stream_chunk(s, g / CHUNK) + o;
            float a = p[0], b = p[1], c = p[2], d = p[3];
            float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
            return ((c3 * frac + c2) * frac + c1) * frac + b;
        }
    }
    uint32_t i0 = pos ? pos - 1u : 0u, i2 = pos + 1u < last ? pos + 1u : last, i3 = pos + 2u < last ? pos + 2u : last;
    if (pos > last) pos = last;
    float a = stream_at(s, base + i0), b = stream_at(s, base + pos), c = stream_at(s, base + i2), d = stream_at(s, base + i3);
    float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
    return ((c3 * frac + c2) * frac + c1) * frac + b;
}

extern volatile uint32_t rom_fills, rom_fill_cycles;

void rom_sinc_init(void);
/* 8-point sinc read at pos + frac. Taps past a loop end wrap to the loop
   start (loop), others clamp to 0 .. last. */
float rom_interp(stream *s, uint32_t base, uint32_t pos, float frac, int loop, uint32_t ls, uint32_t le, uint32_t last);

/* Read quality, chosen per layer and block: 8-point sinc normally, 4-point
   cubic while the audio load is high, linear for notes fading out (stolen;
   gone within 4 ms). Keeps the dense models (four parts x three layers, six
   ensemble copies) inside the audio block at note starts. */
enum { Q_LINEAR, Q_CUBIC, Q_SINC };
int rom_quality(void);                    /* by load and rom_cpu_shed */

/* CPU governor (set by engine.c each block from the previous block's load):
   0 none; 1 cubic reads (ROMFM: linear, sine modulator only); 2 linear
   reads, one SF2 layer per note, fewer ENSEMBLE copies and GRAIN grains, no
   VARI loop crossfades, a smaller flash budget; 3 also: multi models read
   only their two loudest parts. Steps up above 80 % load (to 3 at once on
   an overrun), down one level after ~0.1 s below 60 %. A heavy
   patch then loses detail instead of starving the main loop (USB, UI,
   watchdog). */
extern volatile uint8_t rom_cpu_shed;
static inline int rom_layer_cap(void) { return rom_cpu_shed >= 2 ? 1 : LAYERS; }
float rom_read(int q, stream *s, uint32_t base, uint32_t pos, float frac, int loop, uint32_t ls, uint32_t le, uint32_t last);

float rom_note_number(float freq);        /* MIDI note (fractional) */
int rom_key_of(float note);               /* nearest key 0..127 */
float rom_tc_seconds(int tc);             /* SF2 timecents -> s (0 at -12000) */
float rom_cb_gain(float cb);              /* centibels -> gain */

/* A zone on a layer: start at pos, velocity (gain only with env), env 1 =
   the SF2 volume envelope, 0 = constant. */
void rom_layer_start(layer *L, const rom_zone *z, uint32_t pos, int velocity, int env);
void rom_layer_release(layer *L);
/* 1 while the current note was started by a GATE IN trigger (SYSTEM > GATE IN
   = TRIGGER): gate low then releases each layer only once its attack / hold /
   decay is done. */
extern volatile uint8_t rom_trigger_mode;
/* Gate is low: release the layers that may end now; 1 once all are releasing. */
int rom_release_layers(layer *ls, int n);
/* Advance the envelope one block; amplitude at its end. */
float rom_layer_env(layer *L, float dt, float attack_scale, float release_scale);
/* Playback increment (source samples per output sample) at a MIDI note. */
float rom_layer_inc(const layer *L, float note, float sample_rate);
float rom_zone_inc(const rom_zone *z, float note, float sample_rate);
/* Fundamental of a zone's sample as recorded (Hz), and its period in samples. */
static inline float rom_zone_period(const rom_zone *z)
{
    float semis = (float)z->root - 69.0f - (float)z->tune * 0.01f;
    float hz = 440.0f * exp2f_fast(semis * (1.0f / 12.0f));
    return (float)z->rate / hz;
}

/* Output zeros and return 1 while a flash write runs (no reads allowed). */
int rom_silent(float *out, unsigned frames);
/* TONE: tilt EQ around 1 kHz; color 0.5 = flat. state: one float per user. */
void rom_tone(float *state, float color, float sample_rate, const float *in, float *out, unsigned frames);

#endif
