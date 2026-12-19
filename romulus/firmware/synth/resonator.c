/* RESONATOR: a GM sample excites a tuned string. The instrument's attack
 * (WAVE A, the zone for the played key, at its own pitch) is fed into a
 * Karplus-Strong loop tuned to V/OCT: any program becomes a struck, plucked
 * or bowed body.
 * TIMBRE = DAMPING (decay 0.05 s .. 25 s), COLOR = BRIGHTNESS (loop
 * low-pass), X = EXCITER length (2 .. 512 ms of the sample; at the right end
 * the sample keeps exciting while the gate is held: bowed), Y = INHARMONIC
 * (upper half: four allpass stages in the loop stretch the partials, string
 * towards bell). A gate (or MIDI note-on) excites it. */
#include "synth/model.h"
#include "synth/romcore.h"
#include "mathx.h"
#include "victor_dev.h"

#define LINE 4096u                                 /* 33 Hz at 134.375 kHz */

static float line[LINE] VICTOR_SRAM2;
static unsigned wpos;
static float lp, ap_x[4], ap_y[4], dc_x, dc_y, tone_lp;
static layer exc;
static uint32_t exc_age, exc_len;
static int exc_on, bowed;

static void reset(void)
{
    for (unsigned i = 0; i < LINE; ++i) line[i] = 0.0f;
    wpos = 0;
    lp = dc_x = dc_y = tone_lp = 0.0f;
    for (int k = 0; k < 4; ++k) ap_x[k] = ap_y[k] = 0.0f;
    exc_on = 0;
}

static void render(const model_frame *f, float *out, unsigned frames)
{
    if (rom_silent(out, frames)) return;
    float sr = f->sample_rate, note = rom_note_number(f->freq_hz), freq = f->freq_hz;
    float x = clampf(f->x, -1.0f, 1.0f);
    if (f->gate_rising) {
        const rom_zone *zs[1];
        if (rombank_find(f->wave_value[0], rom_key_of(note), f->velocity, zs, 1)) {
            rom_layer_start(&exc, zs[0], 0, f->velocity, 0);
            float v = (float)(f->velocity < 1 ? 1 : f->velocity) * (1.0f / 127.0f);
            exc.gain *= v * v;
            exc_on = 1;
            exc_age = 0;
            exc_len = (uint32_t)(0.002f * exp2f_fast(4.0f * (x + 1.0f)) * sr);
            bowed = x > 0.9f;
        }
    }
    float t60 = 0.05f * exp2f_fast(9.0f * clampf(f->timbre, 0.0f, 1.0f));
    float bright = 0.05f + 0.95f * clampf(f->color, 0.0f, 1.0f);
    float a = f->y > 0.0f ? 0.75f * f->y : 0.0f;
    /* Loop delay, less the low-frequency delay of the filter and allpasses. */
    float delay = sr / (freq > 1.0f ? freq : 1.0f) - (1.0f - bright) / bright - (a > 0.0f ? 4.0f * (1.0f - a) / (1.0f + a) : 0.0f);
    delay = clampf(delay, 2.0f, (float)(LINE - 2u));
    float g = exp2f_fast(-3.3219281f * 3.0f * (1.0f / (freq > 1.0f ? freq : 1.0f)) / t60);   /* -60 dB over t60 */
    float einc = exc_on ? rom_layer_inc(&exc, note, sr) : 0.0f;
    float acc[frames];
    for (unsigned i = 0; i < frames; ++i) {
        float e = 0.0f;
        if (exc_on) {
            const rom_zone *z = exc.z;
            uint32_t last = z->length - 1u;
            int sustain = bowed && f->gate_high;
            if ((!sustain && exc_age >= exc_len) || (!z->mode && exc.pos + 1u >= last)) exc_on = 0;
            else {
                float w = 1.0f;
                if (!sustain && exc_age > exc_len - exc_len / 5u) w = (float)(exc_len - exc_age) / (float)(exc_len / 5u + 1u);
                e = stream_cubic(&exc.head[0], exc.base, exc.pos, exc.frac, last) * exc.gain * w * 0.5f;
                exc.frac += einc;
                uint32_t n = (uint32_t)exc.frac;
                exc.pos += n;
                exc.frac -= (float)n;
                if (z->mode && exc.pos >= z->loop_end) exc.pos -= z->loop_end - z->loop_start;
                ++exc_age;
            }
        }
        /* Fractional delay read (linear), loop filter, allpasses. */
        float rp = (float)wpos - delay + (float)LINE;
        unsigned r0 = (unsigned)rp;
        float fr = rp - (float)r0, s0 = line[r0 & (LINE - 1u)], s1 = line[(r0 + 1u) & (LINE - 1u)];
        float v = s0 + fr * (s1 - s0);
        lp += bright * (v - lp);
        v = lp;
        if (a > 0.0f)
            for (int k = 0; k < 4; ++k) {
                float y = a * (v - ap_y[k]) + ap_x[k];
                ap_x[k] = v;
                ap_y[k] = y;
                v = y;
            }
        float y = e + g * v;
        if (y > 4.0f) y = 4.0f; else if (y < -4.0f) y = -4.0f;
        line[wpos & (LINE - 1u)] = y;
        ++wpos;
        /* DC blocker on the output. */
        float o = y - dc_x + 0.999f * dc_y;
        dc_x = y;
        dc_y = o;
        acc[i] = o * 2.0f;
    }
    rom_tone(&tone_lp, 0.5f, sr, acc, out, frames);
}

const model_desc model_resonator = {
    "RESONATOR", reset, render, {"DAMPING", "BRIGHTNESS", "EXCITER", "INHARMONIC"}, {"EXCITER", 0, 0, 0},
    rombank_names, ROM_PROGRAMS, 0, 0, 0, 0, 0,
};
