#include "leds.h"
#include "victor_dev.h"

#define RCC 0x58024400u
#define GPIOE 0x58021000u
#define SPI4 0x40013400u
#define SPI_TXDR8 (*(volatile uint8_t *)(uintptr_t)(SPI4 + 0x20u))

static void pin_af5(unsigned pin)
{
    unsigned shift = (pin & 7u) * 4u;
    uint32_t afr = GPIOE + (pin < 8u ? 0x20u : 0x24u);
    REG32(afr) = (REG32(afr) & ~(15u << shift)) | (5u << shift);
    REG32(GPIOE + 0x0cu) &= ~(3u << (2u * pin));
    REG32(GPIOE) = (REG32(GPIOE) & ~(3u << (2u * pin))) | (2u << (2u * pin));
}

void leds_init(void)
{
    REG32(RCC + 0xe0u) |= 1u << 4;                      /* GPIOE */
    REG32(RCC + 0xf0u) |= 1u << 13;                     /* SPI4 (APB2) */
    (void)REG32(RCC + 0xf0u);
    /* The stock loader can leave SPI4 active and SPI45SEL pointing at a
       PLL output that the custom clock setup does not enable. Select PCLK2
       and reset SPI4 so its protected configuration registers are writable. */
    REG32(RCC + 0x50u) &= ~(7u << 16);                  /* SPI45SEL = PCLK2 */
    REG32(RCC + 0x98u) |= 1u << 13;                     /* SPI4RST */
    (void)REG32(RCC + 0x98u);
    REG32(RCC + 0x98u) &= ~(1u << 13);
    (void)REG32(RCC + 0x98u);
    REG32(GPIOE + 0x18u) = 1u << 4;                     /* latch idle high */
    REG32(GPIOE + 0x04u) &= ~(1u << 4);
    REG32(GPIOE) = (REG32(GPIOE) & ~(3u << 8)) | (1u << 8);
    pin_af5(12);
    pin_af5(6);
    /* Same configuration as the display SPI: SSI before MASTER (MODF). */
    REG32(SPI4 + 0x00u) = 1u << 12;
    REG32(SPI4 + 0x18u) = 1u << 9;
    REG32(SPI4 + 0x08u) = (4u << 28) | 7u;              /* /32, 8-bit */
    REG32(SPI4 + 0x0cu) = (1u << 31) | (1u << 26) | (1u << 22) | (1u << 17);
    REG32(SPI4 + 0x00u) |= 1u;
    REG32(SPI4 + 0x00u) |= 1u << 9;
}

void leds_write(uint8_t byte0, uint8_t byte1)
{
    REG32(GPIOE + 0x18u) = 1u << (4u + 16u);            /* latch low */
    const uint8_t b[2] = {byte0, byte1};
    for (int i = 0; i < 2; ++i) {
        for (uint32_t n = 0; n < 100000u && !(REG32(SPI4 + 0x14u) & 2u); ++n) { }   /* TXP */
        SPI_TXDR8 = b[i];
    }
    for (uint32_t n = 0; n < 100000u && !(REG32(SPI4 + 0x14u) & (1u << 12)); ++n) { } /* TXC */
    REG32(GPIOE + 0x18u) = 1u << 4;                     /* latch high: outputs update */
}

static uint8_t levels[16];
static uint16_t acc[16];
static uint16_t shown = 0xffffu;
static int shown_valid;

void leds_set_levels(const uint8_t level[16])
{
    for (int i = 0; i < 16; ++i) levels[i] = level[i];
}

void leds_pwm_tick(void)
{
    uint16_t bits = 0;
    for (int i = 0; i < 16; ++i) {
        if (levels[i] == 255u) { bits |= (uint16_t)(1u << i); continue; }
        acc[i] = (uint16_t)(acc[i] + levels[i]);
        if (acc[i] >= 255u) { acc[i] = (uint16_t)(acc[i] - 255u); bits |= (uint16_t)(1u << i); }
    }
    if (shown_valid && bits == shown) return;
    leds_write((uint8_t)bits, (uint8_t)(bits >> 8));
    shown = bits;
    shown_valid = 1;
}
