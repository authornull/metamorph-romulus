/* Factory starting sounds: original starting points inspired by familiar
 * synthesizer voices and the Braids / Plaits model descriptions, not copies
 * of factory banks. Every preset (0.4.1):
 *   - ENV 1 -> LEVEL (a gate-triggered amplitude envelope, shaped per sound);
 *     with no cable in GATE IN, SYSTEM > LEVEL ENV = AUTO plays it at
 *     full envelope level (engine.c) for an external VCA;
 *   - an optional filter with ENV 2 on the cutoff (50 % key tracking);
 *   - chorus and a reverb voicing chosen per sound, a slow drift on pads;
 *   - a delay where it suits the sound (leads, plucks, keys, bells, glitchy
 *     and granular voices; pads and basses stay dry), see delays[];
 *   - X / Y OUT = STR L / STR R (the stereo pair). */
#include "presets.h"
#include "synth/model.h"
#include "filter.h"
#include "delay.h"

/* Envelope shapes: attack s, decay s, sustain %, release s. */
enum { E_PAD, E_SWELL, E_KEYS, E_PLUCK, E_BASS, E_LEAD, E_BELL, E_ORGAN };
static const float env_shapes[8][4] = {
    {0.45f, 1.2f, 85.0f, 1.4f},     /* PAD */
    {1.6f, 1.5f, 90.0f, 2.5f},      /* SWELL */
    {0.004f, 0.6f, 55.0f, 0.35f},   /* KEYS */
    {0.002f, 0.9f, 0.0f, 0.5f},     /* PLUCK */
    {0.003f, 0.3f, 65.0f, 0.12f},   /* BASS */
    {0.008f, 0.35f, 80.0f, 0.25f},  /* LEAD */
    {0.002f, 2.2f, 0.0f, 1.8f},     /* BELL */
    {0.006f, 0.1f, 100.0f, 0.08f},  /* ORGAN */
};

typedef struct {
    const char *name;
    uint8_t model, timbre, color;
    int8_t x, y;
    uint8_t level, env;
    uint8_t filter;         /* filter_type */
    uint16_t cutoff;        /* Hz */
    uint8_t res, fenv;      /* resonance %, ENV 2 -> CUTOFF depth % */
    uint8_t chorus, rtype, reverb;   /* chorus mix %, reverb voicing (0 CAVEMAN, 1 RINGS, 2 CLOUDS, 3 ELEMENTS), amount % */
    uint8_t drift;          /* slow LFO 1 drift on X */
} preset_def;

#define F_NONE FILTER_OFF
#define F_LP FILTER_LP12
#define F_LAD FILTER_LADDER
#define F_BP FILTER_BP

static const preset_def bank[FACTORY_PRESET_COUNT] = {
    /* name           model tim col   x    y  lvl env      filter cutoff res fenv  cho rt rev drift */
    {"VECTOR PAD",    0, 38, 50,   0,   0, 65, E_PAD,   F_LP,  4000, 10, 15,  35, 2, 30, 1},
    {"WAVE SWEEP",    1, 30, 48, -15, -30, 65, E_PAD,   F_LAD, 1800, 35, 30,  20, 1, 25, 1},
    {"SOFT ANALOG",   2, 35, 42, -25, -35, 65, E_KEYS,  F_LAD, 1400, 30, 35,  25, 0, 15, 0},
    {"WEST COAST",    3, 28, 45, -25, -30, 60, E_PLUCK, F_LP,  2500,  0, 45,   0, 3, 20, 0},
    {"GLASS FM",      4, 25, 35, -50, -45, 60, E_BELL,  F_NONE,   0,  0,  0,  20, 1, 35, 0},
    {"PLUCK STRING",  5, 58, 46,   0, -80, 68, E_BELL,  F_NONE,   0,  0,  0,   0, 3, 25, 0},
    {"TAPE CHOIR",    6, 48, 42,  15,  25, 68, E_PAD,   F_NONE,   0,  0,  0,  40, 2, 35, 1},
    {"CLASSIC VA",    7, 40, 42, -20, -70, 60, E_LEAD,  F_LAD, 2200, 40, 30,  15, 1, 15, 0},
    {"CS80 SAW",      8, 38, 35, -20, -20, 60, E_PAD,   F_LP,  2500, 15, 20,  45, 2, 30, 1},
    {"FORMANT",       9, 35, 45, -30,   0, 60, E_LEAD,  F_NONE,   0,  0,  0,  15, 1, 20, 0},
    {"SOFT VOWEL",   10, 28, 40, -20, -60, 60, E_PAD,   F_NONE,   0,  0,  0,  25, 2, 30, 1},
    {"SOFT GRAINS",  11, 30, 35, -40, -15, 55, E_SWELL, F_LP,  5000,  0,  0,  20, 2, 45, 0},
    {"FM BELL",      12, 30, 35, -50, -65, 55, E_BELL,  F_NONE,   0,  0,  0,  10, 3, 35, 0},
    {"RING TONE",    13, 30, 35, -35, -65, 55, E_KEYS,  F_LP,  4000,  0, 20,   0, 1, 20, 0},
    {"LOFI KEYS",    14, 38, 20,   0, -25, 50, E_KEYS,  F_LP,  3000, 10, 25,  30, 0, 20, 0},
    {"SAW SQUARE",   15, 40, 40, -30, -15, 60, E_LEAD,  F_LAD, 2500, 30, 35,  20, 1, 15, 0},
    {"SOFT SYNC",    16, 30, 38, -25, -45, 55, E_LEAD,  F_LP,  3500,  0, 25,  10, 1, 15, 0},
    {"FOLD SINE",    17, 25, 35, -20, -65, 55, E_KEYS,  F_NONE,   0,  0,  0,   0, 3, 20, 0},
    {"SUB BASS",     18, 45, 45, -30, -20, 60, E_BASS,  F_LAD,  600, 35, 45,   0, 0,  0, 0},
    {"PHASE PAD",    19, 32, 25, -25, -20, 55, E_PAD,   F_LP,  3500,  0, 10,  30, 2, 35, 1},
    {"PULSE FORM",   20, 35, 25, -25, -20, 55, E_LEAD,  F_NONE,   0,  0,  0,  15, 1, 20, 0},
    {"HARM ORGAN",   21, 35, 38, -20, -20, 58, E_ORGAN, F_NONE,   0,  0,  0,  35, 0, 20, 0},
    {"MORPH TONE",   22, 35, 22, -20, -65, 55, E_KEYS,  F_LAD, 2000, 25, 30,  15, 1, 20, 0},
    {"GRAIN CLOUD",  23, 30, 22, -20, -15, 50, E_SWELL, F_LP,  6000,  0,  0,  15, 2, 50, 0},
    {"PARTICLE",     24, 28, 18, -40, -10, 50, E_BELL,  F_NONE,   0,  0,  0,   0, 3, 40, 0},
    {"PHASE CHOIR",  25, 30, 28, -15, -25, 52, E_PAD,   F_LP,  4000,  0, 10,  35, 2, 35, 1},
    {"REED PIPE",    26, 42, 35, -20, -25, 55, E_LEAD,  F_NONE,   0,  0,  0,  10, 1, 25, 0},
    {"PLUCKED",      27, 45, 40, -50, -25, 60, E_BELL,  F_NONE,   0,  0,  0,  20, 3, 30, 0},
    {"EP FM TONE",   28, 28, 18, -40, -70, 55, E_KEYS,  F_LP,  5000,  0, 15,  45, 0, 25, 0},
    {"GRAIN VOICE",  29, 32, 35, -30, -70, 55, E_LEAD,  F_NONE,   0,  0,  0,  20, 1, 25, 0},
    {"HARMONIC",     30, 35, 50, -30, -70, 55, E_PAD,   F_NONE,   0,  0,  0,  25, 2, 30, 1},
    {"STRING ENS",   31, 35, 35, -20, -70, 55, E_PAD,   F_LP,  4500,  0, 10,  45, 2, 40, 1},
    {"SOFT NOISE",   32, 32, 25, -35, -70, 45, E_SWELL, F_NONE,   0,  0,  0,   0, 2, 40, 0},
    {"PARTICLES",    33, 28, 35, -35, -70, 50, E_PAD,   F_NONE,   0,  0,  0,   0, 3, 40, 0},
    {"WAVE TABLE",   34, 35, 45, -30, -70, 55, E_KEYS,  F_LAD, 3000, 20, 25,  20, 1, 25, 0},
    {"PHASE TONE",   35, 30, 40, -30, -70, 55, E_KEYS,  F_LP,  4000,  0, 20,  15, 1, 20, 0},
    {"TERRAIN",      36, 35, 40, -30, -70, 55, E_PAD,   F_LP,  3500,  0, 10,  25, 2, 35, 1},
    {"OHH CHOIR",     6, 22, 32,   0,  15, 68, E_SWELL, F_NONE,   0,  0,  0,  40, 2, 45, 1},
    {"AHH CHOIR",     6, 50, 30, -10,  20, 68, E_PAD,   F_NONE,   0,  0,  0,  35, 2, 40, 1},
    {"CHAMBER VOX",   6, 65, 22, -35, -20, 65, E_PAD,   F_NONE,   0,  0,  0,  25, 3, 40, 1},
    {"WARM BASS",     2, 26, 28, -35, -20, 60, E_BASS,  F_LAD,  500, 40, 50,   0, 0,  0, 0},
    {"BRIGHT LEAD",   7, 30, 55, -40, -75, 58, E_LEAD,  F_LAD, 3500, 45, 35,  15, 1, 20, 0},
    {"PULSE BASS",   18, 38, 55, -45, -25, 60, E_BASS,  F_LAD,  700, 30, 40,   0, 0,  0, 0},
    {"DIGITAL BELL", 28, 38, 22, -20, -70, 50, E_BELL,  F_NONE,   0,  0,  0,  15, 3, 35, 0},
    {"GLASS ORGAN",  30, 45, 40, -25, -70, 55, E_ORGAN, F_NONE,   0,  0,  0,  30, 0, 25, 0},
    {"MELLOW PLUCK", 27, 32, 35, -55, -35, 60, E_PLUCK, F_LP,  2500,  0, 20,  15, 1, 25, 0},
    {"BOWED STRING",  5, 50, 75, -25,  90, 60, E_SWELL, F_NONE,   0,  0,  0,  30, 2, 35, 0},
    {"MELLOW VEC",    0, 30, 38, -15,  10, 60, E_PAD,   F_LP,  2500, 10, 15,  30, 2, 30, 1},
    {"HYPER SAW",    39, 55, 55,  70,   0, 55, E_PAD,   F_LP,  5000, 10, 15,  20, 2, 35, 0},
    {"COMPLEX LPG",  40, 35, 30,   0,   0, 60, E_PLUCK, F_LP,  1800,  0, 55,   0, 3, 25, 0},
};

/* Delays per slot (0-based): type, SYNC (0 = TIME in ms), time ms, feedback,
   mix and MOD %. SYNC note values follow the SEQ BPM (120 by default). */
static const struct { uint8_t slot, type, sync; uint16_t ms; uint8_t fb, mix, mod; } delays[] = {
    {3,  DLY_MULTITAP,  0, 420, 30, 18, 50},   /* WEST COAST: swung taps */
    {4,  DLY_SHIMMER,   0, 450, 45, 22, 45},   /* GLASS FM */
    {5,  DLY_PINGPONG,  6,   0, 35, 18, 70},   /* PLUCK STRING: 1/8 */
    {7,  DLY_BBD,       8,   0, 35, 20, 30},   /* CLASSIC VA: 1/8 dotted */
    {9,  DLY_BBD,       0, 280, 30, 15, 25},   /* FORMANT */
    {12, DLY_DIGITAL,   0, 450, 45, 20, 10},   /* FM BELL */
    {13, DLY_DIGITAL,   0, 250, 30, 15, 10},   /* RING TONE */
    {14, DLY_TAPE,      0, 320, 35, 25, 60},   /* LOFI KEYS: wobbly tape */
    {15, DLY_TAPE,      0, 300, 30, 18, 25},   /* SAW SQUARE */
    {16, DLY_BBD,       6,   0, 30, 15, 25},   /* SOFT SYNC */
    {20, DLY_BBD,       0, 260, 30, 15, 30},   /* PULSE FORM */
    {11, DLY_SHIMMER,   0, 600, 45, 20, 50},   /* SOFT GRAINS */
    {23, DLY_REVERSE,   0, 400, 35, 25, 30},   /* GRAIN CLOUD */
    {24, DLY_MULTITAP,  0, 500, 40, 25, 30},   /* PARTICLE */
    {27, DLY_PINGPONG,  6,   0, 35, 20, 70},   /* PLUCKED */
    {28, DLY_BBD,       0, 280, 30, 18, 35},   /* EP FM TONE */
    {33, DLY_STUTTER,   0, 300, 30, 20, 35},   /* PARTICLES */
    {35, DLY_TAPE,      0, 340, 30, 15, 25},   /* PHASE TONE */
    {41, DLY_PINGPONG,  8,   0, 40, 22, 80},   /* BRIGHT LEAD: 1/8 dotted */
    {43, DLY_DIGITAL,   0, 500, 45, 20, 10},   /* DIGITAL BELL */
    {45, DLY_PINGPONG,  6,   0, 35, 18, 70},   /* MELLOW PLUCK */
    {48, DLY_PINGPONG,  8,   0, 45, 25, 85},   /* HYPER SAW: trance 1/8 dotted */
    {49, DLY_BBD,       0, 300, 50, 25, 30},   /* COMPLEX LPG */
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
    b[P_COLOR] = param_from_value(P_COLOR, (float)d->color);
    b[P_VEC_X] = param_from_value(P_VEC_X, (float)d->x);
    b[P_VEC_Y] = param_from_value(P_VEC_Y, (float)d->y);
    /* Amplitude: LEVEL rests at 0, ENV 1 opens it to the preset's level. */
    b[P_LEVEL] = 0.0f;
    const float *e = env_shapes[d->env];
    b[env_param(0, P_ENV1_ATTACK)] = param_from_value(P_ENV1_ATTACK, e[0]);
    b[env_param(0, P_ENV1_DECAY)] = param_from_value(P_ENV1_DECAY, e[1]);
    b[env_param(0, P_ENV1_SUSTAIN)] = param_from_value(P_ENV1_SUSTAIN, e[2]);
    b[env_param(0, P_ENV1_RELEASE)] = param_from_value(P_ENV1_RELEASE, e[3]);
    /* Filter envelope: the same timing, a shorter decay to a lower sustain. */
    b[env_param(1, P_ENV1_ATTACK)] = param_from_value(P_ENV1_ATTACK, e[0]);
    b[env_param(1, P_ENV1_DECAY)] = param_from_value(P_ENV1_DECAY, e[1] * 0.8f);
    b[env_param(1, P_ENV1_SUSTAIN)] = param_from_value(P_ENV1_SUSTAIN, e[2] * 0.5f);
    b[env_param(1, P_ENV1_RELEASE)] = param_from_value(P_ENV1_RELEASE, e[3]);
    if (d->filter != F_NONE) {
        b[P_FILTER_TYPE] = param_from_value(P_FILTER_TYPE, (float)d->filter);
        b[P_FILTER_CUTOFF] = param_from_value(P_FILTER_CUTOFF, (float)d->cutoff);
        b[P_FILTER_RES] = param_from_value(P_FILTER_RES, (float)d->res);
        b[P_FILTER_KEYTRACK] = param_from_value(P_FILTER_KEYTRACK, 50.0f);
    }
    b[P_CHORUS_MIX] = param_from_value(P_CHORUS_MIX, (float)d->chorus);
    b[P_REVERB_TYPE] = param_from_value(P_REVERB_TYPE, (float)d->rtype);
    b[P_REVERB_AMOUNT] = param_from_value(P_REVERB_AMOUNT, (float)d->reverb);
    for (unsigned k = 0; k < sizeof delays / sizeof delays[0]; ++k) {
        if (delays[k].slot != slot) continue;
        b[P_DLY_TYPE] = param_from_value(P_DLY_TYPE, (float)delays[k].type);
        b[P_DLY_SYNC] = param_from_value(P_DLY_SYNC, (float)delays[k].sync);
        if (delays[k].ms) b[P_DLY_TIME] = param_from_value(P_DLY_TIME, (float)delays[k].ms * 0.001f);
        b[P_DLY_FEEDBACK] = param_from_value(P_DLY_FEEDBACK, (float)delays[k].fb);
        b[P_DLY_MIX] = param_from_value(P_DLY_MIX, (float)delays[k].mix);
        b[P_DLY_MOD] = param_from_value(P_DLY_MOD, (float)delays[k].mod);
    }
    /* Routes: joystick, inputs and FM knob stay useful (0-5); 6 = ENV 1 ->
       LEVEL; 7 = ENV 2 -> CUTOFF; 8 = slow drift. */
    out->sound.routes[4].depth = 0.12f;
    out->sound.routes[5].depth = 0.20f;
    out->sound.routes[6] = (mod_route){1, SRC_ENV1, P_LEVEL, (float)d->level * 0.01f, 0.0f};
    out->sound.routes[7] = d->filter != F_NONE && d->fenv
        ? (mod_route){1, SRC_ENV2, P_FILTER_CUTOFF, (float)d->fenv * 0.01f, 0.0f} : (mod_route){0};
    if (d->drift) out->sound.routes[8] = (mod_route){1, SRC_LFO1, P_VEC_X, 0.08f, 0.0f};
    if (model_pitch_on_timbre(d->model)) {
        /* FM knob gets the complete range; the joystick receives the old
           timbre setting. Its absolute position sets the pitch control. */
        b[P_TIMBRE] = 0.0f;
        b[P_VEC_X] = d->timbre * 0.01f;
        out->sound.routes[4].depth = 1.0f;
    }
    if (model_pitch_on_color(d->model)) {
        b[P_COLOR] = (d->y + 100) * 0.005f;
        b[P_VEC_Y] = d->color * 0.01f;
    }
    return 0;
}
