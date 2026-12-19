#include "synth/model.h"

const model_desc *const models[MODEL_COUNT] = {
    &model_vector, &model_scan, &model_analog, &model_fold, &model_fm, &model_string, &model_choir, &model_plaits_va, &model_csaw, &model_vosim, &model_vowel, &model_glisson, &model_raw_fm, &model_ring_mod, &model_toy, &model_saw_square, &model_dual_sync, &model_palette_fold, &model_sub_oscillator, &model_phase_weave, &model_pulsar, &model_harmonics, &model_morph, &model_granular_cloud, &model_particle_burst, &model_phase_flock, &model_reed_pipe, &model_plucked, &model_stock_fm, &model_stock_grain, &model_stock_additive, &model_stock_swarm, &model_stock_noise, &model_stock_particle, &model_stock_wavetable, &model_stock_phase_distortion, &model_stock_wave_terrain, &model_twin, &model_la, &model_supersaw, &model_complex,
};

static const char *const group_names[MODEL_GROUPS] = {
    "WAVETABLE", "ANALOG", "FM / PHASE", "SHAPING", "ADDITIVE / ENSEMBLE", "VOCAL / FORMANT", "GRANULAR / NOISE", "PHYSICAL",
    "LA / PCM",
};
static const char *const group_short[MODEL_GROUPS] = {
    "WAVETABLE", "ANALOG", "FM/PHASE", "SHAPING", "ADDITIVE", "VOCAL", "GRANULAR", "PHYSICAL", "LA",
};
static const uint8_t group_size[MODEL_GROUPS] = {5, 7, 6, 4, 4, 5, 5, 4, 1};
static const uint8_t order[MODEL_COUNT] = {
    0, 1, 34, 36, 22,           /* WAVETABLE: VECTOR, SCAN, WAVETABLE, WAVE TERRAIN, WAVE MORPH */
    2, 7, 39, 15, 8, 18, 16,    /* ANALOG: ANALOG, VIRTUAL ANALOG, SUPERSAW, SAW SQUARE, NOTCHED SAW, SUB OSC, DUAL SYNC */
    4, 28, 12, 35, 19, 13,      /* FM / PHASE: FM, TWO OP FM, RAW FM, PHASE DISTORT, PHASE WEAVE, RING MOD */
    3, 17, 40, 14,              /* SHAPING: FOLD, WAVEFOLDER, COMPLEX OSC, TOY OSC */
    21, 30, 31, 25,             /* ADDITIVE / ENSEMBLE: HARMONICS, HARMONIC OSC, SWARM, PHASE FLOCK */
    10, 9, 6, 29, 20,           /* VOCAL / FORMANT: VOWEL, VOSIM, CHOIR, GRAIN FORMANT, PULSAR */
    23, 11, 24, 33, 32,         /* GRANULAR / NOISE: GRAIN CLOUD, GLISSON, PARTICLE BURST, PARTICLES, FILTER NOISE */
    5, 27, 26, 37,              /* PHYSICAL: STRING, PLUCKED, REED PIPE, TWIN GUIDE */
    38,                         /* LA / PCM: LA */
};

int model_position(int model)
{
    for (int i = 0; i < MODEL_COUNT; ++i) if (order[i] == model) return i;
    return 0;
}
int model_at(int position)
{
    if (position < 0) position = 0;
    if (position >= MODEL_COUNT) position = MODEL_COUNT - 1;
    return order[position];
}
int model_group(int model)
{
    int pos = model_position(model), start = 0;
    for (int g = 0; g < MODEL_GROUPS; ++g) {
        if (pos < start + group_size[g]) return g;
        start += group_size[g];
    }
    return MODEL_GROUPS - 1;
}
const char *model_group_name(int group)
{
    return group >= 0 && group < MODEL_GROUPS ? group_names[group] : "";
}
const char *model_group_short(int group)
{
    return group >= 0 && group < MODEL_GROUPS ? group_short[group] : "";
}
int model_group_first(int group)
{
    int start = 0;
    for (int g = 0; g < group && g < MODEL_GROUPS; ++g) start += group_size[g];
    return model_at(start);
}

int model_uses_param(int model, param_id id)
{
    if (model < 0 || model >= MODEL_COUNT) model = 0;
    if (id >= P_WAVE_A && id <= P_WAVE_D) return models[model]->wave_names[id - P_WAVE_A] != 0;
    if (id >= P_WAVE_A_COARSE && id <= P_WAVE_D_FINE) return models[model] == &model_vector;   /* per-wave tuning */
    return 1;
}

const char *model_param_name(int model, param_id id)
{
    if (model < 0 || model >= MODEL_COUNT) model = 0;
    switch (id) {
    case P_TIMBRE: return models[model]->names[model_pitch_on_timbre(model) ? 2 : 0];
    case P_COLOR: return models[model]->names[model_pitch_on_color(model) ? 3 : 1];
    case P_VEC_X: return models[model]->names[model_pitch_on_timbre(model) ? 0 : 2];
    case P_VEC_Y: return models[model]->names[model_pitch_on_color(model) ? 1 : 3];
    case P_WAVE_A: case P_WAVE_B: case P_WAVE_C: case P_WAVE_D: {
        const char *n = models[model]->wave_names[id - P_WAVE_A];
        return n ? n : param_get(id)->name;
    }
    default: {
        const param_desc *d = param_get(id);
        return d ? d->name : "?";
    }
    }
}
