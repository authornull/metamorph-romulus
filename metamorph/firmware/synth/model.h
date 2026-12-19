/* Synthesis model interface. A model renders one audio block from the
 * engine's per-block values; it owns no parameters itself. Every model
 * interprets the same four macro controls (TIMBRE, COLOR, X, Y), so routes
 * keep working across models; model_param_name() gives their on-screen
 * meaning per model. */
#ifndef MACRO_SYNTH_MODEL_H
#define MACRO_SYNTH_MODEL_H
#include <stdint.h>
#include "params.h"

#define MODEL_COUNT 41
#define SEQ_MAX 64

typedef struct {
    float freq_hz;          /* fundamental, after tuning and modulation */
    float sample_rate;
    float timbre, color;    /* 0..1 */
    float x, y;             /* -1..1 */
    int gate_rising;        /* excitation event this block (STRING) */
    /* VECTOR: per source, the two family members around TIMBRE and the
       crossfade between them (band-limited, WAVE_LEN + 1 samples). */
    const float *table_lo[4], *table_hi[4];
    float blend[4];
    /* SCAN: all members of families A, B, C, D in order (dark to bright
       within each family). FM: seq[0] is the carrier wave (family A). */
    const float *seq[SEQ_MAX];
    int seq_count;
    /* Appended for overlay ABI compatibility: sustained gate and jack state. */
    int gate_high, gate_connected;
    /* Appended: optional second audio channel (AUDIO AUX on X/Y OUT). A model
       with a natural second channel writes 'frames' samples here; the engine
       pre-sets aux[0] to MODEL_AUX_UNSET and, if it is still that value after
       render, uses the main output. Older overlays never touch it. */
    float *aux;
    /* Appended: raw WAVE A-D values (models that use WAVE A as a list of
       named choices, e.g. the LA model's TONE). */
    int wave_value[4];
    /* Appended: VECTOR's right channel: the family member after table_hi
       (table_hi itself at the family's end), so a position half a member
       ahead stays continuous across member boundaries. */
    const float *table_next[4];
    /* Appended: VECTOR's per-wave tuning as frequency ratios (WAVE A-D
       COARSE / FINE); 1 for every other model. */
    float ratio[4];
} model_frame;

#define MODEL_AUX_UNSET 1.0e30f

/* Map front-panel TIMBRE/X (and, where needed, COLOR/Y) to model controls. */
int model_pitch_on_timbre(int model);
int model_pitch_on_color(int model);
void model_map_controls(int model, model_frame *frame);

typedef struct {
    const char *name;
    void (*reset)(void);
    void (*render)(const model_frame *f, float *out, unsigned frames);
    const char *names[4];   /* on-screen names of TIMBRE, COLOR, X, Y */
    const char *wave_names[4];  /* names of WAVE A-D for this model; 0 = unused (hidden) */
    /* Optional: WAVE A is a list of named choices (0 .. choice_count-1)
       instead of a factory wave, e.g. the LA model's tones. */
    const char *const *choice_names;
    int choice_count;
} model_desc;

extern const model_desc model_la, model_vector, model_scan, model_analog, model_fold, model_fm, model_string, model_choir, model_plaits_va, model_csaw, model_vosim, model_vowel, model_glisson, model_raw_fm, model_ring_mod, model_toy, model_saw_square, model_dual_sync, model_palette_fold, model_sub_oscillator, model_phase_weave, model_pulsar, model_harmonics, model_morph, model_granular_cloud, model_particle_burst, model_phase_flock, model_reed_pipe, model_plucked, model_stock_fm, model_stock_grain, model_stock_additive, model_stock_swarm, model_stock_noise, model_stock_particle, model_stock_wavetable, model_stock_phase_distortion, model_stock_wave_terrain, model_twin, model_supersaw, model_complex;
extern const model_desc *const models[MODEL_COUNT];

void model_overlay_service(void);

/* Browse order, grouped by type. Patches and presets keep
   the model number; only stepping through models follows this order. */
#define MODEL_GROUPS 9
int model_position(int model);            /* 0..MODEL_COUNT-1 in browse order */
int model_at(int position);
int model_group(int model);               /* 0..MODEL_GROUPS-1 */
const char *model_group_name(int group);
const char *model_group_short(int group);  /* <= 9 characters, for the title bar */
int model_group_first(int group);         /* first model of a group */

/* 1 if the model uses this parameter (WAVE A-D may be unused). */
int model_uses_param(int model, param_id id);
/* Name of a parameter as shown for the given model. */
const char *model_param_name(int model, param_id id);

#endif
