/* PCM samples for the LA model, loaded at boot from the module's sample area
 * (QSPI 0x1B1000, built by the flasher from the user's own D-50 ROM dumps,
 * docs/images.js buildLaBank; nothing of it is in this repository). Decoded once to
 * 16-bit linear in SRAM1. Absent or corrupt: la_samples_count() is 0 and the
 * LA model plays its synth partials only. */
#ifndef MACRO_LA_SAMPLES_H
#define MACRO_LA_SAMPLES_H
#include <stdint.h>

#define LA_SAMPLE_RATE 32000.0f

typedef struct {
    const int16_t *data;
    uint32_t length;        /* samples */
    uint8_t loop;           /* 1: loops whole, 0: one-shot */
    float root_hz;
    char name[13];
} la_sample;

/* Main loop / boot, with QSPI mapped. Returns the number of samples found. */
int la_samples_load(void);
int la_samples_count(void);
const la_sample *la_sample_get(int index);   /* 0 if missing */

#endif
