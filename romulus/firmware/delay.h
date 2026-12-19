/* DLY tab: a stereo delay between the chorus and the reverb (fx.c), with
 * eight characters. Its memory is SRAM4 (64 KiB at 0x38000000): two 16-bit
 * lines at half the effects rate (16.8 kHz), 0.97 s each. */
#ifndef MACRO_DELAY_H
#define MACRO_DELAY_H

enum { DLY_DIGITAL, DLY_BBD, DLY_TAPE, DLY_PINGPONG, DLY_MULTITAP, DLY_REVERSE, DLY_STUTTER, DLY_SHIMMER, DLY_TYPES };

typedef struct {
    int type;
    float time_s;           /* 0.01 .. ~0.97 (REVERSE: up to ~0.48) */
    float feedback, tone, mod;   /* 0..1 */
} delay_settings;

void delay_init(float tick_rate);
int delay_ok(void);         /* 0 if the memory test failed (the delay stays off) */
void delay_clear(void);
/* One tick at the effects rate: input in, wet out (no dry). */
void delay_tick(const delay_settings *s, float in_l, float in_r, float *wet_l, float *wet_r);

#endif
