#include "ui/splash.h"
#include "ui/gfx.h"
#include "mathx.h"
#include "version.h"

static void centered(const font *f, int y, const char *s)
{
    gfx_text(f, (128 - gfx_text_width(f, s)) / 2, y, s, INK_SET);
}

/* While booting: a flat scope line (the animation starts from it), or the
   status (errors). */
void ui_splash_draw(const char *status)
{
    gfx_clear();
    if (status) {
        centered(&font_large, 19, "VICTOR");
        centered(&font_large, 36, "METAMORPH");
        centered(&font_body, 51, "VERSION " VICTOR_CFW_VERSION);
        centered(&font_small, 60, status);
        return;
    }
    gfx_hline(8, 32, 112, INK_SET);
}

static float ease_out(float x) { x = clampf(x, 0.0f, 1.0f); return 1.0f - (1.0f - x) * (1.0f - x); }

/* One wave sample: sine -> triangle -> saw -> square as m goes 0..3. */
static float morph_wave(float ph, float m)
{
    ph -= floorf_fast(ph);
    float s = sin2pi(ph);
    float tri = ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
    float saw = 2.0f * ph - 1.0f;
    float sq = ph < 0.5f ? 1.0f : -1.0f;
    float k = m - floorf_fast(m);
    tri = -tri;                                          /* starts like the sine */
    if (m < 1.0f) return s + k * (tri - s);
    if (m < 2.0f) return tri + k * (saw - tri);
    return saw + (m >= 3.0f ? 1.0f : k) * (sq - saw);
}

/* Boot animation frame, t = 0..1 (about 1.6 s): a wave morphing sine to
   square, collapsing while METAMORPH drops in letter by letter, VICTOR
   typing in above, an underline sweep and the version. leds: page LED
   levels (leds_set_levels order) - a chase, then one amber flash. */
void ui_splash_frame(float t, uint8_t leds[16])
{
    gfx_clear();
    /* Wave: grows, morphs and scrolls (0 .. 0.55), then flattens. */
    float amp = t < 0.35f ? 12.0f * ease_out(t / 0.35f) : 12.0f * (1.0f - ease_out((t - 0.35f) / 0.2f));
    if (amp > 0.3f || t < 0.1f) {
        int prev = 32;
        for (int x = 8; x < 120; ++x) {
            float v = morph_wave((float)(x - 8) / 37.0f - t * 3.0f, clampf(t / 0.35f, 0.0f, 1.0f) * 3.0f);
            int y = 32 - (int)(v * amp);
            if (x > 8 && (y - prev > 1 || prev - y > 1)) gfx_vline(x, y < prev ? y : prev, (y < prev ? prev - y : y - prev) + 1, INK_SET);
            else gfx_pixel(x, y, INK_SET);
            prev = y;
        }
    }
    /* METAMORPH: each letter falls from the top and settles with a bounce. */
    static const char word[] = "METAMORPH";
    int total = gfx_text_width(&font_large, word), x = (128 - total) / 2;
    for (int i = 0; word[i]; ++i) {
        char one[2] = {word[i], 0};
        int w = gfx_text_width(&font_large, one);
        float start = 0.42f + 0.035f * (float)i, k = (t - start) / 0.14f;
        if (k > 0.0f) {
            float y;
            if (k < 0.7f) y = -4.0f + 40.0f * (k / 0.7f) * (k / 0.7f);          /* fall */
            else if (k < 1.0f) { float b = (k - 0.7f) / 0.3f; y = 36.0f - 5.0f * 4.0f * b * (1.0f - b); }   /* bounce */
            else y = 36.0f;
            gfx_text(&font_large, x, (int)y, one, INK_SET);
        }
        x += w;
    }
    /* VICTOR types in above, then the underline sweeps out and the version. */
    if (t > 0.72f) {
        static const char top[] = "VICTOR";
        int n = (int)((t - 0.72f) / 0.12f * 6.0f) + 1;
        char part[7] = {0};
        for (int i = 0; i < n && i < 6; ++i) part[i] = top[i];
        gfx_text(&font_large, (128 - gfx_text_width(&font_large, top)) / 2, 19, part, INK_SET);
    }
    if (t > 0.8f) {
        int half = (int)(ease_out((t - 0.8f) / 0.12f) * 52.0f);
        gfx_hline(64 - half, 40, 2 * half, INK_SET);
    }
    if (t > 0.9f) centered(&font_body, 51, "VERSION " VICTOR_CFW_VERSION);

    /* LEDs: page LEDs 1-6 chase in green, then all amber briefly. LED l < 4
       is level 8 + 2l (red) / +1 (green); LEDs 4-5 are 2(l-4) / +1. */
    for (int i = 0; i < 16; ++i) leds[i] = 0;
    if (t < 0.7f) {
        int l = (int)(t * 18.0f) % 6;
        leds[l < 4 ? 9 + 2 * l : 2 * (l - 4) + 1] = 255;
    } else if (t > 0.86f && t < 0.97f) {
        for (int l = 0; l < 6; ++l) {
            int r = l < 4 ? 8 + 2 * l : 2 * (l - 4);
            leds[r] = leds[r + 1] = 255;
        }
    }
}
