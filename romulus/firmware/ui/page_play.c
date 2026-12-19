/* PLAY page: patch and model, vector XY pad, output waveform, joystick
 * assignments, encoder parameter, modulation activity. */
#include "ui/ui.h"
#include "ui/gfx.h"
#include "ui/format.h"
#include "mathx.h"
#include "synth/model.h"

/* 9x7 model icons, one byte per row (bit 0x100 unused), MSB = left. */
static const uint16_t model_icons[6][7] = {
    {0x1ff, 0x183, 0x145, 0x129, 0x145, 0x183, 0x1ff},   /* VECTOR: square with X */
    {0x000, 0x0c6, 0x129, 0x129, 0x129, 0x0c6, 0x000},   /* SCAN: waves */
    {0x000, 0x021, 0x063, 0x0a5, 0x129, 0x031, 0x000},   /* ANALOG: saw */
    {0x000, 0x038, 0x044, 0x1ff, 0x044, 0x038, 0x000},   /* FOLD */
    {0x038, 0x044, 0x082, 0x010, 0x082, 0x044, 0x038},   /* FM: rings */
    {0x1ff, 0x000, 0x101, 0x101, 0x101, 0x000, 0x1ff},   /* STRING */
};

static void icon(int x, int y, const uint16_t *rows)
{
    for (int r = 0; r < 7; ++r)
        for (int c = 0; c < 9; ++c)
            if (rows[r] & (0x100 >> c)) gfx_pixel(x + c, y + r, INK_SET);
}

static float eff(const ui_view *v, param_id id)
{
    return clampf(v->base[id] + v->mod[id], 0.0f, 1.0f);
}

/* The first enabled route from 'source' tells what the joystick axis drives. */
static int route_from(const ui_view *v, mod_source source)
{
    for (int r = 0; r < MOD_ROUTES; ++r)
        if (v->routes[r].enabled && v->routes[r].source == source) return r;
    return -1;
}

static void header(const ui_view *v)
{
    char num[FMT_MAX];
    num[0] = (char)('0' + v->patch_number / 10 % 10);
    num[1] = (char)('0' + v->patch_number % 10);
    num[2] = 0;
    gfx_fill(0, 0, 13, 9, INK_SET);
    gfx_text(&font_body, 2, 8, num, INK_CLEAR);
    int model = (int)param_to_value(P_MODEL, v->base[P_MODEL]);
    char name[FMT_MAX];
    fmt_param(name, P_MODEL, v->base[P_MODEL]);
    int nw = gfx_text_right(&font_small, 127, 8, name, INK_SET);
    int icon_x = 127 - nw - 11;
    icon(icon_x, 1, model_icons[model < 0 ? 0 : (model > 5 ? 5 : model)]);
    char patch_name[FMT_MAX];
    unsigned i=0;
    while (i < sizeof patch_name - 1 && v->patch_name[i]) { patch_name[i]=v->patch_name[i]; ++i; }
    patch_name[i]=0;
    int available=icon_x-17-(v->dirty ? gfx_text_width(&font_body,"*") : 0);
    while (i && gfx_text_width(&font_body,patch_name)>available) patch_name[--i]=0;
    int w = gfx_text(&font_body, 16, 8, patch_name, INK_SET);
    if (v->dirty) gfx_text(&font_body, 17 + w, 8, "*", INK_SET);
    gfx_hline(0, 10, 128, INK_SET);
}

static void xy_pad(const ui_view *v)
{
    /* Vector square: the joystick's full travel. Sources at the cardinal
       points (Prophet VS layout): A west, B north, C east, D south; a corner
       is an even mix of its two neighbours. Labels sit outside the square. */
    const int x0 = 6, y0 = 18, size = 27, c = size / 2;
    gfx_rect(x0, y0, size, size, INK_SET);
    int model = (int)param_to_value(P_MODEL, v->base[P_MODEL]);
    if (model == 0) {
        gfx_text(&font_small, x0 - 6, y0 + c + 3, "A", INK_SET);
        gfx_text(&font_small, x0 + c - 1, y0 - 2, "B", INK_SET);
        gfx_text(&font_small, x0 + size + 2, y0 + c + 3, "C", INK_SET);
        gfx_text(&font_small, x0 + c - 1, y0 + size + 6, "D", INK_SET);
    } else {   /* other models: plain X / Y axes */
        gfx_text(&font_small, x0 + size + 2, y0 + c + 3, "X", INK_SET);
        gfx_text(&font_small, x0 + c - 1, y0 - 2, "Y", INK_SET);
    }
    for (int i = 2; i < size - 2; i += 3) {
        gfx_pixel(x0 + c, y0 + i, INK_SET);
        gfx_pixel(x0 + i, y0 + c, INK_SET);
    }
    int span = size - 7;
    int bx = x0 + 3 + (int)(v->base[P_VEC_X] * span + 0.5f), by = y0 + 3 + (int)((1.0f - v->base[P_VEC_Y]) * span + 0.5f);
    int mx = x0 + 3 + (int)(eff(v, P_VEC_X) * span + 0.5f), my = y0 + 3 + (int)((1.0f - eff(v, P_VEC_Y)) * span + 0.5f);
    gfx_rect(bx - 1, by - 1, 3, 3, INK_SET);
    gfx_fill(mx - 1, my - 1, 3, 3, INK_SET);
    if (mx != bx || my != by) gfx_line(bx, by, mx, my, INK_SET);
}

static void waveform(const ui_view *v)
{
    const int x0 = 40, y0 = 13, w = 88, h = 21;
    gfx_rect(x0, y0, w, h, INK_SET);
    int mid = y0 + h / 2, prev = 0;
    for (int i = 0; i < w - 4; ++i) {
        float s = clampf(v->wave[i * UI_WAVE_POINTS / (w - 4)], -1.0f, 1.0f);
        int y = mid - (int)(s * (float)(h / 2 - 2) + (s >= 0 ? 0.5f : -0.5f));
        if (i) gfx_line(x0 + 1 + i, prev, x0 + 2 + i, y, INK_SET);
        prev = y;
    }
}

static void joystick_line(const ui_view *v, int y, const char *axis, mod_source source)
{
    char val[FMT_MAX];
    gfx_fill(40, y - 8, 9, 9, INK_SET);
    gfx_text(&font_body, 42, y, axis, INK_CLEAR);
    int r = route_from(v, source);
    if (r < 0) { gfx_text(&font_body, 52, y, "-", INK_SET); return; }
    param_id dest = (param_id)v->routes[r].dest;
    gfx_text(&font_body, 52, y, model_param_name((int)param_to_value(P_MODEL, v->base[P_MODEL]), dest), INK_SET);
    fmt_param(val, dest, eff(v, dest));
    gfx_text_right(&font_body, 127, y, val, INK_SET);
}

static void footer(const ui_view *v)
{
    char val[FMT_MAX];
    gfx_hline(0, 52, 128, INK_SET);
    const param_desc *d = param_get(v->encoder_param);
    if (v->encoder_param == P_COUNT) {                     /* MASTER (global) */
        int n = fmt_int(val, v->master, 0);
        val[n] = '%'; val[n + 1] = 0;
        gfx_text(&font_body, 0, 62, "MASTER", INK_SET);
        gfx_text_right(&font_body, 74, 62, val, INK_SET);
        gfx_bar(77, 56, 16, 6, (float)v->master * 0.01f);
    } else if (d) {
        int model=(int)param_to_value(P_MODEL,v->base[P_MODEL]);
        gfx_text(&font_body, 0, 62, model_param_name(model,v->encoder_param), INK_SET);
        fmt_param(val, v->encoder_param, v->base[v->encoder_param]);
        gfx_text_right(&font_body, 74, 62, val, INK_SET);
        gfx_bar(77, 56, 16, 6, v->base[v->encoder_param]);
    }
    /* Activity: LFO 1-4 then ENV 1-4 as tiny level meters. */
    for (int i = 0; i < 8; ++i) {
        float s = v->source[SRC_LFO1 + i];
        float level = i < 4 ? 0.5f * (clampf(s, -1.0f, 1.0f) + 1.0f) : clampf(s, 0.0f, 1.0f);
        int x = 97 + i * 4 + (i >= 4 ? 2 : 0), hgt = (int)(level * 8.0f + 0.5f);
        gfx_vline(x, 54, 9, INK_SET);
        gfx_fill(x + 1, 63 - hgt, 2, hgt, INK_SET);
    }
}

void ui_draw_play(const ui_view *v)
{
    gfx_clear();
    header(v);
    xy_pad(v);
    waveform(v);
    joystick_line(v, 42, "X", SRC_JOY_X);
    joystick_line(v, 50, "Y", SRC_JOY_Y);
    footer(v);
}
