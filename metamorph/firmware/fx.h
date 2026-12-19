/* FX section (fx.c): stereo chorus (Rings), delay (delay.c) and reverb (Warps Symbiote:
 * Caveman / Rings / Clouds / Elements voicings). Runs in the audio
 * interrupt after LEVEL; MIX OUT gets the left channel, AUDIO AUX the right. */
#ifndef MACRO_FX_H
#define MACRO_FX_H

enum { FX_REVERB_CAVEMAN, FX_REVERB_RINGS, FX_REVERB_CLOUDS, FX_REVERB_ELEMENTS };

typedef struct {
    float chorus_mix, chorus_rate, chorus_depth;              /* 0..1 */
    int reverb_type;
    float reverb_amount, reverb_time, reverb_diffusion, reverb_filter;   /* 0..1 */
    int delay_type;
    float delay_time_s, delay_feedback, delay_mix, delay_tone, delay_mod;  /* mix etc. 0..1 */
} fx_settings;

void fx_init(void);
/* l, r: in place. Mix 0 / amount 0 bypass that effect entirely. */
void fx_process(const fx_settings *s, float *l, float *r, unsigned frames, float sample_rate);

#endif
