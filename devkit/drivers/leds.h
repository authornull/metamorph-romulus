/* Front-panel LEDs: shift register(s) on SPI4, as set up by the stock
 * firmware (0x2400857c, 0x24006bc4, 0x2400708c): PE12 SCK, PE6 MOSI (AF5),
 * PE4 latch (low during the transfer, rising edge latches). Two bytes per
 * update, sent byte 0 then byte 1. Stock packing (0x2400ed78): LEDs 0-3 use
 * byte 1 bits (2n, 2n+1) for two colours, LEDs 4-5 byte 0 bits 0-3; byte 0
 * bits 4-7 are driven elsewhere. Physical positions: see ../README.md. */
#ifndef VICTOR_LEDS_H
#define VICTOR_LEDS_H
#include <stdint.h>

void leds_init(void);                    /* after clocks_init() */
void leds_write(uint8_t byte0, uint8_t byte1);

/* Software PWM (the shift register has none): a brightness 0..255 for each
 * of the 16 outputs (0-7 = byte 0 bits 0-7, 8-15 = byte 1 bits 0-7). Call
 * leds_pwm_tick() every ~250 us; each output is dithered (first-order
 * sigma-delta), so 50% toggles at about 2 kHz, well above visible flicker.
 * The register is only rewritten when a bit changes. */
void leds_set_levels(const uint8_t level[16]);
void leds_pwm_tick(void);

#endif
