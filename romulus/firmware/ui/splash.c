#include "ui/splash.h"
#include "ui/gfx.h"
#include "mathx.h"
#include "version.h"

static void centered(const font *f, int y, const char *s)
{
    gfx_text(f, (128 - gfx_text_width(f, s)) / 2, y, s, INK_SET);
}

/* While booting: the chip outline (the animation starts from it), or the
   status (errors). */
void ui_splash_draw(const char *status)
{
    gfx_clear();
    if (status) {
        centered(&font_large, 19, "VICTOR");
        centered(&font_large, 36, "ROMULUS");
        centered(&font_body, 51, "VERSION " VICTOR_CFW_VERSION);
        centered(&font_small, 60, status);
        return;
    }
    gfx_rect(40, 22, 49, 21, INK_SET);
}

static float ease_out(float x) { x = clampf(x, 0.0f, 1.0f); return 1.0f - (1.0f - x) * (1.0f - x); }

/* The chip: a 16-pin DIP, x 40..88, y 22..42, pins every 6 px. */
#define CX0 40
#define CX1 88
#define CY0 22
#define CY1 42
#define PINS 8

/* A decaying sampled tone, the sound streaming out of the ROM. */
static float rom_sample(int k)
{
    float n = (float)k;
    return exp2f_fast(-n * (1.0f / 45.0f)) * (sin2pi(n * 0.072f) + 0.45f * sin2pi(n * 0.207f + 0.15f));
}

static int pixel(const uint8_t *fb, int x, int y)
{
    return x >= 0 && x < GFX_W && y >= 0 && y < GFX_H && (fb[(y >> 3) * GFX_W + x] >> (y & 7) & 1u);
}

/* Stepped line through one value per column (held samples). */
static void stepped(int x, int y, int *prev)
{
    if (*prev >= 0 && y != *prev) gfx_vline(x, y < *prev ? y : *prev, (y < *prev ? *prev - y : y - *prev) + 1, INK_SET);
    else gfx_pixel(x, y, INK_SET);
    *prev = y;
}

/* Perimeter trace of the chip outline, 0..1. */
static void chip_outline(float p)
{
    const int w = CX1 - CX0, h = CY1 - CY0, total = 2 * (w + h);
    int q = (int)(p * (float)total);
    for (int i = 0; i < q; ++i) {
        int x, y;
        if (i < w) { x = CX0 + i; y = CY0; }
        else if (i < w + h) { x = CX1; y = CY0 + (i - w); }
        else if (i < 2 * w + h) { x = CX1 - (i - w - h); y = CY1; }
        else { x = CX0; y = CY1 - (i - 2 * w - h); }
        gfx_pixel(x, y, INK_SET);
    }
}

/* ROM read: address bus in on the left, counter on the top pins, data byte
   on the bottom pins, the sample out on the right. */
static void chip_scene(float t)
{
    chip_outline(ease_out(t / 0.15f));
    if (t > 0.15f) {                                     /* pin-1 notch and label */
        gfx_vline(CX0, 30, 5, INK_CLEAR);
        gfx_pixel(CX0 + 1, 30, INK_SET);
        gfx_pixel(CX0 + 1, 34, INK_SET);
        gfx_vline(CX0 + 2, 31, 3, INK_SET);
        gfx_text(&font_small, CX0 + (CX1 - CX0 - gfx_text_width(&font_small, "GM ROM")) / 2 + 1, 35, "GM ROM", INK_SET);
    }
    float read = (t - 0.22f) / 0.36f;                    /* 0..1 while reading */
    int reading = read > 0.0f && read < 1.0f;
    unsigned addr = reading ? (unsigned)(read * 900.0f) : 0u;
    int emitted = read > 0.0f ? (int)(clampf(read, 0.0f, 1.0f) * 150.0f) : 0;
    unsigned data = (unsigned)(int)(clampf(rom_sample(emitted), -1.0f, 1.0f) * 127.0f + 128.0f);
    for (int i = 0; i < 2 * PINS; ++i) {
        float g = clampf((t - 0.10f - 0.011f * (float)i) / 0.05f, 0.0f, 1.0f);
        int len = (int)(g * 4.0f + 0.5f);
        unsigned bit = i < PINS ? (addr >> (PINS - 1 - i)) & 1u : (data >> (2 * PINS - 1 - i)) & 1u;
        if (reading && len == 4 && !bit) len = 2;         /* a low line: a short pin */
        if (len <= 0) continue;
        int x = CX0 + 3 + 6 * (i % PINS);
        if (i < PINS) gfx_fill(x, CY0 - len, 2, len, INK_SET);
        else gfx_fill(x, CY1 + 1, 2, len, INK_SET);
    }
    if (t > 0.18f && t < 0.62f) {                        /* address bus traffic, marching in */
        int phase = (int)(t * 220.0f);
        for (int y = 26; y <= 38; y += 6)
            for (int x = 0; x < CX0 - 1; ++x)
                if (((x - phase) & 3) == 0) gfx_pixel(x, y, INK_SET);
    }
    if (emitted > 0) {                                   /* the sample, held per word, scrolling out */
        int prev = -1;
        for (int x = CX1 + 2; x < GFX_W; ++x) {
            int k = emitted - (x - CX1 - 2) / 2;
            if (k < 0) break;
            stepped(x, 32 - (int)roundf_fast(rom_sample(k) * 9.0f), &prev);
        }
    }
}

/* Boot animation frame, t = 0..1 (3.2 s; main.c then holds t = 1): a ROM chip draws itself and
   is read (address in, data on the pins, the sample out), a scan bar wipes
   it to reveal ROMULUS, whose rows glitch into place like settling bits;
   VICTOR types in above, a held-sample ripple underline sweeps out and
   decays flat, and the version. leds: page LED levels (leds_set_levels
   order) - the address counter while reading, then one amber flash. */
void ui_splash_frame(float t, uint8_t leds[16])
{
    static uint8_t scene[GFX_W * GFX_H / 8], word[GFX_W * GFX_H / 8];
    gfx_clear();
    if (t < 0.70f) chip_scene(t);
    if (t >= 0.55f) {
        int sweep = (int)(ease_out((t - 0.55f) / 0.15f) * (float)(GFX_W + 2));
        for (unsigned i = 0; i < sizeof scene; ++i) scene[i] = gfx_fb[i];
        gfx_clear();
        centered(&font_large, 36, "ROMULUS");
        float glitch = t < 0.66f ? 1.0f : 1.0f - clampf((t - 0.66f) / 0.10f, 0.0f, 1.0f);
        if (glitch > 0.0f) {                             /* bands of rows slip, like data bits, settling */
            for (unsigned i = 0; i < sizeof word; ++i) word[i] = gfx_fb[i];
            gfx_fill(0, 20, GFX_W, 18, INK_CLEAR);
            for (int y = 20; y < 38; ++y) {
                int o = (int)roundf_fast(2.0f * glitch * sin2pi((float)(y / 3) * 0.37f + t * 5.0f));
                for (int x = 0; x < GFX_W; ++x)
                    if (pixel(word, x - o, y)) gfx_pixel(x, y, INK_SET);
            }
        }
        if (t < 0.70f) {                                 /* right of the bar: still the chip */
            for (int x = sweep < 0 ? 0 : sweep; x < GFX_W; ++x)
                for (int p = 0; p < GFX_H / 8; ++p) gfx_fb[p * GFX_W + x] = scene[p * GFX_W + x];
            gfx_fill(sweep - 2, 0, 2, GFX_H, INK_INVERT);
        }
    }
    if (t > 0.74f) {                                     /* VICTOR types in */
        static const char top[] = "VICTOR";
        int n = (int)((t - 0.74f) / 0.10f * 6.0f) + 1;
        char part[7] = {0};
        for (int i = 0; i < n && i < 6; ++i) part[i] = top[i];
        gfx_text(&font_large, (128 - gfx_text_width(&font_large, top)) / 2, 19, part, INK_SET);
    }
    if (t > 0.80f) {                                     /* underline: a held-sample ripple decaying flat */
        float u = clampf((t - 0.80f) / 0.12f, 0.0f, 1.0f);
        int half = (int)(ease_out(u) * 52.0f), prev = -1;
        float amp = 3.0f * (1.0f - u);
        for (int x = 64 - half; x < 64 + half; ++x) {
            int k = (x < 64 ? 64 - x : x - 64) / 2;
            stepped(x, 41 - (int)roundf_fast(amp * rom_sample(k + 4)), &prev);
        }
    }
    if (t > 0.90f) centered(&font_body, 51, "VERSION " VICTOR_CFW_VERSION);

    /* LEDs: page LEDs 1-6 show the address counter while the ROM is read,
       then all amber briefly. LED l < 4 is level 8 + 2l (red) / +1 (green);
       LEDs 4-5 are 2(l-4) / +1. */
    for (int i = 0; i < 16; ++i) leds[i] = 0;
    if (t > 0.22f && t < 0.58f) {
        unsigned addr = (unsigned)((t - 0.22f) / 0.36f * 900.0f) >> 2;
        for (int l = 0; l < 6; ++l)
            if ((addr >> l) & 1u) leds[l < 4 ? 9 + 2 * l : 2 * (l - 4) + 1] = 255;
    } else if (t > 0.86f && t < 0.97f) {
        for (int l = 0; l < 6; ++l) {
            int r = l < 4 ? 8 + 2 * l : 2 * (l - 4);
            leds[r] = leds[r + 1] = 255;
        }
    }
}
