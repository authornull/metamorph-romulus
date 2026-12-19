/* LFO and envelope graphs for the LFO / ENV pages: the shape as the engine
 * will produce it, plus a live position marker. */
#include "ui/graphs.h"
#include "ui/gfx.h"
#include "mathx.h"

static float lfo_value(const graph_lfo *g, float p)
{
    p += g->phase_offset;
    p -= floorf_fast(p);
    switch (g->shape) {
    case LFO_SINE: return sin2pi(p);
    case LFO_TRI: return 1.0f - 4.0f * (p < 0.5f ? 0.5f - p : p - 0.5f);
    case LFO_SAW: return 1.0f - 2.0f * p;
    case LFO_RAMP: return 2.0f * p - 1.0f;
    case LFO_PULSE: return p < clampf(g->width, 0.01f, 0.99f) ? 1.0f : -1.0f;
    case LFO_MOTION: return motion_sample(g->motion, g->axis, p);
    default: {
        /* S&H: a fixed illustrative pattern of 8 steps (values are random). */
        static const float steps[8] = {0.6f, -0.3f, 0.9f, -0.8f, 0.1f, -0.5f, 0.4f, -0.1f};
        return steps[(int)(p * 8.0f) & 7];
    }
    }
}

static int to_y(int y, int h, float v)     /* -1..1 -> pixel row, +1 at the top */
{
    return y + 1 + (int)((1.0f - clampf(v, -1.0f, 1.0f)) * 0.5f * (float)(h - 3) + 0.5f);
}

void graph_lfo_draw(int x, int y, int w, int h, const graph_lfo *g)
{
    gfx_rect(x, y, w, h, INK_SET);
    gfx_dotted_hline(x + 2, y + h / 2, w - 4, 3);
    int prev = 0;
    for (int i = 0; i < w - 4; ++i) {
        int py = to_y(y, h, lfo_value(g, (float)i / (float)(w - 5)));
        if (i) gfx_line(x + 1 + i, prev, x + 2 + i, py, INK_SET);
        prev = py;
    }
    if (g->shape == LFO_MOTION && (!g->motion || !g->motion->duration_ms)) {
        gfx_fill(x + w / 2 - 22, y + h / 2 - 4, 44, 9, INK_CLEAR);
        gfx_text(&font_small, x + w / 2 - 20, y + h / 2 + 3, "NO RECORDING", INK_SET);
        return;
    }
    /* Live phase: a vertical marker and a dot on the curve. */
    float p = g->live_phase - floorf_fast(g->live_phase);
    int lx = x + 2 + (int)(p * (float)(w - 5) + 0.5f);
    for (int yy = y + 1; yy < y + h - 1; yy += 2) gfx_pixel(lx, yy, INK_INVERT);
    gfx_fill(lx - 1, to_y(y, h, lfo_value(g, p)) - 1, 3, 3, INK_SET);
}

void graph_env_draw(int x, int y, int w, int h, const graph_env *g)
{
    gfx_rect(x, y, w, h, INK_SET);
    int x0 = x + 2, x1 = x + w - 3, top = y + 2, bottom = y + h - 3;
    #define LEVEL_Y(l) (bottom - (int)((float)(bottom - top) * clampf(l, 0.0f, 1.0f) + 0.5f))
    if (g->mode == ENV_MODE_MOTION) {
        if (!g->motion || !g->motion->duration_ms) {
            gfx_text(&font_small, x + w / 2 - 20, y + h / 2 + 3, "NO RECORDING", INK_SET);
            return;
        }
        int prev = 0;
        for (int i = 0; i <= x1 - x0; ++i) {
            float v = motion_sample(g->motion, g->axis, (float)i / (float)(x1 - x0));
            int py = LEVEL_Y(0.5f * (v + 1.0f));
            if (i) gfx_line(x0 + i - 1, prev, x0 + i, py, INK_SET);
            prev = py;
        }
        if (g->active) {
            float dur = (float)g->motion->duration_ms * 0.001f;
            int lx = x0 + (int)(clampf(g->t / dur, 0.0f, 1.0f) * (float)(x1 - x0));
            for (int yy = y + 1; yy < y + h - 1; yy += 2) gfx_pixel(lx, yy, INK_INVERT);
        }
        return;
    }
    /* Segment widths follow each time's position on its (exponential) range,
       so long and short settings both stay readable; the shortest time is a
       vertical edge, as the stage is on the output. */
    int ad = g->mode == ENV_MODE_TRIG_AD;
    float wa = 25.0f * g->attack_norm, wd = 25.0f * g->decay_norm;
    float wr = ad ? 0.0f : 25.0f * g->release_norm, ws = ad ? 0.0f : 16.0f;
    float total = wa + wd + ws + wr;
    float scale = total > 0.01f ? (float)(x1 - x0) / total : 0.0f;
    int xa = x0 + (int)(wa * scale), xd = xa + (int)(wd * scale), xs = xd + (int)(ws * scale);
    float sustain = ad ? 0.0f : g->sustain;
    int seg_x[5] = {x0, xa, xd, xs, x1};
    float seg_from[4] = {0.0f, 1.0f, sustain, sustain}, seg_to[4] = {1.0f, sustain, sustain, 0.0f};
    int segments = ad ? 2 : 4;
    if (ad && total > 0.01f) seg_x[2] = x1;      /* absorb rounding */
    for (int sgm = 0; sgm < segments; ++sgm) {
        int sx = seg_x[sgm], ex = seg_x[sgm + 1];
        int prev = LEVEL_Y(seg_from[sgm]);
        for (int px = sx; px <= ex; ++px) {
            float f = ex > sx ? (float)(px - sx) / (float)(ex - sx) : 1.0f;
            float sh = sgm == 2 ? f : mod_env_shape(f, g->curve);
            float level = seg_from[sgm] + (seg_to[sgm] - seg_from[sgm]) * sh;
            int py = LEVEL_Y(level);
            gfx_line(px > sx ? px - 1 : px, prev, px, py, INK_SET);
            if (sgm == g->highlight) gfx_line(px > sx ? px - 1 : px, prev - 1, px, py - 1, INK_SET);  /* bold */
            prev = py;
        }
        if (sgm < segments - 1)
            for (int yy = top; yy <= bottom; yy += 3) gfx_pixel(ex, yy, INK_SET);
    }
    /* Live position: x from the stage and time in it, y from the level. */
    if (g->stage != ENV_IDLE) {
        float times[4] = {g->attack, g->decay, 1.0f, g->release};
        int sgm = g->stage == ENV_ATTACK ? 0 : g->stage == ENV_DECAY ? 1 : g->stage == ENV_SUSTAIN ? 2 : 3;
        if (ad && sgm > 1) sgm = 1;
        float f = sgm == 2 ? 0.5f : clampf(g->t / (times[sgm] > 1e-4f ? times[sgm] : 1e-4f), 0.0f, 1.0f);
        int lx = seg_x[sgm] + (int)(f * (float)(seg_x[sgm + 1] - seg_x[sgm]));
        gfx_fill(lx - 1, LEVEL_Y(g->level) - 1, 3, 3, INK_SET);
    }
    #undef LEVEL_Y
}
