/* Decoded from the stock SystemClock_Config at 0x24009994 (HAL init
 * structures); register fields from the STM32H750 CMSIS header / RM0433.
 * The ROM leaves the supply configuration unlocked (PWR_CR3.SCUEN = 1,
 * CSR1.ACTVOSRDY = 0, observed on hardware); VOS changes do not take effect
 * until it is locked. Like the stock code, keep the LDO and lock it. This
 * register is write-once per power-up. */
#include "clocks.h"
#include "victor_dev.h"

#define RCC 0x58024400u
#define RCC_CR (RCC + 0x00u)
#define RCC_CFGR (RCC + 0x10u)
#define RCC_D1CFGR (RCC + 0x18u)
#define RCC_D2CFGR (RCC + 0x1cu)
#define RCC_D3CFGR (RCC + 0x20u)
#define RCC_PLLCKSELR (RCC + 0x28u)
#define RCC_PLLCFGR (RCC + 0x2cu)
#define RCC_PLL1DIVR (RCC + 0x30u)
#define RCC_PLL2DIVR (RCC + 0x38u)
#define RCC_PLL3DIVR (RCC + 0x40u)
#define RCC_D1CCIPR (RCC + 0x4cu)
#define RCC_D2CCIP1R (RCC + 0x50u)
#define PWR_CSR1 0x58024804u
#define PWR_CR3 0x5802480cu
#define PWR_D3CR 0x58024818u
#define FLASH_ACR 0x52002000u

static uint32_t spi123_hz = 64000000u;

static int wait_set(uint32_t addr, uint32_t mask)
{
    for (uint32_t n = 0; n < 4000000u; ++n)
        if ((REG32(addr) & mask) == mask) return 1;
    return 0;
}

static uint32_t divr(unsigned n, unsigned p, unsigned q, unsigned r)
{
    return (n - 1u) | ((p - 1u) << 9) | ((q - 1u) << 16) | ((r - 1u) << 24);
}

static int fallback(int step)
{
    REG32(RCC_D1CCIPR) &= ~(3u << 28);                                  /* per_ck = HSI */
    REG32(RCC_D2CCIP1R) = (REG32(RCC_D2CCIP1R) & ~(7u << 12)) | (4u << 12); /* SPI123 = per_ck */
    spi123_hz = 64000000u;
    return step;
}

int clocks_init(void)
{
    /* USB voltage detector early, as ST's clock setup does (VDD33USB has time
       to be reported ready before the USB core starts). */
    REG32(0x5802480cu) |= 1u << 24;                                     /* PWR_CR3.USB33DEN */
    if (REG32(PWR_CR3) & (1u << 2))                                     /* SCUEN */
        REG32(PWR_CR3) = (REG32(PWR_CR3) & ~((1u << 2) | 1u)) | (1u << 1); /* LDO, lock */
    if (!wait_set(PWR_CSR1, 1u << 13)) return fallback(1);              /* ACTVOSRDY */
    /* Voltage scale 1 (VOS = 11), required for 400 MHz. */
    REG32(PWR_D3CR) |= 3u << 14;
    if (!wait_set(PWR_D3CR, 1u << 13)) return fallback(1);

    REG32(RCC_CR) |= 1u << 16;                                          /* HSEON (crystal) */
    if (!wait_set(RCC_CR, 1u << 17)) return fallback(2);

    /* PLL2/PLL3 may already run (the ROM DFU loader uses PLL3 for USB); the
       divider and config registers are ignored while a PLL is on, so stop
       them first and the settings below apply the same after DFU and after
       a cold boot. Neither is SYSCLK here. */
    REG32(RCC_CR) &= ~((1u << 26) | (1u << 28));                        /* PLL2ON, PLL3ON off */
    for (uint32_t n = 0; n < 4000000u && (REG32(RCC_CR) & ((1u << 27) | (1u << 29))); ++n) { }
    /* Source HSE; DIVM1 4, DIVM2 7, DIVM3 8. */
    REG32(RCC_PLLCKSELR) = 2u | (4u << 4) | (7u << 12) | (8u << 20);
    REG32(RCC_PLL1DIVR) = divr(400, 2, 4, 2);
    REG32(RCC_PLL2DIVR) = divr(301, 2, 1, 1);
    REG32(RCC_PLL3DIVR) = divr(384, 2, 8, 4);
    /* VCI ranges: PLL1 2-4 MHz (01), wide VCO; PLL2 and PLL3 1-2 MHz (00),
       which requires the medium VCO (VCOSEL = 1, 150-420 MHz: PLL2 344 MHz,
       PLL3 384 MHz; RM0433). With the wide VCO PLL3 did not lock on a cold
       boot, so USB had no 48 MHz clock (it only worked after the ROM DFU
       loader had started PLL3 itself). Enable P/Q/R of PLL1, P of PLL2,
       Q and R of PLL3. */
    /* PLL2 fractional trim (FRACN 617/8192): audio = 172.043038 MHz / 1280
       = 134408.62 Hz, matching TIM6 (200 MHz / 1488 = 134408.60 Hz) for the
       audio-rate X/Y outputs (dac_stream.c). Stock was N = 301 exactly. */
    REG32(RCC + 0x3cu) = 617u << 3;                                     /* PLL2FRACR */
    REG32(RCC_PLLCFGR) = (1u << 2) | (1u << 4) | (1u << 5) | (1u << 9) | (1u << 16) | (1u << 17) |
                         (1u << 18) | (1u << 19) | (1u << 23) | (1u << 24);   /* + PLL2FRACEN, PLL2/3 VCOSEL */

    REG32(RCC_CR) |= 1u << 24;                                          /* PLL1ON */
    if (!wait_set(RCC_CR, 1u << 25)) return fallback(3);

    /* 200 MHz AXI at VOS1: 2 wait states, WRHIGHFREQ 2. Raise before switching. */
    REG32(FLASH_ACR) = (REG32(FLASH_ACR) & ~0x3fu) | 0x22u;
    while ((REG32(FLASH_ACR) & 0x3fu) != 0x22u) { }
    REG32(RCC_D1CFGR) = 8u | (4u << 4);                                 /* HPRE /2, D1PPRE /2 */
    REG32(RCC_D2CFGR) = (4u << 4) | (4u << 8);                          /* D2PPRE1/2 /2 */
    REG32(RCC_D3CFGR) = 4u << 4;                                        /* D3PPRE /2 */
    REG32(RCC_CFGR) = (REG32(RCC_CFGR) & ~7u) | 3u;                     /* SYSCLK = PLL1 */
    for (uint32_t n = 0; ((REG32(RCC_CFGR) >> 3) & 7u) != 3u; ++n)
        if (n > 4000000u) return fallback(4);

    REG32(RCC_CR) |= 1u << 26;                                          /* PLL2ON */
    if (!wait_set(RCC_CR, 1u << 27)) return fallback(5);
    REG32(RCC_CR) |= 1u << 28;                                          /* PLL3ON */
    if (!wait_set(RCC_CR, 1u << 29)) return fallback(6);

    REG32(RCC_D2CCIP1R) = (REG32(RCC_D2CCIP1R) & ~(7u << 12)) | (1u << 12); /* SPI123 = PLL2P */
    spi123_hz = CLOCKS_SPI123_HZ;
    return 0;
}

uint32_t clocks_spi123_hz(void)
{
    return spi123_hz;
}
