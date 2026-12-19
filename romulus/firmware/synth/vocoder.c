/* VOCODER: one GM sample's spectral envelope imposed on another sound.
 * MODULATOR (WAVE A) plays at its own pitch (key 60), looping, and restarts
 * on a gate; the CARRIER follows V/OCT: a saw, blended towards CARRIER (WAVE
 * B), another sample. A 14-band filterbank (130 Hz .. 7.5 kHz, log spaced)
 * follows the modulator's band levels and applies them to the carrier's
 * bands. Everything runs at a quarter of the audio rate (33.6 kHz) and is
 * interpolated back up.
 * TIMBRE = SHIFT (carrier bands moved up to 1.5 octaves: formant shift),
 * COLOR = SIBILANCE (the modulator's top band passed through), X = CARRIER
 * (left half: saw; towards the right: the WAVE B sample), Y = RELEASE of the
 * band followers (5 ms .. 300 ms; centre ~40 ms). */
#include "synth/model.h"
#include "synth/romcore.h"
#include "mathx.h"

#define BANDS 14
#define DEC 4

typedef struct { float b0, b2, a1, a2; } bp;              /* band-pass, b1 = 0 */
typedef struct { float x1, x2, y1, y2; } bp_state;

static bp mod_bp[BANDS], car_bp[BANDS];
static bp_state ms[BANDS], cs[BANDS];
static float env[BANDS], shift_built = -1.0f, rate_built;
static layer mod, car;
static int mod_on, car_on, car_prog = -1, car_key = -1;
static float saw_ph, prev_out, cur_out, hp_x, hp_y, sib_lp, tone_lp;
static uint32_t sub;

static void design(bp *b, float hz, float rate, float q)
{
    float w = clampf(hz / rate, 0.0005f, 0.45f);
    float s = sin2pi(w), c = sin2pi(w + 0.25f), alpha = s / (2.0f * q), a0 = 1.0f + alpha;
    b->b0 = alpha / a0;
    b->b2 = -alpha / a0;
    b->a1 = -2.0f * c / a0;
    b->a2 = (1.0f - alpha) / a0;
}

static inline float run(const bp *b, bp_state *s, float x)
{
    float y = b->b0 * x + b->b2 * s->x2 - b->a1 * s->y1 - b->a2 * s->y2;
    s->x2 = s->x1; s->x1 = x;
    s->y2 = s->y1; s->y1 = y;
    return y;
}

static float band_hz(int k) { return 130.0f * exp2f_fast((float)k * (5.85f / (float)(BANDS - 1))); }

static void reset(void)
{
    for (int k = 0; k < BANDS; ++k) { ms[k] = cs[k] = (bp_state){0}; env[k] = 0.0f; }
    shift_built = -1.0f;
    mod_on = car_on = 0;
    car_prog = car_key = -1;
    saw_ph = prev_out = cur_out = hp_x = hp_y = sib_lp = tone_lp = 0.0f;
    sub = 0;
}

/* One sample of a looping layer at increment inc (cubic). */
static float loop_read(layer *L, float inc)
{
    const rom_zone *z = L->z;
    float v = stream_cubic(&L->head[0], L->base, L->pos, L->frac, z->length - 1u);
    L->frac += inc;
    uint32_t s = (uint32_t)L->frac;
    L->pos += s;
    L->frac -= (float)s;
    if (z->mode) { while (L->pos >= z->loop_end) L->pos -= z->loop_end - z->loop_start; }
    else if (L->pos + 2u >= z->length) L->pos = 0;
    return v * (1.0f / 32768.0f);
}

static void render(const model_frame *f, float *out, unsigned frames)
{
    if (rom_silent(out, frames)) return;
    float sr = f->sample_rate, rate = sr / (float)DEC, note = rom_note_number(f->freq_hz);
    float shift = exp2f_fast(1.5f * clampf(f->timbre, 0.0f, 1.0f));
    float sib = 0.5f * clampf(f->color, 0.0f, 1.0f);
    float carrier_mix = f->x > 0.0f ? clampf(f->x, 0.0f, 1.0f) : 0.0f;
    float release = 0.005f * exp2f_fast(3.9f * (clampf(f->y, -1.0f, 1.0f) + 1.0f));
    float att_k = 1.0f - exp2f_fast(-1.4427f / (0.001f * rate)), rel_k = 1.0f - exp2f_fast(-1.4427f / (release * rate));
    if (shift_built != shift || rate_built != rate) {
        for (int k = 0; k < BANDS; ++k) {
            design(&mod_bp[k], band_hz(k), rate, 3.5f);
            design(&car_bp[k], band_hz(k) * shift, rate, 3.5f);
        }
        shift_built = shift;
        rate_built = rate;
    }
    const rom_zone *zs[1];
    if (f->gate_rising || !mod_on) {
        if (rombank_find(f->wave_value[0], 60, 127, zs, 1)) { rom_layer_start(&mod, zs[0], 0, 127, 0); mod_on = 1; }
    }
    int key = rom_key_of(note);
    if (carrier_mix > 0.0f && (f->wave_value[1] != car_prog || key != car_key || !car_on)) {
        if (rombank_find(f->wave_value[1], key, 127, zs, 1)) {
            if (!car_on || car.z != zs[0]) rom_layer_start(&car, zs[0], 0, 127, 0);
            car_on = 1;
        }
        car_prog = f->wave_value[1];
        car_key = key;
    }
    float minc = mod_on ? rom_layer_inc(&mod, 60.0f, rate) : 0.0f;
    float cinc = car_on ? rom_layer_inc(&car, note, rate) : 0.0f;
    float sinc_ = f->freq_hz / rate, skh = 6.2831853f * 5000.0f / rate;
    for (unsigned i = 0; i < frames; ++i) {
        if (sub == 0) {                                   /* one filterbank step every DEC samples */
            float m = mod_on ? loop_read(&mod, minc) : 0.0f;
            /* Carrier: PolyBLEP saw, blended towards the sample. */
            saw_ph += sinc_;
            if (saw_ph >= 1.0f) saw_ph -= 1.0f;
            float c = 2.0f * saw_ph - 1.0f;
            if (saw_ph < sinc_) { float t = saw_ph / sinc_; c -= t + t - t * t - 1.0f; }
            else if (saw_ph > 1.0f - sinc_) { float t = (saw_ph - 1.0f) / sinc_; c -= t * t + t + t + 1.0f; }
            if (carrier_mix > 0.0f && car_on) c += carrier_mix * (4.0f * loop_read(&car, cinc) - c);
            float y = 0.0f;
            for (int k = 0; k < BANDS; ++k) {
                float a = fabsf_fast(run(&mod_bp[k], &ms[k], m));
                env[k] += (a > env[k] ? att_k : rel_k) * (a - env[k]);
                y += run(&car_bp[k], &cs[k], c) * env[k];
            }
            /* Sibilance: the modulator above ~5 kHz, passed straight through. */
            sib_lp += skh * (m - sib_lp);
            y = 1.5f * y + sib * (m - sib_lp);
            y = y * (27.0f + y * y) / (27.0f + 9.0f * y * y);   /* soft limit near +-1 */
            y = clampf(y, -1.0f, 1.0f);
            prev_out = cur_out;
            cur_out = y;
        }
        float t = (float)(sub + 1u) * (1.0f / (float)DEC);
        float v = prev_out + t * (cur_out - prev_out);    /* back up to the audio rate */
        float hp = v - hp_x + 0.998f * hp_y;
        hp_x = v;
        hp_y = hp;
        out[i] = hp;
        sub = (sub + 1u) % DEC;
    }
    rom_tone(&tone_lp, 0.5f, sr, out, out, frames);
}

const model_desc model_vocoder = {
    "VOCODER", reset, render, {"SHIFT", "SIBILANCE", "CARRIER", "RELEASE"}, {"MODULATOR", "CARRIER", 0, 0},
    rombank_names, ROM_PROGRAMS, 0, 0, 0, 0, 0,
};
