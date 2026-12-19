/* Modulation: four LFOs, four envelopes, input sources, and a 16-route
 * matrix. Evaluated once per audio block (64 frames, ~2.1 kHz).
 *
 * Depth and offset are fractions of the destination's normalised range
 * (-1..1), so +0.125 on COARSE (-48..+48 st) is +12 semitones. Sources are
 * bipolar (-1..1) or unipolar (0..1) as listed. */
#ifndef MACRO_MOD_H
#define MACRO_MOD_H
#include <stdint.h>
#include "params.h"

typedef enum {
    SRC_NONE = 0,
    SRC_X,        /* X IN when patched, else joystick X (bipolar), as stock */
    SRC_Y,        /* Y IN when patched, else joystick Y (bipolar) */
    SRC_JOY_X,    /* joystick only (bipolar) */
    SRC_JOY_Y,
    SRC_X_IN,     /* jacks (bipolar, uncalibrated); X/Y IN read 0 when unplugged */
    SRC_Y_IN,
    SRC_FM_IN,
    SRC_VOCT_IN,
    SRC_GATE,     /* GATE IN or joystick press (unipolar 0/1) */
    SRC_LFO1, SRC_LFO2, SRC_LFO3, SRC_LFO4,
    SRC_ENV1, SRC_ENV2, SRC_ENV3, SRC_ENV4,   /* unipolar */
    SRC_FM_KNOB,  /* FM knob (unipolar 0..1); appended: source numbers are stored in patches */
    SRC_SEQ,      /* SEQ / ARP step note (bipolar, +-24 semitones) */
    SRC_COUNT
} mod_source;

#define MOD_ROUTES 16

typedef struct {
    uint8_t enabled;
    uint8_t source;      /* mod_source */
    uint8_t dest;        /* param_id; must be modulatable */
    float depth;         /* -1..1 of destination range */
    float offset;        /* -1..1, added while the route is enabled */
} mod_route;

typedef enum { ENV_IDLE, ENV_ATTACK, ENV_DECAY, ENV_SUSTAIN, ENV_RELEASE } env_stage;
typedef enum { ENV_MODE_GATE_ADSR = 0, ENV_MODE_TRIG_AD = 1, ENV_MODE_MOTION = 2 } env_mode;

/* A recorded joystick motion: both axes, MOTION_POINTS evenly spaced over
   duration_ms, -127..127. An LFO in MOTION loops it, an ENV plays it once
   per gate and holds the last point. */
#define MOTION_POINTS 128
typedef struct {
    uint16_t duration_ms;   /* 0 = empty */
    int8_t x[MOTION_POINTS], y[MOTION_POINTS];
} motion_rec;
typedef enum { RETRIG_FROM_ZERO = 0, RETRIG_FROM_LEVEL = 1, RETRIG_IGNORE = 2 } env_retrig;

typedef struct {
    env_stage stage;
    float level;         /* 0..1 */
    float start;         /* level at the start of the current segment */
    float t;             /* seconds into the current segment */
    uint8_t motion_active;
} env_state;

typedef struct {
    env_mode mode;
    float attack, decay, sustain, release;   /* seconds, seconds, 0..1, seconds */
    float curve;                             /* -1 (slow start) .. +1 (fast start) */
    env_retrig retrig;
    const motion_rec *motion;   /* ENV_MODE_MOTION */
    uint8_t axis;               /* 0 = X, 1 = Y */
} env_settings;

typedef enum { LFO_SINE, LFO_TRI, LFO_SAW, LFO_RAMP, LFO_PULSE, LFO_SH, LFO_MOTION } lfo_shape;

typedef struct {
    float phase;         /* 0..1 */
    float held, smoothed;
    uint32_t rng;
} lfo_state;

typedef struct {
    lfo_shape shape;
    float rate_hz, width, phase_offset;      /* width 0..1, offset in cycles */
    uint8_t gate_reset, unipolar;
    float smooth;                            /* S&H glide, fraction of a cycle */
    const motion_rec *motion;                /* LFO_MOTION */
    uint8_t axis;
} lfo_settings;

/* Value of a recording at position 0..1 (linear interpolation), -1..1. */
float motion_sample(const motion_rec *m, int axis, float pos);

#define LFO_SEED 0x2545f491u   /* S&H restarts from this on reset: repeatable */

/* Envelope segment shape (progress 0..1, curve -1..1), for graphs. */
float mod_env_shape(float x, float curve);

/* Single generators (exposed for tests). */
float env_process(env_state *e, const env_settings *s, int rising, int falling, float dt);
float lfo_process(lfo_state *l, const lfo_settings *s, int reset, float dt);
void lfo_init(lfo_state *l);

/* Matrix. */
typedef struct {
    mod_route routes[MOD_ROUTES];
    env_state env[4];
    lfo_state lfo[4];
    float source[SRC_COUNT];       /* this block's source values */
    float dest[P_COUNT];           /* this block's modulation sum per param */
    uint8_t order[8];              /* generator evaluation order (0-3 LFO, 4-7 ENV) */
    uint8_t routed[P_COUNT];       /* 1 if an enabled route targets the param (mod_update_order) */
    const motion_rec *motion;      /* 8 recordings: LFO 1-4, ENV 1-4 (may be 0) */
} mod_matrix;

void mod_init(mod_matrix *m);
/* 1 if adding 'route' (in slot 'slot') keeps the generator graph acyclic and
 * the destination modulatable. */
int mod_route_allowed(const mod_matrix *m, unsigned slot, const mod_route *route);
/* Recompute the evaluation order after route edits (main loop or block edge). */
void mod_update_order(mod_matrix *m);

/* One block: 'inputs' holds every non-generator source (LFO/ENV entries
 * are ignored); 'base' is the normalised base value of every parameter. Fills
 * m->source and m->dest. */
void mod_process(mod_matrix *m, const float *inputs, const float *base, int gate_rising,
                 int gate_falling, float dt);

/* Effective normalised value of a parameter: base + modulation, clamped. */
float mod_value(const mod_matrix *m, const float *base, param_id id);

const char *mod_source_name(mod_source s);   /* short label, e.g. "LFO 1" */

#endif
