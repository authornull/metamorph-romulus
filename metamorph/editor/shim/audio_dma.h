/* Browser build: the AudioWorklet calls the render callback (web_api.c). */
#ifndef VICTOR_AUDIO_DMA_H
#define VICTOR_AUDIO_DMA_H
#include <stdint.h>
#define AUDIO_BLOCK 64u
typedef void (*audio_render_fn)(float *out, unsigned frames);
void audio_dma_start(audio_render_fn render);
uint32_t audio_dma_rate(void);
uint32_t audio_dma_load_permille(void);
uint32_t audio_dma_peak_permille(void);
#endif
