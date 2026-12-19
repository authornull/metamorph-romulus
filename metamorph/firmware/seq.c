#include "seq.h"
#include "mathx.h"

/* Steps per beat for RATE (1/4, 1/8, 1/8T, 1/16, 1/16T, 1/32). */
static const uint8_t rate_spb[6] = {1, 2, 3, 4, 6, 8};
/* ARP chords (CHORD), semitones above the played pitch; 0xff ends a chord. */
static const uint8_t chords[8][5] = {
    {0, 12, 0xff}, {0, 7, 0xff}, {0, 4, 7, 0xff}, {0, 3, 7, 0xff},
    {0, 4, 7, 11, 0xff}, {0, 3, 7, 10, 0xff}, {0, 4, 7, 10, 0xff}, {0, 5, 7, 0xff},
};

static int mode_prev = SEQ_OFF;
static int counter = -1;           /* steps taken since the start (-1: none yet) */
static int pos;                    /* step / note index playing */
static float phase;                /* INTERNAL: progress through the current step (0..1) */
static float tick_phase;           /* INTERNAL: 24 ppqn clock out */
static float step_time, step_dur = 0.125f;   /* seconds into / length of the current step */
static float since_edge = 0.5f;    /* GATE / MIDI: time since the last step start */
static unsigned midi_tick;         /* MIDI: tick within the step */
static int gate_open, tied, step_on;
static float note_now;
static uint32_t rng = 0x12345678u;

static unsigned rand_below(unsigned n)
{
    rng = rng * 1664525u + 1013904223u;
    return n ? (unsigned)((rng >> 8) % n) : 0u;
}

static int value(const seq_input *in, param_id id)
{
    return (int)param_to_value(id, in->base[id]);
}

static float modulated(const seq_input *in, param_id id)
{
    return param_to_value(id, clampf(in->base[id] + in->mod[id], 0.0f, 1.0f));
}

/* Index for step number k (0, 1, 2, ...) of a cycle of n entries. */
static int index_for(int k, int n, int direction)
{
    if (n <= 1) return 0;
    switch (direction) {
    case 1: return n - 1 - k % n;                                   /* reverse / down */
    case 2: { int p = 2 * n - 2, i = k % p; return i < n ? i : p - i; }   /* ping-pong */
    case 3: return (int)rand_below((unsigned)n);                    /* random */
    default: return k % n;
    }
}

/* ARP notes, as semitone offsets: held keys (relative to C4 = 60) or the
   CHORD above the played pitch, over OCTAVES. Sorted unless AS PLAYED. */
static int arp_notes(const seq_input *in, int8_t *out)
{
    int8_t base[16];
    int n = 0;
    if (in->held_count) {
        for (unsigned i = 0; i < in->held_count && n < 16; ++i) base[n++] = (int8_t)((int)in->held[i] - 60);
    } else {
        int c = value(in, P_ARP_CHORD);
        for (int i = 0; i < 5 && chords[c & 7][i] != 0xff; ++i) base[n++] = (int8_t)chords[c & 7][i];
    }
    if (value(in, P_ARP_PATTERN) != 4)                              /* sort (AS PLAYED keeps order) */
        for (int i = 1; i < n; ++i)
            for (int j = i; j > 0 && base[j - 1] > base[j]; --j) { int8_t t = base[j]; base[j] = base[j - 1]; base[j - 1] = t; }
    int octaves = value(in, P_ARP_OCTAVES), m = 0;
    for (int o = 0; o < octaves; ++o)
        for (int i = 0; i < n && m < 64; ++i) {
            int v = base[i] + 12 * o;
            out[m++] = (int8_t)(v > 60 ? 60 : v);
        }
    return m;
}

/* Start the next step: pick it, set its note, open its gate. */
static void advance(const seq_input *in, int mode, seq_output *out)
{
    ++counter;
    step_time = 0.0f;
    int was_tied = tied && gate_open;
    if (mode == SEQ_ARP) {
        int8_t notes[64];
        int n = arp_notes(in, notes), pattern = value(in, P_ARP_PATTERN);
        int dir = pattern == 1 ? 1 : pattern == 2 ? 2 : pattern == 3 ? 3 : 0;
        pos = index_for(counter, n, dir);
        note_now = n ? (float)notes[pos] : 0.0f;
        step_on = n > 0;
        tied = 0;
    } else {
        int length = value(in, P_SEQ_LENGTH);
        pos = index_for(counter, length, value(in, P_SEQ_DIRECTION));
        step_on = (in->flags[pos] & SEQ_ON) != 0;
        if (step_on) note_now = (float)in->notes[pos];
        tied = step_on && (in->flags[pos] & SEQ_TIE);
    }
    if (step_on) {
        if (!was_tied) out->retrigger = 1;                           /* a tie slides: no new attack */
        gate_open = 1;
    } else {
        gate_open = 0;
    }
}

void seq_process(const seq_input *in, seq_output *out)
{
    int mode = value(in, P_SEQ_MODE);
    out->active = mode != SEQ_OFF;
    out->retrigger = 0;
    out->clock_ticks = 0;
    if (mode != mode_prev) {                                         /* (re)start */
        counter = -1; phase = 0.0f; midi_tick = 0; gate_open = tied = 0;
        mode_prev = mode;
        if (mode != SEQ_OFF && value(in, P_SEQ_CLOCK) == CLOCK_INTERNAL) advance(in, mode, out);
    }
    if (mode == SEQ_OFF) {
        out->note = 0.0f; out->replaces_midi = 0; out->gate = 0; out->cv = 0.0f; out->step = -1;
        return;
    }

    int clock = value(in, P_SEQ_CLOCK), spb = rate_spb[value(in, P_SEQ_RATE) % 6];
    float bpm = (float)value(in, P_SEQ_BPM);
    step_time += in->dt;
    since_edge += in->dt;
    if (clock == CLOCK_INTERNAL) {
        /* Swing lengthens even steps and shortens odd ones (50% = straight). */
        float swing = modulated(in, P_SEQ_SWING) * 0.01f;
        float base_dur = 60.0f / (bpm * (float)spb);
        step_dur = base_dur * 2.0f * ((counter & 1) ? 1.0f - swing : swing);
        phase += in->dt / step_dur;
        if (phase >= 1.0f) { phase -= 1.0f; if (phase > 1.0f) phase = 0.0f; advance(in, mode, out); }
        tick_phase += in->dt * bpm * (24.0f / 60.0f);
        while (tick_phase >= 1.0f) { tick_phase -= 1.0f; ++out->clock_ticks; }
    } else if (clock == CLOCK_GATE) {
        if (in->gate_in_rising) {
            step_dur = clampf(since_edge, 0.01f, 4.0f);              /* gate length follows the clock */
            since_edge = 0.0f;
            advance(in, mode, out);
        }
    } else {
        if (in->midi_start) { counter = -1; midi_tick = 0; }
        unsigned per_step = 24u / spb;
        for (unsigned t = 0; t < in->midi_ticks; ++t) {
            if (midi_tick == 0) {
                step_dur = clampf(since_edge, 0.01f, 4.0f);
                since_edge = 0.0f;
                advance(in, mode, out);
            }
            midi_tick = (midi_tick + 1u) % per_step;
        }
    }

    /* Gate closes after GATE LEN of the step, unless the step is tied. */
    float gate_len = modulated(in, P_SEQ_GATE) * 0.01f;
    if (gate_open && !tied && gate_len < 1.0f && step_time >= gate_len * step_dur) gate_open = 0;

    out->note = note_now;
    out->replaces_midi = mode == SEQ_ARP && in->held_count > 0;
    out->gate = gate_open;
    out->cv = clampf(note_now * (1.0f / 24.0f), -1.0f, 1.0f);
    out->step = counter >= 0 ? pos : -1;
}
