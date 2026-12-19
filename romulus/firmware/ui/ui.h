/* User interface: page drawing from a read-only view of the instrument.
 * Runs in the main loop at the display rate; never touches audio state
 * directly. */
#ifndef MACRO_UI_UI_H
#define MACRO_UI_UI_H
#include <stdint.h>
#include "mod.h"

#define UI_WAVE_POINTS 64

typedef struct {
    int patch_number;            /* 1-based */
    const char *patch_name;
    int dirty;                   /* unsaved changes */
    const float *base;           /* P_COUNT normalised base values */
    const float *mod;            /* P_COUNT modulation sums (this block) */
    const float *source;         /* SRC_COUNT source values */
    const mod_route *routes;     /* MOD_ROUTES */
    float wave[UI_WAVE_POINTS];  /* one output cycle, -1..1 */
    param_id encoder_param;      /* what the DATA encoder edits on PLAY; P_COUNT = MASTER */
    int master;                  /* MASTER volume, % */
} ui_view;

void ui_draw_play(const ui_view *v);

#endif
