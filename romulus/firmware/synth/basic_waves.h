/* Generated single-cycle waves for the synthesis models that read wave
 * tables (FM carrier, TWIN GUIDE exciters). Romulus has no factory waves in
 * flash; these are built once at boot from a few harmonics each, so they
 * stay band-limited enough for carrier and excitation use. WAVE A-D pick
 * them by name on those models. */
#ifndef ROMULUS_BASIC_WAVES_H
#define ROMULUS_BASIC_WAVES_H

#define WAVE_LEN 128
#define BASIC_WAVES 8

extern const char *const basic_wave_names[BASIC_WAVES];
void basic_waves_init(void);
/* WAVE_LEN + 1 samples (the last repeats the first), -1..1. */
const float *basic_wave(int index);

#endif
