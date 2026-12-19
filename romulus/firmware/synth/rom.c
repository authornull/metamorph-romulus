/* The Romulus models: General MIDI samples from the bank (rombank.h).
 *
 * MONOROM    one program (WAVE A = INSTRUMENT, a list), SF2 volume envelope
 *            per layer; gate or MIDI note-on starts a note, gate low
 *            releases it. TIMBRE = sample start (0..100 % of the way to the
 *            loop), X = attack time, Y = release time (each x1/8 .. x8).
 * MULTIROM   four programs (WAVE A-D, each with COARSE / FINE) played
 *            together, mixed by X / Y as on VECTOR; TIMBRE = sample start.
 * VARIROM    the samples (WAVE A = INSTRUMENT) as an oscillator core: no SF2
 *            envelope, the note
 *            runs freely (the patch's own ENV / LEVEL shape it). It plays from
 *            the sample start once, then loops a window: X moves the window
 *            (centre = the SF2 loop, left = towards the attack, right =
 *            towards the end), Y sets its length (centre = the SF2 loop, down
 *            to 1/256 of it, up to the whole sample). Loop seams are
 *            crossfaded over TIMBRE = SMOOTH (10 .. 50 % of the window).
 *            Moving to another program or key zone crossfades to
 *            the new sample's window; a gate restarts from the sample start.
 * MULTIVARI  VARIROM with four parts (WAVE A-D) mixed by X / Y; TIMBRE moves
 *            every part's window from the SF2 loop towards the end.
 * COLOR is a tilt EQ around 1 kHz: 50 % flat, 0 % about -15 dB of highs,
 * 100 % about +15 dB.
 *
 * Samples are read in place from memory-mapped QSPI. That window is strongly
 * ordered and uncached (victor_dev.c), and sequential reads keep the
 * controller streaming, so each read head copies 64-byte chunks into a
 * two-chunk buffer. Nothing is read while a flash write runs (flashguard.h). */
#include "synth/model.h"
#include "rombank.h"
#include "flashguard.h"
#include "mathx.h"
#include "qspi.h"
#include "victor_dev.h"

#include "synth/romcore.h"
#include "audio_dma.h"

#define PARTS 4
#define STEAL_S 0.004f            /* a new note fades the previous one out */
#define SWITCH_S 0.010f           /* VARI: crossfade to another zone */
#define SILENT_CB 960.0f          /* -96 dB: a releasing layer ends */
#define TONE_K 0.0457f            /* one-pole at ~1 kHz at 134.375 kHz */
#define JUMP_SAMPLES 128u         /* ~1 ms */

typedef struct {
    layer l[LAYERS];
    int n;
    float fade, fade_rate;        /* note gain and its change per second */
    uint8_t active, released;
} voice;

typedef struct {
    voice v[2];
    int cur;
    int program, key;             /* VARI: what the current note plays */
    const rom_zone *zones[LAYERS];
    int zone_n;
} part;

static part parts[PARTS];
static float tone_lp;

void stream_reset(stream *s)
{
    for (int k = 0; k < STREAM_SLOTS; ++k) { s->tag[k] = 0xffffffffu; s->used[k] = 0; }
    s->clock = 0;
}

/* Diagnostics (remote STATUS): chunk reads and the CPU cycles they took. */
volatile uint32_t rom_fills, rom_fill_cycles;

void stream_fill(stream *s, unsigned k, uint32_t chunk)
{
    uint32_t t0 = victor_cycles();
    const volatile uint32_t *src = ROM_FLASH_WORDS(chunk * (2u * CHUNK));
    uint32_t *dst = (uint32_t *)(void *)s->buf[k];
    for (unsigned i = 0; i < CHUNK / 2u; ++i) dst[i] = src[i];
    s->tag[k] = chunk;
    rom_fills = rom_fills + 1u;
    rom_fill_cycles = rom_fill_cycles + (victor_cycles() - t0);
}

/* 8-point windowed-sinc interpolation (Blackman window, cutoff at 0.9 of the
   sample's Nyquist), 64 phases. Linear interpolation left strong images:
   this bank's samples are stored high, so notes often play them 1-3 octaves
   down, at as little as a tenth of a source sample per output sample, and
   the corners between samples buzzed. Taps: pos-3 .. pos+4. */
#define SINC_TAPS 8
#define SINC_PHASES 64
static float sinc_table[SINC_PHASES + 1][SINC_TAPS];

void rom_sinc_init(void)
{
    if (sinc_table[0][3] != 0.0f) return;
    const float cutoff = 0.9f;
    for (int ph = 0; ph <= SINC_PHASES; ++ph) {
        float frac = (float)ph / (float)SINC_PHASES, sum = 0.0f;
        for (int k = 0; k < SINC_TAPS; ++k) {
            float t = (float)(k - 3) - frac;                     /* tap distance in samples */
            float x = cutoff * t, s = fabsf_fast(x) < 1e-6f ? 1.0f : sin2pi(0.5f * x) / (3.14159265f * x);
            float w = (t + 4.0f) / 8.0f;                        /* window position 0..1 over +-4 */
            float win = w <= 0.0f || w >= 1.0f ? 0.0f : 0.42f - 0.5f * sin2pi(w + 0.25f) + 0.08f * sin2pi(2.0f * w + 0.25f);
            sinc_table[ph][k] = s * win;
            sum += sinc_table[ph][k];
        }
        for (int k = 0; k < SINC_TAPS; ++k) sinc_table[ph][k] /= sum;   /* unity gain at DC */
    }
}

/* Interpolated sample at pos + frac. Taps past a loop end wrap to the loop
   start (loop), others clamp to 0 .. last. */
float rom_interp(stream *s, uint32_t base, uint32_t pos, float frac, int loop, uint32_t ls, uint32_t le, uint32_t last)
{
    const float *c = sinc_table[(int)(frac * (float)SINC_PHASES + 0.5f)];
    float acc = 0.0f;
    /* Fast path: all taps inside the sample and before any loop end, read
       straight from one or two cached chunks. */
    if (pos >= 3u && pos + 4u <= last && !(loop && pos + 4u >= le)) {
        uint32_t g = base + pos - 3u, c0 = g / CHUNK, o = g % CHUNK;
        const int16_t *a = stream_chunk(s, c0);
        if (o + SINC_TAPS <= CHUNK) {
            for (int k = 0; k < SINC_TAPS; ++k) acc += c[k] * (float)a[o + k];
        } else {
            unsigned n = CHUNK - o;
            const int16_t *b = stream_chunk(s, c0 + 1u);
            a = stream_chunk(s, c0);                         /* refresh (b may not evict it: 4 slots) */
            for (unsigned k = 0; k < n; ++k) acc += c[k] * (float)a[o + k];
            for (unsigned k = n; k < SINC_TAPS; ++k) acc += c[k] * (float)b[k - n];
        }
        return acc;
    }
    for (int k = 0; k < SINC_TAPS; ++k) {
        int32_t i = (int32_t)pos + k - 3;
        uint32_t j;
        if (i < 0) j = 0;
        else {
            j = (uint32_t)i;
            if (loop) { while (j >= le) j -= le - ls; }
            else if (j > last) j = last;
        }
        acc += c[k] * stream_at(s, base + j);
    }
    return acc;
}

float rom_tc_seconds(int tc) { return tc <= -12000 ? 0.0f : exp2f_fast((float)tc * (1.0f / 1200.0f)); }
float rom_cb_gain(float cb) { return exp2f_fast(cb * (-3.3219281f / 200.0f)); }   /* 10^(-cb/200) */

volatile uint8_t rom_cpu_shed;
volatile uint32_t rom_fill_budget = ROM_FILL_BUDGET;

int rom_quality(void)
{
    if (rom_cpu_shed >= 2) return Q_LINEAR;
    return rom_cpu_shed || audio_dma_load_permille() > 700u ? Q_CUBIC : Q_SINC;
}

float rom_read(int q, stream *s, uint32_t base, uint32_t pos, float frac, int loop, uint32_t ls, uint32_t le, uint32_t last)
{
    /* Near a loop seam (or the sample edges) only the sinc path wraps the taps. */
    if (q == Q_SINC || pos < 1u || pos + 2u > last || (loop && pos + 2u >= le)) {
        if (q == Q_LINEAR && pos + 1u <= last) {
            uint32_t p1 = pos + 1u;
            if (loop && p1 >= le) p1 = ls;
            float a = stream_at(s, base + pos), b = stream_at(s, base + p1);
            return a + frac * (b - a);
        }
        return rom_interp(s, base, pos, frac, loop, ls, le, last);
    }
    if (q == Q_CUBIC) return stream_cubic(s, base, pos, frac, last);
    float a = stream_at(s, base + pos), b = stream_at(s, base + pos + 1u);
    return a + frac * (b - a);
}

float rom_note_number(float freq) { return 69.0f + 12.0f * log2f_fast((freq > 0.001f ? freq : 0.001f) * (1.0f / 440.0f)); }
int rom_key_of(float note)
{
    int k = (int)(note + 0.5f);
    return k < 0 ? 0 : (k > 127 ? 127 : k);
}

void rom_layer_start(layer *L, const rom_zone *z, uint32_t pos, int velocity, int env)
{
    L->z = z;
    L->base = z->addr / 2u;
    L->pos = pos < z->length ? pos : 0;
    L->frac = 0.0f;
    /* Initial attenuation as E-mu hardware applies it (0.4 dB per unit). */
    float g = rom_cb_gain(0.4f * (float)z->atten) * (1.0f / 32768.0f);
    if (env) {
        float v = (float)(velocity < 1 ? 1 : (velocity > 127 ? 127 : velocity)) * (1.0f / 127.0f);
        g *= v * v;
    }
    L->gain = g;
    L->env = (uint8_t)env;
    L->t = 0.0f;
    L->att = 0.0f;
    L->delay = rom_tc_seconds(z->delay);
    L->attack = rom_tc_seconds(z->attack);
    L->hold = rom_tc_seconds(z->hold);
    float d = rom_tc_seconds(z->decay);
    L->decay_rate = 1000.0f / (d > 0.0005f ? d : 0.0005f);   /* SF2: decay time = 100 dB */
    L->sustain = (float)z->sustain;
    L->release_s = rom_tc_seconds(z->release);
    L->stage = env ? ST_DELAY : ST_SUSTAIN;
    L->amp = env ? 0.0f : 1.0f;
    L->w_valid = 0;
    L->jleft = 0;
    for (int h = 0; h < 3; ++h) stream_reset(&L->head[h]);
}

volatile uint8_t rom_trigger_mode;

int rom_release_layers(layer *ls, int n)
{
    int all = 1;
    for (int i = 0; i < n; ++i) {
        layer *L = &ls[i];
        if (!rom_trigger_mode || L->stage >= ST_SUSTAIN) rom_layer_release(L);
        if (L->stage < ST_RELEASE) all = 0;
    }
    return all;
}

void rom_layer_release(layer *L)
{
    if (!L->env || L->stage >= ST_RELEASE) return;
    if (L->stage == ST_DELAY || L->amp < 1.0e-5f) { L->stage = ST_DONE; return; }
    L->att = -200.0f / 3.3219281f * log2f_fast(L->amp);
    L->stage = ST_RELEASE;
}

/* Advance the envelope one block; returns the amplitude at its end. */
float rom_layer_env(layer *L, float dt, float attack_scale, float release_scale)
{
    if (!L->env) return 1.0f;
    for (int guard = 0; guard < 4; ++guard) {      /* zero-length stages pass through */
        switch (L->stage) {
        case ST_DELAY:
            if (L->t + dt < L->delay) { L->t += dt; return L->amp = 0.0f; }
            L->stage = ST_ATTACK; L->t = 0.0f; continue;
        case ST_ATTACK:
            L->t += dt;
            if (L->t < L->attack * attack_scale) return L->amp = L->t / (L->attack * attack_scale);
            L->stage = ST_HOLD; L->t = 0.0f; L->amp = 1.0f; continue;
        case ST_HOLD:
            if (L->t + dt < L->hold) { L->t += dt; return L->amp = 1.0f; }
            L->stage = ST_DECAY; L->att = 0.0f; continue;
        case ST_DECAY:
            L->att += L->decay_rate * dt;
            if (L->att >= L->sustain) { L->att = L->sustain; L->stage = ST_SUSTAIN; }
            if (L->att >= SILENT_CB) { L->stage = ST_DONE; return L->amp = 0.0f; }
            return L->amp = rom_cb_gain(L->att);
        case ST_SUSTAIN:
            return L->amp = rom_cb_gain(L->att);
        case ST_RELEASE: {
            float r = L->release_s * release_scale;
            L->att += 1000.0f / (r > 0.0005f ? r : 0.0005f) * dt;
            if (L->att >= SILENT_CB) { L->stage = ST_DONE; return L->amp = 0.0f; }
            return L->amp = rom_cb_gain(L->att);
        }
        default:
            return L->amp = 0.0f;
        }
    }
    return L->amp;
}

/* Playback increment for a layer at a (fractional) MIDI note. */
float rom_layer_inc(const layer *L, float note, float sample_rate)
{
    return rom_zone_inc(L->z, note, sample_rate);
}

float rom_zone_inc(const rom_zone *z, float note, float sample_rate)
{
    float semis = (note - (float)z->root) * (float)z->scale * 0.01f + (float)z->tune * 0.01f;
    return (float)z->rate / sample_rate * exp2f_fast(clampf(semis, -96.0f, 48.0f) * (1.0f / 12.0f));
}

/* ROM playback with the zone's own loop. Gain ramps g0 -> g1 over the block;
   a silent layer only advances. */
static void render_rom(layer *L, float inc, int released, float g0, float g1, float *acc, unsigned frames, int q)
{
    const rom_zone *z = L->z;
    uint32_t len = z->length, ls = z->loop_start, le = z->loop_end, pos = L->pos;
    int loop = z->mode == 1 || (z->mode == 3 && !released);
    float frac = L->frac, g = g0, dg = (g1 - g0) / (float)frames;
    int audible = g0 > 1.0e-7f || g1 > 1.0e-7f;
    for (unsigned i = 0; i < frames; ++i) {
        if (loop) {
            while (pos >= le) pos -= le - ls;
        } else if (pos + 1u >= len) {
            L->stage = ST_DONE;
            break;
        }
        if (audible) acc[i] += rom_read(q, &L->head[0], L->base, pos, frac, loop, ls, le, len - 1u) * g;
        g += dg;
        frac += inc;
        uint32_t n = (uint32_t)frac;
        pos += n;
        frac -= (float)n;
    }
    L->pos = pos;
    L->frac = frac;
}

/* A dead zone at the centre (joystick and CV noise): at rest the window is
   exactly the SF2 loop, which is seamless. */
static float centre_dead(float v)
{
    const float dz = 0.04f;
    if (v > dz) return (v - dz) * (1.0f / (1.0f - dz));
    if (v < -dz) return (v + dz) * (1.0f / (1.0f - dz));
    return 0.0f;
}

/* 1 if b moved far enough from a to restart the loop for it (hysteresis:
   small changes from noise keep the current window). */
static int window_moved(const window *a, const window *b)
{
    uint32_t ds = a->start > b->start ? a->start - b->start : b->start - a->start;
    uint32_t dl = a->len > b->len ? a->len - b->len : b->len - a->len;
    uint32_t tol = a->len / 64u;
    return ds + dl > (tol > 2u ? tol : 2u) || a->xf != b->xf;
}

static void vari_window(const rom_zone *z, float position, float length, float smooth, window *w)
{
    if (rom_cpu_shed >= 2) smooth = -0.25f;            /* governor: crossfade = 0 below */
    position = centre_dead(position);
    length = centre_dead(length);
    float total = (float)(z->length - 1u);
    float ns = (float)z->loop_start, ne = (float)z->loop_end;
    if (z->mode == 0) { ns = 0.25f * total; ne = total; }       /* one-shot: its last three quarters */
    if (ne > total) ne = total;
    float nl = ne - ns;
    float l = length < 0.0f ? nl * exp2f_fast(length * 8.0f) : nl + length * (total - nl);
    l = clampf(l, 16.0f, total);
    float s = position < 0.0f ? ns * (1.0f + position) : ns + position * (total - l - ns);
    s = clampf(s, 0.0f, total - l);
    float xf = smooth < 0.0f ? 0.0f : clampf(l * (0.1f + 0.4f * clampf(smooth, 0.0f, 1.0f)), 0.0f, 4096.0f);
    if (s < xf) {                                          /* the crossfade reads before the window */
        if (total - l >= xf) s = xf;
        else xf = s;
    }
    w->start = (uint32_t)s;
    w->len = (uint32_t)l;
    w->end = w->start + w->len;
    w->xf = (uint32_t)xf;
    w->inv_xf = w->xf ? 1.0f / (float)w->xf : 0.0f;
}

static void render_vari(layer *L, float inc, const window *want, float g0, float g1, float *acc, unsigned frames, int qual)
{
    uint32_t pos = L->pos, last = L->z->length - 1u;
    float frac = L->frac, g = g0, dg = (g1 - g0) / (float)frames;
    int audible = g0 > 1.0e-7f || g1 > 1.0e-7f;
    /* Before the first loop (still playing towards the window) follow at once. */
    if (!L->w_valid || (pos + L->w.xf < L->w.start && window_moved(&L->w, want))) { L->w = *want; L->w_valid = 1; }
    const window *w = &L->w;
    for (unsigned i = 0; i < frames; ++i) {
        if (pos >= w->end) {
            pos -= w->len;                           /* the seam just crossfaded */
            if (window_moved(&L->w, want)) L->w = *want;
            /* In or past the new window's crossfade: restart it, fading the
               old path out. A window moved forward is simply played into. */
            if (pos + w->xf >= w->end) {
                L->jpos = pos;
                L->jfrac = frac;
                L->jleft = JUMP_SAMPLES;
                pos = w->start;
            }
        }
        if (audible) {
            float s = rom_read(qual, &L->head[0], L->base, pos, frac, 0, 0, 0, last);
            if (w->xf && pos + w->xf >= w->end) {
                uint32_t q = pos - w->len;
                float a = ((float)(pos + w->xf - w->end) + frac) * w->inv_xf;
                s += (rom_read(qual, &L->head[1], L->base, q, frac, 0, 0, 0, last) - s) * a;
            }
            if (L->jleft) {
                float b = (float)L->jleft * (1.0f / (float)JUMP_SAMPLES);
                s += (rom_read(qual, &L->head[2], L->base, L->jpos, L->jfrac, 0, 0, 0, last) - s) * b;
            }
            acc[i] += s * g;
        }
        if (L->jleft) {
            --L->jleft;
            L->jfrac += inc;
            uint32_t jn = (uint32_t)L->jfrac;
            L->jpos = L->jpos + jn < last ? L->jpos + jn : last;
            L->jfrac -= (float)jn;
        }
        g += dg;
        frac += inc;
        uint32_t n = (uint32_t)frac;
        pos += n;
        frac -= (float)n;
    }
    L->pos = pos;
    L->frac = frac;
}

/* Start a note on a part: the previous one fades out. start: a fraction of
   the way to the loop start (ROM), or -1 to start each layer at its VARI
   window (position, length). fade_s > 0 fades the new note in. */
static void part_start(part *P, const rom_zone *const *zs, int n, int velocity, int env, float start,
                       float position, float length, float smooth, float fade_s)
{
    voice *old = &P->v[P->cur];
    if (old->active) old->fade_rate = -1.0f / (fade_s > STEAL_S ? fade_s : STEAL_S);
    P->cur ^= 1;
    voice *nt = &P->v[P->cur];
    if (n > rom_layer_cap()) n = rom_layer_cap();
    nt->n = n;
    for (int i = 0; i < n; ++i) {
        const rom_zone *z = zs[i];
        uint32_t pos = 0;
        if (start < 0.0f) {
            window w;
            vari_window(z, position, length, smooth, &w);
            pos = w.start;
        } else if (start > 0.0f) {
            uint32_t to = z->mode ? z->loop_start : z->length - z->length / 4u;
            pos = (uint32_t)(clampf(start, 0.0f, 1.0f) * (float)to);
        }
        rom_layer_start(&nt->l[i], z, pos, velocity, env);
    }
    nt->released = 0;
    nt->active = n > 0;
    nt->fade = fade_s > 0.0f ? 0.0f : 1.0f;
    nt->fade_rate = fade_s > 0.0f ? 1.0f / fade_s : 0.0f;
}

static void part_release(part *P)
{
    for (int k = 0; k < 2; ++k) {
        voice *nt = &P->v[k];
        if (!nt->active || nt->released) continue;
        nt->released = (uint8_t)rom_release_layers(nt->l, nt->n);
    }
}

/* Render both notes of a part into acc. VARI layers use the window from
   (position, length). */
static void part_render(part *P, float note, float weight, int vari, float position, float length, float smooth,
                        float attack_scale, float release_scale, const model_frame *f, float *acc, unsigned frames)
{
    int quality = rom_quality();
    float dt = (float)frames / f->sample_rate;
    for (int k = 0; k < 2; ++k) {
        voice *nt = &P->v[k];
        if (!nt->active) continue;
        int q = nt->fade_rate < 0.0f ? Q_LINEAR : quality;
        if (rom_cpu_shed >= 3 && weight < 0.2f) weight = 0.0f;           /* advance only */
        float f0 = nt->fade, f1 = clampf(nt->fade + nt->fade_rate * dt, 0.0f, 1.0f);
        int alive = 0;
        for (int i = 0; i < nt->n; ++i) {
            layer *L = &nt->l[i];
            if (L->stage == ST_DONE) continue;
            float a0 = L->amp, a1 = rom_layer_env(L, dt, attack_scale, release_scale);
            float inc = rom_layer_inc(L, note, f->sample_rate);
            float g0 = a0 * L->gain * f0 * weight, g1 = a1 * L->gain * f1 * weight;
            if (vari) {
                window w;
                vari_window(L->z, position, length, smooth, &w);
                render_vari(L, inc, &w, g0, g1, acc, frames, q);
            } else {
                render_rom(L, inc, nt->released, g0, g1, acc, frames, q);
            }
            alive |= L->stage != ST_DONE;
        }
        nt->fade = f1;
        if (!alive || (nt->fade_rate < 0.0f && f1 <= 0.0f)) nt->active = 0;
        else if (nt->fade_rate > 0.0f && f1 >= 1.0f) nt->fade_rate = 0.0f;
    }
}

static int same_zones(const part *P, const rom_zone *const *zs, int n)
{
    if (n != P->zone_n) return 0;
    for (int i = 0; i < n; ++i) if (zs[i] != P->zones[i]) return 0;
    return 1;
}

/* VARI: keep the part playing the program's zones for the current key. */
/* max_layers: VARIROM plays every SF2 layer; MULTIVARI only the first per
   part (four free-running parts with crossfade heads would not fit the audio
   block at a note start otherwise). */
static void vari_follow(part *P, int program, int key, int velocity, int restart, float position, float length, float smooth,
                        int max_layers)
{
    const rom_zone *zs[LAYERS];
    int n = rombank_find(program, key, velocity, zs, max_layers);
    int playing = P->v[P->cur].active;
    if (!restart && playing && same_zones(P, zs, n)) return;
    for (int i = 0; i < n; ++i) P->zones[i] = zs[i];
    P->zone_n = n;
    if (restart || !playing) part_start(P, zs, n, velocity, 0, 0.0f, 0.0f, 0.0f, smooth, 0.002f);
    else part_start(P, zs, n, velocity, 0, -1.0f, position, length, smooth, SWITCH_S);
}

static void reset(void)
{
    rom_sinc_init();
    for (int p = 0; p < PARTS; ++p) {
        parts[p].v[0].active = parts[p].v[1].active = 0;
        parts[p].zone_n = 0;
        parts[p].cur = 0;
    }
    tone_lp = 0.0f;
}

void rom_tone(float *state, float color, float sample_rate, const float *in, float *out, unsigned frames)
{
    float g = exp2f_fast((2.0f * clampf(color, 0.0f, 1.0f) - 1.0f) * 2.5f);
    float k = TONE_K * 134375.0f / sample_rate, lp = *state;
    for (unsigned i = 0; i < frames; ++i) {
        lp += k * (in[i] - lp);
        out[i] = lp + g * (in[i] - lp);
    }
    *state = lp;
}

static void tone(const model_frame *f, const float *acc, float *out, unsigned frames)
{
    rom_tone(&tone_lp, f->color, f->sample_rate, acc, out, frames);
}

int rom_silent(float *out, unsigned frames)
{
    if (!flash_guard_busy()) return 0;
    for (unsigned i = 0; i < frames; ++i) out[i] = 0.0f;
    return 1;
}

static void render_one(const model_frame *f, float *out, unsigned frames, int vari)
{
    if (rom_silent(out, frames)) return;
    float acc[frames];
    for (unsigned i = 0; i < frames; ++i) acc[i] = 0.0f;
    float note = rom_note_number(f->freq_hz);
    int key = rom_key_of(note), program = f->wave_value[0];
    part *P = &parts[0];
    if (vari) {
        vari_follow(P, program, key, f->velocity, f->gate_rising, f->x, f->y, f->timbre, LAYERS);
        part_render(P, note, 1.0f, 1, f->x, f->y, f->timbre, 1.0f, 1.0f, f, acc, frames);
    } else {
        if (f->gate_rising) {
            const rom_zone *zs[LAYERS];
            int n = rombank_find(program, key, f->velocity, zs, LAYERS);
            part_start(P, zs, n, f->velocity, 1, f->timbre, 0.0f, 0.0f, 0.0f, 0.0f);
        }
        if (!f->gate_high) part_release(P);
        part_render(P, note, 1.0f, 0, 0.0f, 0.0f, 0.0f, exp2f_fast(3.0f * clampf(f->x, -1.0f, 1.0f)),
                    exp2f_fast(3.0f * clampf(f->y, -1.0f, 1.0f)), f, acc, frames);
    }
    tone(f, acc, out, frames);
}

/* Multi models: a note starts part A at once and B, C, D one block (0.5 ms)
   apart, so their first flash reads do not all land in one audio block. */
static int8_t pending[PARTS] = {-1, -1, -1, -1};

static void render_multi(const model_frame *f, float *out, unsigned frames, int vari)
{
    if (rom_silent(out, frames)) return;
    if (f->gate_rising) for (int p = 0; p < PARTS; ++p) pending[p] = (int8_t)p;
    float acc[frames];
    for (unsigned i = 0; i < frames; ++i) acc[i] = 0.0f;
    float w[4];
    vector_weights(f->x, f->y, w);
    if (rom_cpu_shed >= 3) {                       /* governor: only the two loudest parts read */
        int a = 0, b = 1;
        if (w[b] > w[a]) { a = 1; b = 0; }
        for (int p = 2; p < PARTS; ++p) {
            if (w[p] > w[a]) { b = a; a = p; }
            else if (w[p] > w[b]) b = p;
        }
        for (int p = 0; p < PARTS; ++p) if (p != a && p != b) w[p] = 0.0f;
    }
    for (int p = 0; p < PARTS; ++p) {
        part *P = &parts[p];
        int program = f->wave_value[p];
        float note = rom_note_number(f->freq_hz * f->ratio[p]);
        int key = rom_key_of(note);
        if (vari) {
            float position = clampf(f->timbre, 0.0f, 1.0f);
            vari_follow(P, program, key, f->velocity, pending[p] == 0, position, 0.0f, 0.5f, 1);
            part_render(P, note, w[p], 1, position, 0.0f, 0.5f, 1.0f, 1.0f, f, acc, frames);
        } else {
            if (pending[p] == 0) {
                const rom_zone *zs[LAYERS];
                int n = rombank_find(program, key, f->velocity, zs, LAYERS);
                part_start(P, zs, n, f->velocity, 1, f->timbre, 0.0f, 0.0f, 0.0f, 0.0f);
            }
            if (!f->gate_high && pending[p] < 0) part_release(P);
            part_render(P, note, w[p], 0, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, f, acc, frames);
        }
    }
    for (int p = 0; p < PARTS; ++p) if (pending[p] >= 0) --pending[p];
    tone(f, acc, out, frames);
}

/* ---------- BENT: the ROM bus bent like a circuit-bent drum machine ----------
 * The bend matrix is a reduction of a drum-machine patch bay. Each layer
 * reads its sample as a mask ROM would be read: a 15-bit address counter (A0-A14; every GM
 * sample is shorter than 32768 words) clocked at the sample's own rate times
 * the pitch, a 16-bit word out, the top byte of which is the 8-bit data bus
 * D0-D7, and a clock line toggling once per bus cycle. The output holds each
 * word until the next cycle (no interpolation, as the hardware DAC would).
 * Three macros sweep fixed, repeatable tables of patches:
 *   ROUTE (TIMBRE)  901 positions: a source (A0, D0 or CLK) patched onto an
 *                   address bit through one of 10 transforms; second half adds
 *                   data-to-address bleed; high bits shrink the address window
 *                   (tight loops);
 *   CLOCK (X > 0)   451 positions: a source gating the clock (held cycles),
 *                   with a growing periodic stutter;
 *   DATA (Y > 0)    481 positions: a source patched onto a data bit; second
 *                   half adds address-to-data bleed; high bits crush the word
 *                   down to 1 bit.
 * Position 0 of each (with a 4 % dead zone) is unbent; any bend makes every
 * sample loop instead of ending. Notes, layers, velocity and the SF2 volume
 * envelope are as on MONOROM (WAVE A = INSTRUMENT), COLOR = TONE.
 * The bent addresses jump about, so a block may read at most BUS_BUDGET new
 * 64-byte chunks from flash in all; past that the data bus keeps its last
 * word, like a bus read too early. */
enum { N_OFF, N_A0, N_A14 = N_A0 + 14, N_CLK, N_D0, N_D7 = N_D0 + 7 };
enum { X_COPY, X_INV, X_LOW, X_HIGH, X_AND, X_NAND, X_OR, X_NOR, X_XOR, X_XNOR };
#define ADDR_BITS 15u
#define DATA_BITS 8u
#define CHAPTERS 10u
#define DOMAINS 3u
#define CLOCK_STEPS 15u
#define ROUTE_PER_BLEED (DOMAINS * CHAPTERS * ADDR_BITS)        /* 450 */
#define ROUTE_TABLE (1u + 2u * ROUTE_PER_BLEED)                 /* 901 */
#define DATA_PER_BLEED (DOMAINS * CHAPTERS * DATA_BITS)         /* 240 */
#define DATA_TABLE (1u + 2u * DATA_PER_BLEED)                   /* 481 */
#define CLOCK_TABLE (1u + DOMAINS * CHAPTERS * CLOCK_STEPS)     /* 451 */
#define BUS_SLOTS 8u
#define BUS_BUDGET 24u

typedef struct { uint8_t source, dest, transform; } bent_patch;
typedef struct {
    bent_patch route, data;
    uint8_t route_bleed, data_bleed, reset_bits, bit_depth;
    uint8_t clock_source, clock_transform, clock_div;
    uint8_t active;
} bent_combo;
typedef struct {
    uint32_t tag[BUS_SLOTS];
    int16_t buf[BUS_SLOTS][CHUNK];
    uint32_t cycles;
    uint16_t last_raw;
    float held;
} bent_bus;

static bent_combo combo;
static bent_bus buses[2][LAYERS];          /* part 0's two notes */
static unsigned bus_budget;

static uint8_t domain_node(unsigned d) { return d == 0u ? N_A0 : (d == 1u ? N_D0 : N_CLK); }

static unsigned pick(float norm, unsigned size)
{
    float n = clampf(norm, 0.0f, 1.0f);
    n = n <= 0.04f ? 0.0f : (n - 0.04f) * (1.0f / 0.96f);
    unsigned i = (unsigned)(n * (float)(size - 1u) + 0.5f);
    return i < size ? i : size - 1u;
}

/* The patch for table positions r (ROUTE), c (CLOCK), d (DATA); 0 = none. */
static bent_combo bent_combo_at(unsigned r, unsigned c, unsigned d)
{
    bent_combo k = {{N_OFF, N_OFF, X_COPY}, {N_OFF, N_OFF, X_COPY}, 0, 0, 0, 16, N_OFF, X_COPY, 0, 0};
    k.active = r || c || d;
    if (r) {
        unsigned z = r - 1u, rem = z % ROUTE_PER_BLEED, per = DOMAINS * ADDR_BITS, rem2 = rem % per;
        unsigned bit = rem2 % ADDR_BITS;
        k.route = (bent_patch){domain_node(rem2 / ADDR_BITS), (uint8_t)(N_A0 + bit), (uint8_t)(rem / per)};
        k.route_bleed = z >= ROUTE_PER_BLEED;
        float u = (float)bit / (float)(ADDR_BITS - 1u);
        if (u > 0.5f) k.reset_bits = (uint8_t)(14.0f - (u - 0.5f) * 2.0f * 11.0f);   /* 14 down to 3 */
    }
    if (d) {
        unsigned z = d - 1u, rem = z % DATA_PER_BLEED, per = DOMAINS * DATA_BITS, rem2 = rem % per;
        unsigned bit = rem2 % DATA_BITS;
        k.data = (bent_patch){domain_node(rem2 / DATA_BITS), (uint8_t)(N_D0 + bit), (uint8_t)(rem / per)};
        k.data_bleed = z >= DATA_PER_BLEED;
        float u = (float)bit / (float)(DATA_BITS - 1u);
        if (u > 0.5f) k.bit_depth = (uint8_t)(16.0f - (u - 0.5f) * 2.0f * 15.0f);    /* 16 down to 1 */
    }
    if (c) {
        unsigned z = c - 1u, per = DOMAINS * CLOCK_STEPS, rem = z % per, step = rem % CLOCK_STEPS;
        k.clock_source = domain_node(rem / CLOCK_STEPS);
        k.clock_transform = (uint8_t)(z / per);
        k.clock_div = (uint8_t)((float)step / (float)(CLOCK_STEPS - 1u) * 5.0f + 0.5f);   /* 0 up to 5 */
    }
    return k;
}

/* ROUTE and DATA knob travel follows bent_order.h: every position sorted by
   measured intensity (tools/bent_order.py), mildest first; CLOCK keeps its
   built-in order. */
#include "synth/bent_order.h"

static void bent_update(float route_n, float clock_n, float data_n)
{
    unsigned r = pick(route_n, ROUTE_TABLE), c = pick(clock_n, CLOCK_TABLE), d = pick(data_n, DATA_TABLE);
    combo = bent_combo_at(bent_route_order[r], c, bent_data_order[d]);
}

static uint32_t node_bit(uint8_t node, uint32_t addr, uint16_t raw, uint32_t clk)
{
    if (node >= N_A0 && node <= N_A14) return (addr >> (node - N_A0)) & 1u;
    if (node == N_CLK) return clk;
    if (node >= N_D0 && node <= N_D7) return ((uint32_t)raw >> (8u + (node - N_D0))) & 1u;
    return 0u;
}

static uint32_t transform(uint8_t x, uint32_t src, uint32_t dst)
{
    switch (x) {
    case X_COPY: return src;
    case X_INV: return dst ^ 1u;
    case X_LOW: return 0u;
    case X_HIGH: return 1u;
    case X_AND: return src & dst;
    case X_NAND: return (src & dst) ^ 1u;
    case X_OR: return src | dst;
    case X_NOR: return (src | dst) ^ 1u;
    case X_XOR: return src ^ dst;
    default: return (src ^ dst) ^ 1u;
    }
}

/* One word from the "ROM": the zone's sample at index (budgeted flash reads). */
static uint16_t bus_read(bent_bus *b, const layer *L, uint32_t index)
{
    uint32_t g = L->base + index, chunk = g / CHUNK;
    unsigned k = chunk % BUS_SLOTS;
    if (b->tag[k] != chunk) {
        if (!bus_budget) return b->last_raw;              /* too slow: the bus keeps its last word */
        --bus_budget;
        uint32_t t0 = victor_cycles();
        const volatile uint32_t *src = ROM_FLASH_WORDS(chunk * (2u * CHUNK));
        uint32_t *dst = (uint32_t *)(void *)b->buf[k];
        for (unsigned i = 0; i < CHUNK / 2u; ++i) dst[i] = src[i];
        b->tag[k] = chunk;
        rom_fills = rom_fills + 1u;
        rom_fill_cycles = rom_fill_cycles + (victor_cycles() - t0);
    }
    return (uint16_t)b->buf[k][g % CHUNK];
}

/* One bus cycle: address out, word in, bent; the counter advances unless the
   clock is held. */
static void bus_cycle(layer *L, bent_bus *b, int released)
{
    const rom_zone *z = L->z;
    uint32_t clk = ++b->cycles & 1u;
    uint32_t addr = L->pos;
    if (combo.reset_bits) addr &= (1u << combo.reset_bits) - 1u;
    if (combo.route_bleed) addr ^= (uint32_t)(b->last_raw >> 8) & 0xffu;
    if (combo.route.dest >= N_A0 && combo.route.dest <= N_A14) {
        unsigned bit = combo.route.dest - N_A0;
        uint32_t nb = transform(combo.route.transform, node_bit(combo.route.source, addr, b->last_raw, clk), (addr >> bit) & 1u);
        addr = (addr & ~(1u << bit)) | (nb << bit);
    }
    uint16_t raw = bus_read(b, L, addr % z->length);
    if (combo.data_bleed) raw = (uint16_t)(raw ^ ((addr ^ (addr >> 8)) & 0xffu));
    if (combo.data.dest >= N_D0 && combo.data.dest <= N_D7) {
        unsigned bit = 8u + (combo.data.dest - N_D0);
        uint32_t nb = transform(combo.data.transform, node_bit(combo.data.source, addr, raw, clk), ((uint32_t)raw >> bit) & 1u);
        raw = (uint16_t)((raw & ~(1u << bit)) | (nb << bit));
    }
    if (combo.bit_depth < 16u) raw = (uint16_t)(raw & (0xffffu << (16u - combo.bit_depth)));
    b->last_raw = raw;
    b->held = (float)(int16_t)raw;
    int hold = 0;
    if (combo.clock_source != N_OFF) {
        uint32_t t = transform(combo.clock_transform, node_bit(combo.clock_source, addr, raw, clk), clk);
        hold = t != 0u || (combo.clock_div && (b->cycles & ((1u << combo.clock_div) - 1u)) != 0u);
    }
    if (hold) return;
    uint32_t pos = L->pos + 1u;
    int loop = z->mode == 1 || (z->mode == 3 && !released);
    if (loop && pos >= z->loop_end) pos = z->loop_start;
    else if (pos >= z->length) {
        if (!combo.active) { L->stage = ST_DONE; return; }
        pos = 0;                                           /* bent: the counter wraps */
    }
    L->pos = pos;
}

static void render_bent_layer(layer *L, bent_bus *b, float inc, int released, float g0, float g1, float *acc, unsigned frames)
{
    float frac = L->frac, g = g0, dg = (g1 - g0) / (float)frames;
    for (unsigned i = 0; i < frames && L->stage != ST_DONE; ++i) {
        frac += inc;
        for (int n = 0; frac >= 1.0f && n < 4; ++n) {    /* bus cycles due this output sample */
            frac -= 1.0f;
            bus_cycle(L, b, released);
        }
        if (frac >= 1.0f) frac -= floorf_fast(frac);
        acc[i] += b->held * g;
        g += dg;
    }
    L->frac = frac;
}

static void render_bent(const model_frame *f, float *out, unsigned frames)
{
    if (rom_silent(out, frames)) return;
    float acc[frames];
    for (unsigned i = 0; i < frames; ++i) acc[i] = 0.0f;
    bent_update(f->timbre, f->x > 0.0f ? f->x : 0.0f, f->y > 0.0f ? f->y : 0.0f);
    bus_budget = rom_cpu_shed >= 2 ? BUS_BUDGET / 4u : (rom_cpu_shed ? BUS_BUDGET / 2u : BUS_BUDGET);
    if (bus_budget > rom_fill_budget) bus_budget = rom_fill_budget;
    float note = rom_note_number(f->freq_hz), dt = (float)frames / f->sample_rate;
    part *P = &parts[0];
    if (f->gate_rising) {
        const rom_zone *zs[LAYERS];
        int n = rombank_find(f->wave_value[0], rom_key_of(note), f->velocity, zs, LAYERS);
        part_start(P, zs, n, f->velocity, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        for (int i = 0; i < n; ++i) {
            bent_bus *b = &buses[P->cur][i];
            for (unsigned k = 0; k < BUS_SLOTS; ++k) b->tag[k] = 0xffffffffu;
            b->cycles = 0;
            b->last_raw = 0;
            b->held = 0.0f;
            P->v[P->cur].l[i].frac = 1.0f;                 /* first word on the first sample */
        }
    }
    if (!f->gate_high) part_release(P);
    for (int k = 0; k < 2; ++k) {
        voice *nt = &P->v[k];
        if (!nt->active) continue;
        float f0 = nt->fade, f1 = clampf(nt->fade + nt->fade_rate * dt, 0.0f, 1.0f);
        int alive = 0;
        for (int i = 0; i < nt->n; ++i) {
            layer *L = &nt->l[i];
            if (L->stage == ST_DONE) continue;
            float a0 = L->amp, a1 = rom_layer_env(L, dt, 1.0f, 1.0f);
            float inc = rom_layer_inc(L, note, f->sample_rate);
            render_bent_layer(L, &buses[k][i], inc, nt->released, a0 * L->gain * f0, a1 * L->gain * f1, acc, frames);
            alive |= L->stage != ST_DONE;
        }
        nt->fade = f1;
        if (!alive || (nt->fade_rate < 0.0f && f1 <= 0.0f)) nt->active = 0;
    }
    tone(f, acc, out, frames);
}

static void render_monorom(const model_frame *f, float *out, unsigned frames) { render_one(f, out, frames, 0); }
static void render_varirom(const model_frame *f, float *out, unsigned frames) { render_one(f, out, frames, 1); }
static void render_multirom(const model_frame *f, float *out, unsigned frames) { render_multi(f, out, frames, 0); }
static void render_multivari(const model_frame *f, float *out, unsigned frames) { render_multi(f, out, frames, 1); }

const model_desc model_monorom = {
    "MONOROM", reset, render_monorom, {"START", "TONE", "ATTACK", "RELEASE"}, {"INSTRUMENT", 0, 0, 0},
    rombank_names, ROM_PROGRAMS, 0,
};
const model_desc model_multirom = {
    "MULTIROM", reset, render_multirom, {"START", "TONE", "VECTOR X", "VECTOR Y"}, {"PART A", "PART B", "PART C", "PART D"},
    rombank_names, ROM_PROGRAMS, 4,
};
const model_desc model_varirom = {
    "VARIROM", reset, render_varirom, {"SMOOTH", "TONE", "POSITION", "LENGTH"}, {"INSTRUMENT", 0, 0, 0},
    rombank_names, ROM_PROGRAMS, 0,
};
const model_desc model_bent = {
    "BENT", reset, render_bent, {"ROUTE", "TONE", "CLOCK", "DATA"}, {"INSTRUMENT", 0, 0, 0},
    rombank_names, ROM_PROGRAMS, 0,
};
const model_desc model_multivari = {
    "MULTIVARI", reset, render_multivari, {"POSITION", "TONE", "VECTOR X", "VECTOR Y"}, {"PART A", "PART B", "PART C", "PART D"},
    rombank_names, ROM_PROGRAMS, 4,
};
