/* LFO and envelope graphs (LFO / ENV pages). */
#ifndef MACRO_UI_GRAPHS_H
#define MACRO_UI_GRAPHS_H
#include "mod.h"

typedef struct {
    lfo_shape shape;
    float width, phase_offset;          /* width 0..1, offset in cycles */
    const motion_rec *motion;
    int axis;
    float live_phase;                   /* current phase from the engine */
} graph_lfo;

typedef struct {
    env_mode mode;
    float attack, decay, sustain, release, curve;      /* seconds, 0..1, -1..1 */
    float attack_norm, decay_norm, release_norm;       /* normalised times (widths) */
    const motion_rec *motion;
    int axis;
    int highlight;                      /* segment of the focused parameter, -1 none */
    env_stage stage;                    /* live state from the engine */
    float t, level;
    int active;                         /* MOTION playback running */
} graph_env;

void graph_lfo_draw(int x, int y, int w, int h, const graph_lfo *g);
void graph_env_draw(int x, int y, int w, int h, const graph_env *g);

#endif
