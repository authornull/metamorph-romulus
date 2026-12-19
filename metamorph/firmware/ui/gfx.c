#include "ui/gfx.h"

uint8_t gfx_fb[GFX_W * GFX_H / 8];

void gfx_clear(void)
{
    for (unsigned i = 0; i < sizeof gfx_fb; ++i) gfx_fb[i] = 0;
}

void gfx_pixel(int x, int y, gfx_ink ink)
{
    if ((unsigned)x >= GFX_W || (unsigned)y >= GFX_H) return;
    uint8_t *b = &gfx_fb[(y >> 3) * GFX_W + x], m = (uint8_t)(1u << (y & 7));
    if (ink == INK_SET) *b |= m;
    else if (ink == INK_CLEAR) *b &= (uint8_t)~m;
    else *b ^= m;
}

void gfx_hline(int x, int y, int w, gfx_ink ink)
{
    for (int i = 0; i < w; ++i) gfx_pixel(x + i, y, ink);
}

void gfx_vline(int x, int y, int h, gfx_ink ink)
{
    for (int i = 0; i < h; ++i) gfx_pixel(x, y + i, ink);
}

void gfx_line(int x0, int y0, int x1, int y1, gfx_ink ink)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        gfx_pixel(x0, y0, ink);
        if (x0 == x1 && y0 == y1) return;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void gfx_rect(int x, int y, int w, int h, gfx_ink ink)
{
    if (w <= 0 || h <= 0) return;
    gfx_hline(x, y, w, ink);
    if (h > 1) gfx_hline(x, y + h - 1, w, ink);
    gfx_vline(x, y + 1, h - 2, ink);
    if (w > 1) gfx_vline(x + w - 1, y + 1, h - 2, ink);
}

void gfx_fill(int x, int y, int w, int h, gfx_ink ink)
{
    for (int j = 0; j < h; ++j) gfx_hline(x, y + j, w, ink);
}

void gfx_dotted_hline(int x, int y, int w, int step)
{
    for (int i = 0; i < w; i += step) gfx_pixel(x + i, y, INK_SET);
}

static const font_glyph *glyph(const font *f, char c)
{
    unsigned code = (unsigned char)c;
    if (code < 32 || code > 126) code = '?';
    return &f->glyphs[code - 32];
}

int gfx_text(const font *f, int x, int y, const char *s, gfx_ink ink)
{
    int start = x;
    for (; *s; ++s) {
        const font_glyph *g = glyph(f, *s);
        const uint8_t *bits = f->bitmap + g->offset;
        int stride = (g->w + 7) / 8, top = y - g->y - g->h;
        for (int r = 0; r < g->h; ++r)
            for (int c = 0; c < g->w; ++c)
                if (bits[r * stride + c / 8] & (0x80 >> (c & 7))) gfx_pixel(x + g->x + c, top + r, ink);
        x += g->advance;
    }
    return x - start;
}

int gfx_text_width(const font *f, const char *s)
{
    int w = 0;
    for (; *s; ++s) w += glyph(f, *s)->advance;
    return w;
}

int gfx_text_right(const font *f, int x, int y, const char *s, gfx_ink ink)
{
    int w = gfx_text_width(f, s);
    gfx_text(f, x - w, y, s, ink);
    return w;
}

void gfx_bar(int x, int y, int w, int h, float value)
{
    if (value < 0.0f) value = 0.0f;
    if (value > 1.0f) value = 1.0f;
    gfx_rect(x, y, w, h, INK_SET);
    gfx_fill(x + 1, y + 1, (int)((float)(w - 2) * value + 0.5f), h - 2, INK_SET);
}

void gfx_bar_bipolar(int x, int y, int w, int h, float value)
{
    if (value < -1.0f) value = -1.0f;
    if (value > 1.0f) value = 1.0f;
    gfx_rect(x, y, w, h, INK_SET);
    int mid = x + w / 2, len = (int)((float)(w / 2 - 1) * (value < 0 ? -value : value) + 0.5f);
    if (value >= 0.0f) gfx_fill(mid, y + 1, len, h - 2, INK_SET);
    else gfx_fill(mid - len, y + 1, len, h - 2, INK_SET);
    gfx_vline(mid, y - 1, h + 2, INK_INVERT);   /* centre mark through the fill */
    gfx_pixel(mid, y - 1, INK_SET);
    gfx_pixel(mid, y + h, INK_SET);
}
