/* Audio DAC (PCM5100A) on SPI3 in I2S master mode, as configured by the stock
 * firmware. Blocking writes. Frame rate = SPI123 kernel clock / 1280:
 * 134.375 kHz with clocks_init() (stock), 50 kHz on the HSI fallback. */
#ifndef VICTOR_AUDIO_DRIVER_H
#define VICTOR_AUDIO_DRIVER_H
#include <stdint.h>

void audio_init(void);
uint32_t audio_sample_rate(void);
/* One frame: 'first' is the first word sent after the frame starts. */
void audio_write(int32_t first, int32_t second);

#endif
