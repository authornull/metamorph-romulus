/* Display driver reproducing the stock firmware's setup:
 *  - SPI2 init 0x24008534 (HAL fields): master, TX-only, 8-bit, mode 0,
 *    software NSS, MBR /32, keep-IO-state.
 *  - Pins 0x24006bc4 / 0x240095a8 / 0x24009450: PB13 SCK, PB15 MOSI (AF5),
 *    PB12 CS (active low), PB14 D/C (low = command), PD8 reset (active low).
 *  - Command sequence 0x240095a8; page write 0x24009450 sends 02 10 B0+page
 *    (column 2 of 132) then 128 data bytes.
 * Kernel clock: SPI123 from clocks_init() (172 MHz -> 5.4 MHz SCK, as stock;
 * 2 MHz on the HSI fallback). Register addresses:
 * STM32H750 CMSIS device header. */
#include "display.h"
#include "victor_dev.h"

#define RCC 0x58024400u
#define GPIOB 0x58020400u
#define GPIOD 0x58020c00u
#define SPI2 0x40003800u
#define SPI_CR1 (SPI2 + 0x00u)
#define SPI_CFG1 (SPI2 + 0x08u)
#define SPI_CFG2 (SPI2 + 0x0cu)
#define SPI_SR (SPI2 + 0x14u)
#define SPI_IFCR (SPI2 + 0x18u)
#define SPI_TXDR8 (*(volatile uint8_t *)(uintptr_t)(SPI2 + 0x20u))

static void pin_out(uint32_t port, unsigned pin, int level)
{
    REG32(port + 0x18u) = level ? 1u << pin : 1u << (pin + 16u);
    REG32(port + 0x04u) &= ~(1u << pin);
    REG32(port) = (REG32(port) & ~(3u << (2u * pin))) | (1u << (2u * pin));
}

static void pin_set(uint32_t port, unsigned pin, int level)
{
    REG32(port + 0x18u) = level ? 1u << pin : 1u << (pin + 16u);
}

static void pin_af(uint32_t port, unsigned pin, unsigned af)
{
    unsigned shift = (pin & 7u) * 4u;
    uint32_t afr = port + (pin < 8u ? 0x20u : 0x24u);
    REG32(afr) = (REG32(afr) & ~(15u << shift)) | (af << shift);
    REG32(port + 0x08u) |= 3u << (2u * pin);          /* very high speed */
    REG32(port + 0x0cu) &= ~(3u << (2u * pin));
    REG32(port) = (REG32(port) & ~(3u << (2u * pin))) | (2u << (2u * pin));
}

static void delay_cycles(uint32_t n)
{
    while (n--) __asm volatile ("nop");
}

uint32_t display_timeouts;

static void spi_wait_done(void)
{
    uint32_t n = 0;
    while (!(REG32(SPI_SR) & (1u << 12))) /* TXC */
        if (++n >= 100000u) { ++display_timeouts; return; }
}

static void spi_write(const uint8_t *data, unsigned len)
{
    for (unsigned i = 0; i < len; ++i) {
        uint32_t n = 0;
        while (!(REG32(SPI_SR) & 2u)) /* TXP */
            if (++n >= 100000u) { ++display_timeouts; return; }
        SPI_TXDR8 = data[i];
    }
    spi_wait_done();
}

static void command(const uint8_t *bytes, unsigned len)
{
    pin_set(GPIOB, 14, 0);
    spi_write(bytes, len);
}

void display_init(void)
{
    REG32(RCC + 0xe0u) |= (1u << 1) | (1u << 3);                    /* GPIOB, GPIOD */
    (void)REG32(RCC + 0xe0u);
    REG32(RCC + 0xe8u) |= 1u << 14;                                 /* SPI2 */
    (void)REG32(RCC + 0xe8u);

    pin_out(GPIOB, 12, 1);
    pin_out(GPIOB, 14, 0);
    pin_out(GPIOD, 8, 1);
    pin_af(GPIOB, 13, 5);
    pin_af(GPIOB, 15, 5);

    /* SSI must be high before MASTER is set: with software NSS, SSI low
       reads as another master and raises MODF, clearing MASTER and SPE. */
    REG32(SPI_CR1) = 1u << 12;                                      /* SSI, SPE off */
    REG32(SPI_IFCR) = 1u << 9;                                      /* clear MODF */
    REG32(SPI_CFG1) = (4u << 28) | 7u;                              /* /32, 8-bit */
    REG32(SPI_CFG2) = (1u << 31) | (1u << 26) | (1u << 22) | (1u << 17); /* AFCNTR SSM MASTER TX */
    REG32(SPI_CR1) |= 1u;                                           /* SPE */
    REG32(SPI_CR1) |= 1u << 9;                                      /* CSTART */

    pin_set(GPIOD, 8, 0);
    delay_cycles(200000);
    pin_set(GPIOD, 8, 1);
    delay_cycles(200000);
    pin_set(GPIOB, 12, 0);
    static const uint8_t init[] = {
        0xae, 0xd5, 0x80, 0xa8, 0x3f, 0xd3, 0x00, 0x40, 0xad, 0x8b, 0x32,
        0xa1, 0xc8, 0xda, 0x12, 0x81, 0x50, 0xd9, 0x1f, 0xdb, 0x40, 0xa4, 0xa6, 0xaf,
    };
    command(init, sizeof init);
    pin_set(GPIOB, 12, 1);
}

void display_flush(const uint8_t fb[DISPLAY_W * DISPLAY_H / 8])
{
    pin_set(GPIOB, 12, 0);
    for (unsigned page = 0; page < 8u; ++page) {
        const uint8_t addr[3] = {0x02, 0x10, (uint8_t)(0xb0u + page)};
        command(addr, 3);
        pin_set(GPIOB, 14, 1);
        spi_write(fb + page * DISPLAY_W, DISPLAY_W);
    }
    pin_set(GPIOB, 12, 1);
}

/* Contrast (SH1106 0x81): the panel's brightness, 0..255 (init: 0x50). */
void display_set_contrast(uint8_t level)
{
    const uint8_t cmd[2] = {0x81, level};
    pin_set(GPIOB, 12, 0);
    command(cmd, 2);
    pin_set(GPIOB, 12, 1);
}
