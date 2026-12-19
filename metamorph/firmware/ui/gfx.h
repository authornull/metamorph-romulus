/* 1-bit graphics on the 128x64 framebuffer (SH1106 page layout: byte =
 * 8 vertical pixels, bit 0 at the top). Drawing is clipped to the screen. */
#ifndef MACRO_UI_GFX_H
#define MACRO_UI_GFX_H
#include <stdint.h>
#include "ui/font.h"

#define GFX_W 128
#define GFX_H 64

typedef enum { INK_CLEAR = 0, INK_SET = 1, INK_INVERT = 2 } gfx_ink;

extern uint8_t gfx_fb[GFX_W * GFX_H / 8];

void gfx_clear(void);
void gfx_pixel(int x, int y, gfx_ink ink);
void gfx_hline(int x, int y, int w, gfx_ink ink);
void gfx_vline(int x, int y, int h, gfx_ink ink);
void gfx_line(int x0, int y0, int x1, int y1, gfx_ink ink);
void gfx_rect(int x, int y, int w, int h, gfx_ink ink);        /* outline */
void gfx_fill(int x, int y, int w, int h, gfx_ink ink);
void gfx_dotted_hline(int x, int y, int w, int step);

/* Text with its baseline at y. Returns the advance width in pixels. */
int gfx_text(const font *f, int x, int y, const char *s, gfx_ink ink);
int gfx_text_width(const font *f, const char *s);
/* Right-aligned so the text ends at x. */
int gfx_text_right(const font *f, int x, int y, const char *s, gfx_ink ink);

/* Bars: outline of w x h; unipolar fill 0..1, or bipolar -1..1 around a centre mark. */
void gfx_bar(int x, int y, int w, int h, float value);
void gfx_bar_bipolar(int x, int y, int w, int h, float value);

#endif
