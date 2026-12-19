/* Factory starting sounds for Romulus: General MIDI programs from the bank
 * (numbers are 0-based here, 1-based on screen). Every preset:
 *   - MONOROM / MULTIROM use the samples' own SF2 envelopes (LEVEL is the
 *     level); VARIROM / MULTIVARI have ENV 1 -> LEVEL, shaped per sound;
 *     with no cable in GATE IN, SYSTEM > LEVEL ENV = AUTO plays it at full
 *     envelope level (engine.c) for an external VCA;
 *   - chorus and a reverb voicing chosen per sound;
 *   - X / Y OUT = STR L / STR R (the stereo pair). */
#include "presets.h"
#include "synth/model.h"
#include "delay.h"

/* ENV 1 -> LEVEL shapes (VARI and synthesis models): attack s, decay s,
   sustain %, release s. */
enum { E_NONE, E_PAD, E_SWELL, E_KEYS, E_ORGAN, E_PLUCK, E_LEAD, E_BELL };
static const float env_shapes[8][4] = {
    {0.0f, 0.0f, 0.0f, 0.0f},
    {0.45f, 1.2f, 85.0f, 1.4f},     /* PAD */
    {1.6f, 1.5f, 90.0f, 2.5f},      /* SWELL */
    {0.004f, 0.8f, 60.0f, 0.4f},    /* KEYS */
    {0.006f, 0.1f, 100.0f, 0.08f},  /* ORGAN */
    {0.002f, 0.9f, 0.0f, 0.5f},     /* PLUCK */
    {0.008f, 0.35f, 80.0f, 0.25f},  /* LEAD */
    {0.002f, 2.2f, 0.0f, 1.8f},     /* BELL */
};

typedef struct {
    const char *name;
    uint8_t model;
    uint8_t program[4];     /* WAVE A-D: MONO / VARI: program[0] (INSTRUMENT); MULTI: parts A-D */
    uint8_t timbre;         /* TIMBRE %: START (ROM), SMOOTH (VARIROM), POSITION (MULTIVARI) */
    uint8_t color;
    int8_t x, y;
    uint8_t level, env;
    uint8_t chorus, rtype, reverb;   /* chorus mix %, reverb voicing (0 CAVEMAN, 1 RINGS, 2 CLOUDS, 3 ELEMENTS), amount % */
    uint8_t delay;          /* ping-pong 1/8 delay mix %, 0 = off */
} preset_def;

static const preset_def bank[FACTORY_PRESET_COUNT] = {
    /* name           model              programs         tim col   x    y  lvl env      cho rt rev dly */
    {"GRAND PIANO",   MODEL_MONOROM,   {0},               0, 50,   0,   0, 80, E_NONE,   0, 3, 20,  0},
    {"E PIANO",       MODEL_MONOROM,   {4},               0, 50,   0,   0, 80, E_NONE,  35, 0, 20,  0},
    {"VIBES",         MODEL_MONOROM,   {11},              0, 55,   0,   0, 80, E_NONE,  20, 3, 30, 15},
    {"NYLON GUITAR",  MODEL_MONOROM,   {24},              0, 50,   0,   0, 80, E_NONE,   0, 3, 25,  0},
    {"FINGER BASS",   MODEL_MONOROM,   {33},              0, 45,   0,   0, 85, E_NONE,   0, 0,  0,  0},
    {"STRINGS",       MODEL_MONOROM,   {48},              0, 50,   0,   0, 80, E_NONE,  20, 2, 35,  0},
    {"CHOIR AAHS",    MODEL_MONOROM,   {52},              0, 50,   0,   0, 80, E_NONE,  25, 2, 40,  0},
    {"FLUTE",         MODEL_MONOROM,   {73},              0, 50,   0,   0, 80, E_NONE,   0, 2, 30, 15},
    {"WARM PAD",      MODEL_MONOROM,   {89},              0, 45,   0,  30, 75, E_NONE,  30, 2, 40,  0},
    {"ORCHESTRA",     MODEL_MULTIROM,  {48, 60, 73, 56},  0, 50,   0,   0, 75, E_NONE,  15, 2, 35,  0},
    {"KEY LAYERS",    MODEL_MULTIROM,  {0, 4, 11, 89},    0, 50,   0,   0, 75, E_NONE,  20, 3, 25,  0},
    {"VARI CHOIR",    MODEL_VARIROM,   {52},              0, 50,   0, -20, 75, E_PAD,   30, 2, 40,  0},
    {"VARI BRASS",    MODEL_VARIROM,   {61},              0, 55,   0,   0, 75, E_KEYS,  10, 1, 20,  0},
    {"GRAIN VOICE",   MODEL_VARIROM,   {53},              0, 50,  30, -85, 70, E_SWELL, 20, 2, 45, 20},
    {"VARI PADS",     MODEL_MULTIVARI, {89, 91, 94, 95},  0, 50,   0,   0, 70, E_PAD,   30, 2, 45,  0},
    {"VARI ENSEMBLE", MODEL_MULTIVARI, {48, 52, 73, 61},  0, 50,   0,   0, 70, E_SWELL, 25, 2, 40,  0},
    /* Synthesis models (from Metamorph's starting sounds). WAVE A-D: the
       generated waves (FM carrier, TWIN exciters). */
    {"SOFT ANALOG",   MODEL_ANALOG,    {0},              35, 42, -25, -35, 65, E_KEYS,  25, 0, 15,  0},
    {"HYPER SAW",     MODEL_SUPERSAW,  {0},              55, 55,  70,   0, 55, E_PAD,   20, 2, 35, 25},
    {"WEST COAST",    MODEL_FOLD,      {0},              28, 45, -25, -30, 60, E_PLUCK,  0, 3, 20, 18},
    {"COMPLEX LPG",   MODEL_COMPLEX,   {0},              35, 30,   0,   0, 60, E_PLUCK,  0, 3, 25, 25},
    {"GLASS FM",      MODEL_FM,        {0},              25, 35, -50, -45, 60, E_BELL,  20, 1, 35, 22},
    {"PLUCK STRING",  MODEL_STRING,    {0},              58, 46,   0, -80, 68, E_BELL,   0, 3, 25, 18},
    {"TWIN GUIDE",    MODEL_TWIN,      {2, 3, 1, 7},     40, 50,   0,  30, 60, E_PAD,   20, 2, 35,  0},
    {"TAPE CHOIR",    MODEL_CHOIR,     {0},              48, 42,  15,  25, 68, E_PAD,   40, 2, 35,  0},
    /* Experimental sample engines. */
    {"GRAIN CHOIR",   MODEL_GRAIN,     {52},             30, 55,   0,  30, 70, E_PAD,    0, 2, 40,  0},
    {"STRETCH PNO",   MODEL_TIME,      {0},              60, 40,   0,  10, 75, E_PAD,   10, 3, 30,  0},
    {"GM WAVES",      MODEL_GMWAVES,   {80, 16, 52, 88}, 30, 50,   0,   0, 65, E_PAD,   20, 2, 30,  0},
    {"ROM STRING",    MODEL_RESONATOR, {0},              60, 60, -50,   0, 75, E_NONE,   0, 3, 25,  0},
    {"ROM FM BELL",   MODEL_ROMFM,     {11, 52},         35, 40, -40,  30, 75, E_NONE,  10, 3, 30, 15},
    {"SP-1200 KEYS",  MODEL_VINTAGE,   {4},              17, 55,   0,   0, 80, E_NONE,   0, 0, 15,  0},
    {"STRING ENS",    MODEL_ENSEMBLE,  {48},             50, 60,  20,   0, 75, E_NONE,  20, 2, 35,  0},
    {"ROBOT CHOIR",   MODEL_VOCODER,   {52, 0},           0, 40, -50,   0, 75, E_LEAD,  15, 1, 25,  0},
};

static param_id env_param(int n, param_id p) { return ENV_PARAM(n, p); }

int preset_factory(unsigned slot, patch *out)
{
    if (slot >= FACTORY_PRESET_COUNT) return 1;
    const preset_def *d = &bank[slot];
    patch_init_default(out);
    unsigned i = 0;
    for (; i < PATCH_NAME_LEN && d->name[i]; ++i) out->name[i] = d->name[i];
    for (; i <= PATCH_NAME_LEN; ++i) out->name[i] = 0;
    float *b = out->sound.base;
    b[P_MODEL] = param_from_value(P_MODEL, (float)d->model);
    b[P_TIMBRE] = param_from_value(P_TIMBRE, (float)d->timbre);
    for (int w = 0; w < 4; ++w)
        if (model_uses_param(d->model, (param_id)(P_WAVE_A + w)))
            b[P_WAVE_A + w] = param_from_value((param_id)(P_WAVE_A + w), (float)d->program[w]);
    b[P_COLOR] = param_from_value(P_COLOR, (float)d->color);
    b[P_VEC_X] = param_from_value(P_VEC_X, (float)d->x);
    b[P_VEC_Y] = param_from_value(P_VEC_Y, (float)d->y);
    if (models[d->model]->swap_tx) {
        /* TIMBRE and X trade places on the panel (detune off the joystick):
           the sound's own TIMBRE goes to X; TIMBRE (detune) starts at 0. */
        b[P_TIMBRE] = 0.0f;
        b[P_VEC_X] = d->timbre * 0.01f;
    }
    b[P_LEVEL] = param_from_value(P_LEVEL, (float)d->level);
    if (d->env != E_NONE) {
        /* Amplitude: LEVEL rests at 0, ENV 1 opens it to the preset's level. */
        b[P_LEVEL] = 0.0f;
        const float *e = env_shapes[d->env];
        b[env_param(0, P_ENV1_ATTACK)] = param_from_value(P_ENV1_ATTACK, e[0]);
        b[env_param(0, P_ENV1_DECAY)] = param_from_value(P_ENV1_DECAY, e[1]);
        b[env_param(0, P_ENV1_SUSTAIN)] = param_from_value(P_ENV1_SUSTAIN, e[2]);
        b[env_param(0, P_ENV1_RELEASE)] = param_from_value(P_ENV1_RELEASE, e[3]);
        out->sound.routes[6] = (mod_route){1, SRC_ENV1, P_LEVEL, (float)d->level * 0.01f, 0.0f};
    }
    b[P_CHORUS_MIX] = param_from_value(P_CHORUS_MIX, (float)d->chorus);
    b[P_REVERB_TYPE] = param_from_value(P_REVERB_TYPE, (float)d->rtype);
    b[P_REVERB_AMOUNT] = param_from_value(P_REVERB_AMOUNT, (float)d->reverb);
    if (d->delay) {
        b[P_DLY_TYPE] = param_from_value(P_DLY_TYPE, (float)DLY_PINGPONG);
        b[P_DLY_SYNC] = param_from_value(P_DLY_SYNC, 6.0f);              /* 1/8 */
        b[P_DLY_FEEDBACK] = param_from_value(P_DLY_FEEDBACK, 35.0f);
        b[P_DLY_MIX] = param_from_value(P_DLY_MIX, (float)d->delay);
    }
    /* The FM knob sweeps TIMBRE (START / SMOOTH / POSITION) over half its
       range; FM IN gets a small range. */
    out->sound.routes[4].depth = 0.5f;
    out->sound.routes[5].depth = 0.2f;
    return 0;
}
