/* 128x64 monochrome OLED on SPI2 (SH1106-type controller, 132 columns).
 * Framebuffer: 8 pages of 128 bytes, bit 0 = top pixel of each page. */
#ifndef VICTOR_DISPLAY_DRIVER_H
#define VICTOR_DISPLAY_DRIVER_H
#include <stdint.h>

#define DISPLAY_W 128
#define DISPLAY_H 64

void display_init(void);
/* Count of SPI waits that timed out (bring-up diagnostics). */
extern uint32_t display_timeouts;
/* Blocking transfer of the whole 1024-byte framebuffer (~4.5 ms at 2 MHz). */
void display_flush(const uint8_t fb[DISPLAY_W * DISPLAY_H / 8]);
void display_set_contrast(uint8_t level);   /* 0..255 */

#endif
