#include "synth/model.h"
#include "mathx.h"

const model_desc *const models[MODEL_COUNT] = {
    &model_monorom, &model_multirom, &model_varirom, &model_multivari,
    &model_analog, &model_fold, &model_fm, &model_string, &model_choir, &model_supersaw, &model_complex, &model_csaw, &model_twin,
    &model_bent,
    &model_grain, &model_gmwaves, &model_time, &model_resonator, &model_romfm, &model_vintage, &model_ensemble, &model_vocoder,
};

static const char *const group_names[MODEL_GROUPS] = {"ROMPLER", "SAMPLE OSCILLATOR", "GRANULAR", "ANALOG", "SHAPING / FM", "PHYSICAL", "VOCAL"};
static const char *const group_short[MODEL_GROUPS] = {"ROMPLER", "SAMPLE OSC", "GRANULAR", "ANALOG", "SHAPE/FM", "PHYSICAL", "VOCAL"};
static const uint8_t group_size[MODEL_GROUPS] = {5, 4, 2, 3, 3, 3, 2};
static const uint8_t order[MODEL_COUNT] = {
    MODEL_MONOROM, MODEL_MULTIROM, MODEL_BENT, MODEL_VINTAGE, MODEL_ENSEMBLE,   /* ROMPLER */
    MODEL_VARIROM, MODEL_MULTIVARI, MODEL_GMWAVES, MODEL_ROMFM,               /* SAMPLE OSCILLATOR */
    MODEL_GRAIN, MODEL_TIME,                                                  /* GRANULAR */
    MODEL_ANALOG, MODEL_SUPERSAW, MODEL_CSAW,                                 /* ANALOG */
    MODEL_FOLD, MODEL_COMPLEX, MODEL_FM,                                      /* SHAPING / FM */
    MODEL_STRING, MODEL_TWIN, MODEL_RESONATOR,                                /* PHYSICAL */
    MODEL_CHOIR, MODEL_VOCODER,                                               /* VOCAL */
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
const char *model_group_name(int group) { return group >= 0 && group < MODEL_GROUPS ? group_names[group] : ""; }
const char *model_group_short(int group) { return group >= 0 && group < MODEL_GROUPS ? group_short[group] : ""; }
int model_group_first(int group)
{
    int start = 0;
    for (int g = 0; g < group && g < MODEL_GROUPS; ++g) start += group_size[g];
    return model_at(start);
}

void model_map_controls(int model, model_frame *f)
{
    if (model < 0 || model >= MODEL_COUNT || !models[model]->swap_tx) return;
    float t = clampf(f->timbre, 0.0f, 1.0f);
    f->timbre = 0.5f * (clampf(f->x, -1.0f, 1.0f) + 1.0f);
    f->x = 2.0f * t - 1.0f;
}

void vector_weights(float x, float y, float w[4])
{
    /* The joystick square rotated 45 degrees onto the parts: an edge midpoint
       is one part, a corner an even mix of two, the centre all four. */
    float u = clampf(0.5f * (1.0f + x + y), 0.0f, 1.0f);   /* towards B/C */
    float v = clampf(0.5f * (1.0f + y - x), 0.0f, 1.0f);   /* towards A/B */
    w[0] = (1.0f - u) * v;          /* A */
    w[1] = u * v;                   /* B */
    w[2] = u * (1.0f - v);          /* C */
    w[3] = (1.0f - u) * (1.0f - v); /* D */
}

int model_uses_param(int model, param_id id)
{
    if (model < 0 || model >= MODEL_COUNT) model = 0;
    if (id >= P_WAVE_A && id <= P_WAVE_D) return models[model]->wave_names[id - P_WAVE_A] != 0;
    if (id >= P_WAVE_A_COARSE && id <= P_WAVE_D_FINE) return models[model]->parts;   /* per-part tuning */
    return 1;
}

const char *model_param_name(int model, param_id id)
{
    if (model < 0 || model >= MODEL_COUNT) model = 0;
    switch (id) {
    case P_TIMBRE: return models[model]->names[models[model]->swap_tx ? 2 : 0];
    case P_COLOR: return models[model]->names[1];
    case P_VEC_X: return models[model]->names[models[model]->swap_tx ? 0 : 2];
    case P_VEC_Y: return models[model]->names[3];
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
