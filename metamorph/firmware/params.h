/* Parameter registry. IDs are stable storage keys: never renumber or reuse
 * one; append new parameters with new IDs. Base values are normalised 0..1;
 * descriptors map them to display units. */
#ifndef MACRO_PARAMS_H
#define MACRO_PARAMS_H
#include <stdint.h>

typedef enum {
    P_MODEL = 0,          /* enum: synthesis model */
    P_COARSE = 1,         /* semitones */
    P_FINE = 2,           /* cents */
    P_LEVEL = 3,          /* output level */
    P_TIMBRE = 4,         /* model macro 1 */
    P_COLOR = 5,          /* model macro 2 */
    P_VEC_X = 6,          /* vector position */
    P_VEC_Y = 7,
    P_WAVE_A = 8,         /* factory wave groups 0..125 */
    P_WAVE_B = 9,
    P_WAVE_C = 10,
    P_WAVE_D = 11,
    /* Previously unused v2 slots. Zero from older patches means JOY. */
    P_X_OUT_MODE = 12, P_Y_OUT_MODE = 13,
    P_X_OUT_CV = 14, P_Y_OUT_CV = 15,
    P_LFO1_RATE = 16, P_LFO1_SHAPE = 17, P_LFO1_WIDTH = 18, P_LFO1_PHASE = 19,
    P_LFO1_RESET = 20, P_LFO1_POLARITY = 21, P_LFO1_SMOOTH = 22, P_LFO1_AXIS = 23,
    /* LFO n: P_LFO1_* + 8 * (n - 1), up to LFO 4 (IDs 16..47) */
    P_ENV1_MODE = 48, P_ENV1_ATTACK = 49, P_ENV1_DECAY = 50, P_ENV1_SUSTAIN = 51,
    P_ENV1_RELEASE = 52, P_ENV1_CURVE = 53, P_ENV1_RETRIG = 54, P_ENV1_AXIS = 55,
    /* ENV n: P_ENV1_* + 8 * (n - 1), up to ENV 4 (IDs 48..79) */
    /* TUNE page (80..86). */
    P_KNOB_RANGE = 80,    /* octaves covered by the V/OCT knob */
    P_KNOB_BASE = 81,     /* note at the knob's minimum (MIDI number) */
    P_TRANSPOSE = 82,     /* semitones */
    P_QUANTIZE = 83,      /* old 7-scale QUANTIZE: kept for patches; see P_SCALE */
    P_LOW_FREQ = 84,      /* enum: shift down 7 octaves */
    P_MIDI_PITCH = 85,    /* enum: MIDI notes transpose (relative to C4) */
    P_MIDI_CHANNEL = 86,  /* 0 = omni, 1..16 */
    /* I/O page: input conditioning, 4 per input (88..111), for JOY X, JOY Y,
       X IN, Y IN, FM IN, FM KNOB in that order. */
    P_IN1_POLARITY = 88, P_IN1_RESPONSE = 89, P_IN1_SMOOTH = 90, P_IN1_OFFSET = 91,
    /* FX page (112..119): chorus (Rings) into reverb (Warps Symbiote). */
    P_CHORUS_MIX = 112, P_CHORUS_RATE = 113, P_CHORUS_DEPTH = 114,
    P_REVERB_TYPE = 115, P_REVERB_AMOUNT = 116, P_REVERB_TIME = 117,
    P_REVERB_DIFFUSION = 118, P_REVERB_FILTER = 119,
    /* SEQ page (120..130): step sequencer / arpeggiator (seq.c). */
    P_SEQ_MODE = 120,     /* enum: OFF, SEQ, ARP */
    P_SEQ_CLOCK = 121,    /* enum: INTERNAL, GATE IN, MIDI */
    P_SEQ_BPM = 122,
    P_SEQ_RATE = 123,     /* enum: steps per beat */
    P_SEQ_LENGTH = 124,   /* steps (SEQ) */
    P_SEQ_GATE = 125,     /* gate length, % of a step */
    P_SEQ_SWING = 126,
    P_SEQ_DIRECTION = 127,
    P_ARP_PATTERN = 128,
    P_ARP_OCTAVES = 129,
    P_ARP_CHORD = 130,    /* notes when no MIDI keys are held */
    /* Morph toward another slot's sound (hold SAVE > MORPH TO). */
    P_MORPH = 131,
    P_MORPH_TARGET = 132, /* 0 = off, 1..64 = slot */
    /* FLT page (133..137): filter after the model (filter.c). */
    P_FILTER_TYPE = 133,  /* enum: OFF, LP 12, LP 24, BP, HP */
    P_FILTER_CUTOFF = 134,
    P_FILTER_RES = 135,
    P_FILTER_KEYTRACK = 136,
    P_FILTER_DRIVE = 137,
    P_FILTER_SPREAD = 138, /* FORMANT spacing, COMB damping, PHASER spacing */
    P_FILTER_INPUT = 139,  /* level into the filter (before DRIVE) */
    /* I/O page: LEVEL (attenuverter) per input, same order as P_IN1_* (140..145). */
    P_IN1_LEVEL = 140,
    /* DLY tab (146..152): delay between chorus and reverb (delay.c). */
    P_DLY_TYPE = 146,
    P_DLY_TIME = 147,
    P_DLY_SYNC = 148,     /* enum: OFF or a note value at the SEQ BPM */
    P_DLY_FEEDBACK = 149,
    P_DLY_MIX = 150,
    P_DLY_TONE = 151,
    P_DLY_MOD = 152,
    /* DYN tab (153..158): compressor / limiter after the reverb (dyn.c). */
    P_DYN_TYPE = 153,     /* enum: OFF, COMP, LIMIT */
    P_DYN_THRESH = 154,   /* dB; LIMIT: the ceiling */
    P_DYN_RATIO = 155,
    P_DYN_ATTACK = 156,
    P_DYN_RELEASE = 157,
    P_DYN_MAKEUP = 158,   /* dB; LIMIT: drive into it */
    P_VOLUME = 159,       /* I/O page: the patch's output volume, last in the chain */
    /* VECTOR: each wave's own tuning, as on the original Victor (160..167). */
    P_WAVE_A_COARSE = 160, P_WAVE_B_COARSE = 161, P_WAVE_C_COARSE = 162, P_WAVE_D_COARSE = 163,
    P_WAVE_A_FINE = 164, P_WAVE_B_FINE = 165, P_WAVE_C_FINE = 166, P_WAVE_D_FINE = 167,
    /* TUNE page: QUANTIZE scale, 0 OFF .. 32 (scales.h). Replaces P_QUANTIZE
       (old patches are translated on load). */
    P_SCALE = 168,
    P_COUNT = 169,
} param_id;

#define LFO_PARAM(n, p) ((param_id)((p) + 8 * (n)))   /* n = 0..3 */
#define IN_PARAM(n, p) ((param_id)((p) + 4 * (n)))    /* n = 0..5 */
#define IN_LEVEL(n) ((param_id)(P_IN1_LEVEL + (n)))     /* n = 0..5 */
#define WAVE_COARSE(n) ((param_id)(P_WAVE_A_COARSE + (n))) /* n = 0..3 (A-D) */
#define WAVE_FINE(n) ((param_id)(P_WAVE_A_FINE + (n)))
#define INPUT_COUNT 6
#define ENV_PARAM(n, p) ((param_id)((p) + 8 * (n)))

typedef enum { UNIT_NONE, UNIT_HZ, UNIT_SEC, UNIT_SEMI, UNIT_CENT, UNIT_PCT, UNIT_DEG, UNIT_ENUM, UNIT_NOTE, UNIT_OCT, UNIT_MS, UNIT_DB, UNIT_RATIO } param_unit;
typedef enum { CURVE_LIN, CURVE_EXP, CURVE_INT } param_curve;

typedef struct {
    const char *name;       /* <= 10 characters, shown on screen */
    param_unit unit;
    param_curve curve;
    float min, max;         /* display units; CURVE_EXP requires min > 0 */
    float def;              /* default, in display units */
    float smooth_ms;        /* engine smoothing time constant; 0 = none */
    uint8_t modulatable;
    const char *const *labels;  /* UNIT_ENUM: max - min + 1 labels */
} param_desc;

const param_desc *param_get(param_id id);   /* NULL for unused IDs */
float param_to_value(param_id id, float norm);     /* normalised -> units */
float param_from_value(param_id id, float value);  /* units -> normalised */
float param_default_norm(param_id id);
/* Snap a normalised value to the parameter's valid steps (integer/enum). */
float param_quantise(param_id id, float norm);

#endif
