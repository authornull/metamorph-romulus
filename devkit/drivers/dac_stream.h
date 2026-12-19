/* Audio-rate X OUT / Y OUT: DAC1 channels 1 and 2 (PA4/PA5) converted
 * together on every TIM6 update (TRGO), fed by DMA1 stream 2 from a ring of
 * dual 12-bit words. TIM6 runs at 200 MHz / 1488 = 134408.60 Hz; clocks_init
 * trims PLL2 fractionally so the I2S audio rate matches within ~0.02 Hz, and
 * dac_stream_push() absorbs the residual drift by repeating or dropping one
 * sample when the writer drifts out of its latency window. */
#ifndef VICTOR_DAC_STREAM_H
#define VICTOR_DAC_STREAM_H
#include <stdint.h>

void dac_stream_start(void);       /* after clocks_init(); replaces analog_dac() writes */
/* From the audio interrupt: n samples per channel, 12-bit codes. */
void dac_stream_push(const uint16_t *x, const uint16_t *y, unsigned n);
extern volatile uint32_t dac_stream_slips;   /* drift corrections so far */

#endif
