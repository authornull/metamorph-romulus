/* System clocks as configured by the stock firmware (FUN_24009994):
 * HSE 8 MHz -> PLL1 400 MHz SYSCLK (HCLK 200, APBx 100), PLL2P 172 MHz for
 * SPI1-3 (I2S audio, display), PLL3 48 MHz USB / 96 MHz ADC. Must run first. */
#ifndef VICTOR_CLOCKS_H
#define VICTOR_CLOCKS_H
#include <stdint.h>

#define CLOCKS_SYSCLK_HZ 400000000u
#define CLOCKS_SPI123_HZ 172043038u  /* 8 MHz / 7 * (301 + 617/8192) / 2 */

/* Returns 0 on success, else the failing step (1 VOS, 2 HSE, 3 PLL1,
 * 4 switch, 5 PLL2, 6 PLL3). On failure clocks stay on HSI 64 MHz with
 * SPI1-3 on per_ck (HSI). */
int clocks_init(void);
/* Kernel clock feeding SPI1-3 (I2S, display) after clocks_init(). */
uint32_t clocks_spi123_hz(void);

#endif
