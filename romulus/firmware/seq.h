/* SEQ page: step sequencer and arpeggiator, run by the engine once per audio
 * block (interrupt). It produces a pitch offset, a gate and retrigger, and
 * the SEQ modulation source. Clock: internal BPM, GATE IN pulses, or MIDI
 * clock (24 ppqn). */
#ifndef MACRO_SEQ_H
#define MACRO_SEQ_H
#include <stdint.h>
#include "engine.h"

typedef enum { SEQ_OFF, SEQ_SEQ, SEQ_ARP } seq_mode;
typedef enum { CLOCK_INTERNAL, CLOCK_GATE, CLOCK_MIDI } seq_clock;

typedef struct {
    const int8_t *notes;          /* SEQ_STEPS step notes and flags */
    const uint8_t *flags;
    const float *base;            /* this block's base values (with modulation for GATE / SWING) */
    const float *mod;
    const uint8_t *held;          /* ARP: held MIDI notes, in the order pressed */
    unsigned held_count;
    int gate_in_rising;           /* GATE IN edge (CLOCK_GATE) */
    unsigned midi_ticks;          /* MIDI clock ticks since the last block */
    int midi_start;               /* MIDI START (or CONTINUE) since the last block */
    float dt;
} seq_input;

typedef struct {
    int active;                   /* mode != OFF: the sequencer owns the gate */
    float note;                   /* semitones to add to the pitch */
    int replaces_midi;            /* ARP from held keys: do not also add the MIDI note */
    int gate, retrigger;
    float cv;                     /* SRC_SEQ, -1..1 (+-24 semitones) */
    int step;                     /* step (SEQ) or note index (ARP) now playing */
    unsigned clock_ticks;         /* 24 ppqn ticks of the internal clock this block */
} seq_output;

void seq_process(const seq_input *in, seq_output *out);

#endif
