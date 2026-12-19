/* Synthesis model interface. A model renders one audio block from the
 * engine's per-block values; it owns no parameters itself. Every model
 * interprets the same four macro controls (TIMBRE, COLOR, X, Y), so routes
 * keep working across models; model_param_name() gives their on-screen
 * meaning per model. Romulus models play the GM sample bank (rombank.h). */
#ifndef MACRO_SYNTH_MODEL_H
#define MACRO_SYNTH_MODEL_H
#include <stdint.h>
#include "params.h"

#define MODEL_COUNT 22
/* Stored in patches: append, never renumber. */
enum {
    MODEL_MONOROM, MODEL_MULTIROM, MODEL_VARIROM, MODEL_MULTIVARI,
    MODEL_ANALOG, MODEL_FOLD, MODEL_FM, MODEL_STRING, MODEL_CHOIR, MODEL_SUPERSAW, MODEL_COMPLEX, MODEL_CSAW, MODEL_TWIN,
    MODEL_BENT,
    MODEL_GRAIN, MODEL_GMWAVES, MODEL_TIME, MODEL_RESONATOR, MODEL_ROMFM, MODEL_VINTAGE, MODEL_ENSEMBLE, MODEL_VOCODER,
};

typedef struct {
    float freq_hz;          /* fundamental, after tuning and modulation */
    float sample_rate;
    float timbre, color;    /* 0..1 */
    float x, y;             /* -1..1 */
    int gate_rising;        /* note start this block (gate edge or MIDI note-on) */
    int gate_high, gate_connected;
    /* Optional second audio channel (AUDIO AUX on X/Y OUT). The engine
       pre-sets aux[0] to MODEL_AUX_UNSET; if it is still that value after
       render, the engine uses the main output. */
    float *aux;
    int wave_value[4];      /* WAVE A-D: GM program (WAVE A = INSTRUMENT; A-D = parts) */
    float ratio[4];         /* per part tuning (A-D COARSE / FINE); 1 otherwise */
    int velocity;           /* 1..127: the last MIDI note-on, 127 for other gates */
    /* FM / TWIN GUIDE: the generated waves chosen by WAVE A-D (basic_waves.h),
       WAVE_LEN + 1 samples each. */
    const float *seq[4];
    int seq_count;
} model_frame;

#define MODEL_AUX_UNSET 1.0e30f

typedef struct {
    const char *name;
    void (*reset)(void);
    void (*render)(const model_frame *f, float *out, unsigned frames);
    const char *names[4];   /* on-screen names of TIMBRE, COLOR, X, Y */
    const char *wave_names[4];  /* names of WAVE A-D for this model; 0 = unused (hidden) */
    /* WAVE A-D (where used) are lists of named choices: the GM programs. */
    const char *const *choice_names;
    int choice_count;
    uint8_t parts;          /* 4: WAVE A-D are parts mixed by X / Y (with COARSE / FINE) */
    /* 1: the model's X control changes pitch spread (detune), so the panel
       swaps it with TIMBRE: TIMBRE shows names[2] and the joystick names[0]. */
    uint8_t swap_tx;
    /* Optional: main-loop work (engine_service), e.g. building tables. */
    void (*service)(void);
    /* Optional: TIMBRE as named steps (shown and stepped by name). */
    const char *const *timbre_names;
    int timbre_count;
} model_desc;

extern const model_desc model_monorom, model_multirom, model_varirom, model_multivari, model_analog, model_fold, model_fm,
    model_string, model_choir, model_supersaw, model_complex, model_csaw, model_twin, model_bent,
    model_grain, model_gmwaves, model_time, model_resonator, model_romfm, model_vintage, model_ensemble, model_vocoder;
/* Apply swap_tx to a frame (engine, before render). */
void model_map_controls(int model, model_frame *f);
extern const model_desc *const models[MODEL_COUNT];

/* Vector mix weights of parts A (west), B (north), C (east), D (south). */
void vector_weights(float x, float y, float w[4]);

/* Browse order, grouped by type. Patches keep the model number; only
   stepping through models follows this order. */
#define MODEL_GROUPS 7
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
