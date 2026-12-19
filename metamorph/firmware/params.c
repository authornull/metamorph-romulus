#include "params.h"
#include "mathx.h"
#include "scales.h"

static const char *const model_labels[] = {"VECTOR", "SCAN", "ANALOG", "FOLD", "FM", "STRING", "CHOIR", "VIRTUAL ANALOG", "NOTCHED SAW", "VOSIM", "VOWEL", "GLISSON", "RAW FM", "RING MOD", "TOY OSC", "SAW SQUARE", "DUAL SYNC", "WAVEFOLDER", "SUB OSC", "PHASE WEAVE", "PULSAR", "HARMONICS", "WAVE MORPH", "GRAIN CLOUD", "PARTICLE BURST", "PHASE FLOCK", "REED PIPE", "PLUCKED", "TWO OP FM", "GRAIN FORMANT", "HARMONIC OSC", "SWARM", "FILTER NOISE", "PARTICLES", "WAVETABLE", "PHASE DISTORT", "WAVE TERRAIN", "TWIN GUIDE", "LA", "SUPERSAW", "COMPLEX OSC"};
static const char *const lfo_shape_labels[] = {"SINE", "TRI", "SAW", "RAMP", "PULSE", "S&H", "MOTION"};
static const char *const axis_labels[] = {"X", "Y"};
static const char *const lfo_reset_labels[] = {"FREE", "GATE"};
static const char *const polarity_labels[] = {"BIPOLAR", "UNIPOLAR"};
static const char *const env_mode_labels[] = {"GATE ADSR", "TRIG AD", "MOTION"};
static const char *const quantize_labels[] = {"OFF", "CHROMATIC", "MAJOR", "MINOR", "PENTA MAJ", "PENTA MIN", "WHOLE TONE"};
static const char *const off_on_labels[] = {"OFF", "ON"};
static const char *const response_labels[] = {"LINEAR", "EXP", "LOG"};
static const char *const in_polarity_labels[] = {"BIPOLAR", "UNIPOLAR"};

/* Inputs 0-4 are bipolar by nature (joystick, jacks), input 5 (FM KNOB) is
   unipolar; the default polarity keeps each as it is. */
#define IN_DESCS(n, pol) \
    [P_IN1_POLARITY + 4 * (n)] = {"POLARITY", UNIT_ENUM, CURVE_INT, 0, 1, pol, 0, 0, in_polarity_labels}, \
    [P_IN1_RESPONSE + 4 * (n)] = {"RESPONSE", UNIT_ENUM, CURVE_INT, 0, 2, 0, 0, 0, response_labels}, \
    [P_IN1_SMOOTH + 4 * (n)] = {"SMOOTHING", UNIT_MS, CURVE_LIN, 0, 500, 0, 0, 0, 0}, \
    [P_IN1_OFFSET + 4 * (n)] = {"OFFSET", UNIT_PCT, CURVE_LIN, -100, 100, 0, 0, 0, 0}

static const char *const retrig_labels[] = {"FROM ZERO", "FROM LEVEL", "IGNORE"};
static const char *const output_labels[] = {"JOY", "MATRIX", "CENTER", "X IN", "Y IN", "LFO 1", "LFO 2", "LFO 3", "LFO 4", "ENV 1", "ENV 2", "ENV 3", "ENV 4", "GATE", "STR L", "STR R",
                                             "MIDI PITCH", "SEQ PITCH", "QNT PITCH", "VELOCITY"};

#define LFO_DESCS(n) \
    [P_LFO1_RATE + 8 * (n)] = {"RATE", UNIT_HZ, CURVE_EXP, 0.01f, 50.0f, 1.0f, 20.0f, 1, 0}, \
    [P_LFO1_SHAPE + 8 * (n)] = {"SHAPE", UNIT_ENUM, CURVE_INT, 0, 6, 0, 0, 0, lfo_shape_labels}, \
    [P_LFO1_WIDTH + 8 * (n)] = {"WIDTH", UNIT_PCT, CURVE_LIN, 1, 99, 50, 10.0f, 1, 0}, \
    [P_LFO1_PHASE + 8 * (n)] = {"PHASE", UNIT_DEG, CURVE_LIN, 0, 359, 0, 0, 0, 0}, \
    [P_LFO1_RESET + 8 * (n)] = {"RESET", UNIT_ENUM, CURVE_INT, 0, 1, 0, 0, 0, lfo_reset_labels}, \
    [P_LFO1_POLARITY + 8 * (n)] = {"POLARITY", UNIT_ENUM, CURVE_INT, 0, 1, 0, 0, 0, polarity_labels}, \
    [P_LFO1_SMOOTH + 8 * (n)] = {"S&H SMOOTH", UNIT_PCT, CURVE_LIN, 0, 100, 0, 0, 0, 0}, \
    [P_LFO1_AXIS + 8 * (n)] = {"AXIS", UNIT_ENUM, CURVE_INT, 0, 1, 0, 0, 0, axis_labels}

#define ENV_DESCS(n) \
    [P_ENV1_MODE + 8 * (n)] = {"MODE", UNIT_ENUM, CURVE_INT, 0, 2, 0, 0, 0, env_mode_labels}, \
    [P_ENV1_ATTACK + 8 * (n)] = {"ATTACK", UNIT_SEC, CURVE_EXP, 0.001f, 10.0f, 0.005f, 0, 1, 0}, \
    [P_ENV1_DECAY + 8 * (n)] = {"DECAY", UNIT_SEC, CURVE_EXP, 0.001f, 10.0f, 0.3f, 0, 1, 0}, \
    [P_ENV1_SUSTAIN + 8 * (n)] = {"SUSTAIN", UNIT_PCT, CURVE_LIN, 0, 100, 70, 0, 1, 0}, \
    [P_ENV1_RELEASE + 8 * (n)] = {"RELEASE", UNIT_SEC, CURVE_EXP, 0.001f, 10.0f, 0.4f, 0, 1, 0}, \
    [P_ENV1_CURVE + 8 * (n)] = {"CURVE", UNIT_PCT, CURVE_LIN, -100, 100, 0, 0, 0, 0}, \
    [P_ENV1_RETRIG + 8 * (n)] = {"RETRIGGER", UNIT_ENUM, CURVE_INT, 0, 2, 0, 0, 0, retrig_labels}, \
    [P_ENV1_AXIS + 8 * (n)] = {"AXIS", UNIT_ENUM, CURVE_INT, 0, 1, 0, 0, 0, axis_labels}

static const char *const reverb_labels[] = {"CAVEMAN", "RINGS", "CLOUDS", "ELEMENTS"};
static const char *const seq_mode_labels[] = {"OFF", "SEQ", "ARP"};
static const char *const seq_clock_labels[] = {"INTERNAL", "GATE IN", "MIDI"};
static const char *const seq_rate_labels[] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
static const char *const seq_dir_labels[] = {"FORWARD", "REVERSE", "PING-PONG", "RANDOM"};
static const char *const arp_pattern_labels[] = {"UP", "DOWN", "UP-DOWN", "RANDOM", "AS PLAYED"};
/* Stored as values: append, never reorder (filter.h). */
static const char *const dyn_type_labels[] = {"OFF", "COMP", "LIMIT"};
static const char *const delay_type_labels[] = {"DIGITAL", "BBD", "TAPE", "PING-PONG", "MULTITAP", "REVERSE", "STUTTER", "SHIMMER"};
static const char *const delay_sync_labels[] = {"OFF", "1/32", "1/16T", "1/16", "1/8T", "1/16D", "1/8", "1/4T", "1/8D", "1/4", "1/2T", "1/4D", "1/2"};
static const char *const filter_type_labels[] = {"OFF", "LP 12", "LADDER", "BP", "HP", "NOTCH", "FORMANT", "COMB", "PHASER"};
static const char *const arp_chord_labels[] = {"OCTAVE", "FIFTH", "MAJOR", "MINOR", "MAJ 7", "MIN 7", "DOM 7", "SUS 4"};

static const param_desc descs[P_COUNT] = {
    [P_MODEL] = {"MODEL", UNIT_ENUM, CURVE_INT, 0, 40, 0, 0, 0, model_labels},
    [P_COARSE] = {"COARSE", UNIT_SEMI, CURVE_LIN, -48, 48, 0, 5.0f, 1, 0},
    [P_FINE] = {"FINE", UNIT_CENT, CURVE_LIN, -100, 100, 0, 5.0f, 1, 0},
    [P_LEVEL] = {"LEVEL", UNIT_PCT, CURVE_LIN, 0, 100, 80, 5.0f, 1, 0},
    [P_TIMBRE] = {"TIMBRE", UNIT_PCT, CURVE_LIN, 0, 100, 50, 5.0f, 1, 0},
    [P_COLOR] = {"COLOR", UNIT_PCT, CURVE_LIN, 0, 100, 50, 5.0f, 1, 0},
    [P_VEC_X] = {"X", UNIT_PCT, CURVE_LIN, -100, 100, 0, 2.0f, 1, 0},
    [P_VEC_Y] = {"Y", UNIT_PCT, CURVE_LIN, -100, 100, 0, 2.0f, 1, 0},
    [P_WAVE_A] = {"WAVE A", UNIT_NONE, CURVE_INT, 0, 125, 32, 0, 0, 0},
    [P_WAVE_B] = {"WAVE B", UNIT_NONE, CURVE_INT, 0, 125, 33, 0, 0, 0},
    [P_WAVE_C] = {"WAVE C", UNIT_NONE, CURVE_INT, 0, 125, 34, 0, 0, 0},
    [P_WAVE_D] = {"WAVE D", UNIT_NONE, CURVE_INT, 0, 125, 35, 0, 0, 0},
    [P_X_OUT_MODE] = {"X OUT SRC", UNIT_ENUM, CURVE_INT, 0, 19, 0, 0, 0, output_labels},
    [P_Y_OUT_MODE] = {"Y OUT SRC", UNIT_ENUM, CURVE_INT, 0, 19, 0, 0, 0, output_labels},
    [P_X_OUT_CV] = {"X OUT CV", UNIT_PCT, CURVE_LIN, -100, 100, 0, 0, 1, 0},
    [P_Y_OUT_CV] = {"Y OUT CV", UNIT_PCT, CURVE_LIN, -100, 100, 0, 0, 1, 0},
    LFO_DESCS(0), LFO_DESCS(1), LFO_DESCS(2), LFO_DESCS(3),
    ENV_DESCS(0), ENV_DESCS(1), ENV_DESCS(2), ENV_DESCS(3),
    [P_KNOB_RANGE] = {"KNOB RANGE", UNIT_OCT, CURVE_INT, 1, 10, 5, 0, 0, 0},
    [P_KNOB_BASE] = {"KNOB BASE", UNIT_NOTE, CURVE_INT, 0, 72, 24, 0, 0, 0},
    [P_TRANSPOSE] = {"TRANSPOSE", UNIT_SEMI, CURVE_INT, -24, 24, 0, 0, 0, 0},
    [P_QUANTIZE] = {"QUANT OLD", UNIT_ENUM, CURVE_INT, 0, 6, 0, 0, 0, quantize_labels},   /* patches only */
    [P_SCALE] = {"QUANTIZE", UNIT_ENUM, CURVE_INT, 0, SCALE_COUNT - 1, 0, 0, 0, scale_labels},
    [P_LOW_FREQ] = {"LOW FREQ", UNIT_ENUM, CURVE_INT, 0, 1, 0, 0, 0, off_on_labels},
    [P_MIDI_PITCH] = {"MIDI PITCH", UNIT_ENUM, CURVE_INT, 0, 1, 1, 0, 0, off_on_labels},
    [P_MIDI_CHANNEL] = {"MIDI CHANNEL", UNIT_NONE, CURVE_INT, 0, 16, 0, 0, 0, 0},
    IN_DESCS(0, 0), IN_DESCS(1, 0), IN_DESCS(2, 0), IN_DESCS(3, 0), IN_DESCS(4, 0), IN_DESCS(5, 1),
    /* FX: mixes default to 0 (off), so older patches sound as before. */
    [P_CHORUS_MIX] = {"CHORUS MIX", UNIT_PCT, CURVE_LIN, 0, 100, 0, 0, 1, 0},
    [P_CHORUS_RATE] = {"CHO RATE", UNIT_PCT, CURVE_LIN, 0, 100, 30, 0, 1, 0},
    [P_CHORUS_DEPTH] = {"CHO DEPTH", UNIT_PCT, CURVE_LIN, 0, 100, 50, 0, 1, 0},
    [P_REVERB_TYPE] = {"REVERB", UNIT_ENUM, CURVE_INT, 0, 3, 3, 0, 0, reverb_labels},
    [P_REVERB_AMOUNT] = {"REV AMOUNT", UNIT_PCT, CURVE_LIN, 0, 100, 0, 0, 1, 0},
    [P_REVERB_TIME] = {"REV TIME", UNIT_PCT, CURVE_LIN, 0, 100, 50, 0, 1, 0},
    [P_REVERB_DIFFUSION] = {"DIFFUSION", UNIT_PCT, CURVE_LIN, 0, 100, 62.5f, 0, 1, 0},
    [P_REVERB_FILTER] = {"REV FILTER", UNIT_PCT, CURVE_LIN, 0, 100, 70, 0, 1, 0},
    [P_SEQ_MODE] = {"MODE", UNIT_ENUM, CURVE_INT, 0, 2, 0, 0, 0, seq_mode_labels},
    [P_SEQ_CLOCK] = {"CLOCK", UNIT_ENUM, CURVE_INT, 0, 2, 0, 0, 0, seq_clock_labels},
    [P_SEQ_BPM] = {"BPM", UNIT_NONE, CURVE_INT, 30, 300, 120, 0, 0, 0},
    [P_SEQ_RATE] = {"RATE", UNIT_ENUM, CURVE_INT, 0, 5, 3, 0, 0, seq_rate_labels},
    [P_SEQ_LENGTH] = {"LENGTH", UNIT_NONE, CURVE_INT, 1, 16, 8, 0, 0, 0},
    [P_SEQ_GATE] = {"GATE LEN", UNIT_PCT, CURVE_LIN, 5, 100, 50, 0, 1, 0},
    [P_SEQ_SWING] = {"SWING", UNIT_PCT, CURVE_LIN, 50, 75, 50, 0, 1, 0},
    [P_SEQ_DIRECTION] = {"DIRECTION", UNIT_ENUM, CURVE_INT, 0, 3, 0, 0, 0, seq_dir_labels},
    [P_ARP_PATTERN] = {"PATTERN", UNIT_ENUM, CURVE_INT, 0, 4, 0, 0, 0, arp_pattern_labels},
    [P_ARP_OCTAVES] = {"OCTAVES", UNIT_NONE, CURVE_INT, 1, 4, 1, 0, 0, 0},
    [P_ARP_CHORD] = {"CHORD", UNIT_ENUM, CURVE_INT, 0, 7, 2, 0, 0, arp_chord_labels},
    [P_MORPH] = {"MORPH", UNIT_PCT, CURVE_LIN, 0, 100, 0, 0, 1, 0},
    [P_MORPH_TARGET] = {"MORPH TO", UNIT_NONE, CURVE_INT, 0, 64, 0, 0, 0, 0},
    /* Filter: OFF by default, so older patches sound as before. */
    [P_FILTER_TYPE] = {"TYPE", UNIT_ENUM, CURVE_INT, 0, 8, 0, 0, 0, filter_type_labels},
    [P_FILTER_CUTOFF] = {"CUTOFF", UNIT_HZ, CURVE_EXP, 20.0f, 20000.0f, 20000.0f, 0, 1, 0},
    [P_FILTER_RES] = {"RESONANCE", UNIT_PCT, CURVE_LIN, 0, 100, 0, 0, 1, 0},
    [P_FILTER_KEYTRACK] = {"KEY TRACK", UNIT_PCT, CURVE_LIN, 0, 100, 0, 0, 0, 0},
    [P_FILTER_DRIVE] = {"DRIVE", UNIT_PCT, CURVE_LIN, 0, 100, 0, 0, 1, 0},
    [P_FILTER_SPREAD] = {"SPREAD", UNIT_PCT, CURVE_LIN, 0, 100, 50, 0, 1, 0},
    [P_FILTER_INPUT] = {"INPUT", UNIT_PCT, CURVE_LIN, 0, 100, 100, 0, 1, 0},
    /* Input LEVEL: attenuverter, 100% (default) leaves each input as it was. */
    [P_IN1_LEVEL] = {"LEVEL", UNIT_PCT, CURVE_LIN, -100, 100, 100, 0, 0, 0},
    [P_IN1_LEVEL + 1] = {"LEVEL", UNIT_PCT, CURVE_LIN, -100, 100, 100, 0, 0, 0},
    [P_IN1_LEVEL + 2] = {"LEVEL", UNIT_PCT, CURVE_LIN, -100, 100, 100, 0, 0, 0},
    [P_IN1_LEVEL + 3] = {"LEVEL", UNIT_PCT, CURVE_LIN, -100, 100, 100, 0, 0, 0},
    [P_IN1_LEVEL + 4] = {"LEVEL", UNIT_PCT, CURVE_LIN, -100, 100, 100, 0, 0, 0},
    [P_IN1_LEVEL + 5] = {"LEVEL", UNIT_PCT, CURVE_LIN, -100, 100, 100, 0, 0, 0},
    /* Delay: MIX 0 (default) bypasses it, so older patches sound as before. */
    [P_DLY_TYPE] = {"TYPE", UNIT_ENUM, CURVE_INT, 0, 7, 0, 0, 0, delay_type_labels},
    [P_DLY_TIME] = {"TIME", UNIT_SEC, CURVE_EXP, 0.01f, 0.97f, 0.35f, 0, 1, 0},
    [P_DLY_SYNC] = {"SYNC", UNIT_ENUM, CURVE_INT, 0, 12, 0, 0, 0, delay_sync_labels},
    [P_DLY_FEEDBACK] = {"FEEDBACK", UNIT_PCT, CURVE_LIN, 0, 100, 35, 0, 1, 0},
    [P_DLY_MIX] = {"MIX", UNIT_PCT, CURVE_LIN, 0, 100, 0, 0, 1, 0},
    [P_DLY_TONE] = {"TONE", UNIT_PCT, CURVE_LIN, 0, 100, 60, 0, 1, 0},
    [P_DLY_MOD] = {"MOD", UNIT_PCT, CURVE_LIN, 0, 100, 25, 0, 1, 0},
    [P_DYN_TYPE] = {"TYPE", UNIT_ENUM, CURVE_INT, 0, 2, 0, 0, 0, dyn_type_labels},
    [P_DYN_THRESH] = {"THRESHOLD", UNIT_DB, CURVE_LIN, -40, 0, -12, 0, 1, 0},
    [P_DYN_RATIO] = {"RATIO", UNIT_RATIO, CURVE_EXP, 1, 20, 4, 0, 1, 0},
    [P_DYN_ATTACK] = {"ATTACK", UNIT_MS, CURVE_EXP, 1, 100, 10, 0, 1, 0},
    [P_DYN_RELEASE] = {"RELEASE", UNIT_MS, CURVE_EXP, 10, 2000, 150, 0, 1, 0},
    [P_DYN_MAKEUP] = {"MAKEUP", UNIT_DB, CURVE_LIN, 0, 24, 0, 0, 1, 0},
    [P_VOLUME] = {"VOLUME", UNIT_PCT, CURVE_LIN, 0, 100, 100, 0, 1, 0},
    [P_WAVE_A_COARSE] = {"A COARSE", UNIT_SEMI, CURVE_INT, -24, 24, 0, 0, 1, 0},
    [P_WAVE_B_COARSE] = {"B COARSE", UNIT_SEMI, CURVE_INT, -24, 24, 0, 0, 1, 0},
    [P_WAVE_C_COARSE] = {"C COARSE", UNIT_SEMI, CURVE_INT, -24, 24, 0, 0, 1, 0},
    [P_WAVE_D_COARSE] = {"D COARSE", UNIT_SEMI, CURVE_INT, -24, 24, 0, 0, 1, 0},
    [P_WAVE_A_FINE] = {"A FINE", UNIT_CENT, CURVE_LIN, -100, 100, 0, 5.0f, 1, 0},
    [P_WAVE_B_FINE] = {"B FINE", UNIT_CENT, CURVE_LIN, -100, 100, 0, 5.0f, 1, 0},
    [P_WAVE_C_FINE] = {"C FINE", UNIT_CENT, CURVE_LIN, -100, 100, 0, 5.0f, 1, 0},
    [P_WAVE_D_FINE] = {"D FINE", UNIT_CENT, CURVE_LIN, -100, 100, 0, 5.0f, 1, 0},
};

const param_desc *param_get(param_id id)
{
    if ((unsigned)id >= P_COUNT || !descs[id].name) return 0;
    return &descs[id];
}

float param_to_value(param_id id, float norm)
{
    const param_desc *d = param_get(id);
    if (!d) return 0.0f;
    norm = clampf(norm, 0.0f, 1.0f);
    if (d->curve == CURVE_EXP) return d->min * exp2f_fast(norm * log2f_fast(d->max / d->min));
    float v = d->min + norm * (d->max - d->min);
    return d->curve == CURVE_INT ? roundf_fast(v) : v;
}

float param_from_value(param_id id, float value)
{
    const param_desc *d = param_get(id);
    if (!d || d->max == d->min) return 0.0f;
    value = clampf(value, d->min, d->max);
    if (d->curve == CURVE_EXP) return log2f_fast(value / d->min) / log2f_fast(d->max / d->min);
    return (value - d->min) / (d->max - d->min);
}

float param_default_norm(param_id id)
{
    const param_desc *d = param_get(id);
    return d ? param_from_value(id, d->def) : 0.0f;
}

float param_quantise(param_id id, float norm)
{
    const param_desc *d = param_get(id);
    if (!d || d->curve != CURVE_INT) return clampf(norm, 0.0f, 1.0f);
    return param_from_value(id, param_to_value(id, norm));
}
