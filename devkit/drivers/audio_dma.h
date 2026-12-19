/* DMA-driven audio: SPI3/I2S fed from a circular double buffer by DMA1
 * stream 0; each half is refilled in its interrupt by a render callback.
 * Only the first I2S word reaches MIX OUT, so output is mono. */
#ifndef VICTOR_AUDIO_DMA_H
#define VICTOR_AUDIO_DMA_H
#include <stdint.h>

#define AUDIO_BLOCK 64u   /* frames per callback: 0.48 ms at 134.375 kHz */

/* Fill 'frames' samples in [-1, 1]; runs in interrupt context. */
typedef void (*audio_render_fn)(float *out, unsigned frames);

/* After clocks_init(). Replaces audio_init()/audio_write(). */
void audio_dma_start(audio_render_fn render);
uint32_t audio_dma_rate(void);
/* Render time as a fraction of the block period, last and peak, x1000. */
uint32_t audio_dma_load_permille(void);
uint32_t audio_dma_peak_permille(void);

#endif
