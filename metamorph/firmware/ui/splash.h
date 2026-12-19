/* Boot splash: "VICTOR METAMORPH", the version, and an optional status line. */
#ifndef MACRO_UI_SPLASH_H
#include <stdint.h>
#define MACRO_UI_SPLASH_H
void ui_splash_draw(const char *status);   /* into gfx_fb */
/* Boot animation frame, t = 0..1, into gfx_fb; page LED levels into leds. */
void ui_splash_frame(float t, uint8_t leds[16]);
#endif
