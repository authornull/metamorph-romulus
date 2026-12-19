/* Factory waveforms, read from the module's own QSPI flash at boot. No wave
 * data is stored in this source tree. Layout (FIRMWARE_DECODING_ANALYSIS.md,
 * CRC confirmed on hardware): 126 groups x 4 variants x 128 float32 samples
 * at QSPI 0x40808. Group numbering follows the stock waveform list
 * (32 sine, 33 sawtooth, 34 square). */
#ifndef MACRO_WAVES_H
#define MACRO_WAVES_H
#include <stdint.h>

#define WAVE_GROUPS 126
#define WAVE_VARIANTS 4
#define WAVE_LEN 128
#define WAVE_HARMONICS (WAVE_LEN / 2)

/* Copy from memory-mapped QSPI; returns 0 on success. Requires
 * qspi_init_mapped(). Computes per-table RMS gains. */
int waves_init(void);

/* Bounds-checked: out-of-range indices select group 0 / variant 0. */
const int16_t *waves_table(unsigned group, unsigned variant);
/* Gain that brings the table to a common RMS (about -9 dBFS for a sine). */
float waves_gain(unsigned group, unsigned variant);

/* Band-limited copy for playback: keeps harmonics 1..max_harmonic (DC
 * removed), applies waves_gain(), writes WAVE_LEN + 1 samples (the extra
 * one repeats sample 0 for interpolation). Runs a 128-point DFT: call it from
 * the main loop when the wave or the pitch octave changes, not from audio. */
void waves_bandlimit(unsigned group, unsigned variant, unsigned max_harmonic, float *out);

/* Names and families. Names are read from the stock program image in the
 * module's QSPI (offset 0x1178C, 11-byte entries; validated by entry 32
 * reading "SINE"), else "WAVE 033"-style. Families group numbered variants
 * (ARCH 1..9, GLINT 1..13, ...), in order of first appearance;
 * members are sorted by their strongest partial above the fundamental (the
 * resonance), then by spectral centroid. Patches keep the
 * stock wave number, so the ordering never affects stored data. */
#define WAVE_NAME_LEN 10
const char *waves_name(unsigned group);
unsigned waves_family_count(void);
unsigned waves_family_of(unsigned group);
const char *waves_family_name(unsigned family);
unsigned waves_family_size(unsigned family);
unsigned waves_family_member(unsigned family, unsigned index);  /* -> group */
unsigned waves_member_index(unsigned group);                    /* position in its family */
#define WAVE_FAMILY_MAX 16                                     /* largest stock family */
/* Step through families (WAVE A-D select a family; stored as its darkest member). */
unsigned waves_step_family(unsigned group, int delta);
/* Step through the sorted order (families, then members), clamped. */
unsigned waves_step(unsigned group, int delta);
float waves_brightness(unsigned group);                         /* centroid, harmonics */

/* Highest harmonic that stays below 'ceiling' (fraction of the sample rate,
 * e.g. 0.45) for a given fundamental. */
unsigned waves_harmonic_limit(float freq_hz, float sample_rate, float ceiling);

#endif
