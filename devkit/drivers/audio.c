/* SPI3/I2S setup from the tone test (../../tone-test/tone.c), which follows
 * the stock-code analysis in ../../../STOCK_APPLICATION_ANALYSIS.md:
 * PC7 MCK, PC10 CK, PC12 SDO, PA15 WS (AF6); I2SCFGR 0x03024615. */
#include "audio.h"
#include "clocks.h"
#include "victor_dev.h"

#define RCC 0x58024400u
#define GPIOA 0x58020000u
#define GPIOC 0x58020800u
#define SPI3 0x40003c00u

static void alt6(uint32_t gpio, unsigned pin)
{
    unsigned shift = (pin & 7u) * 4u;
    uint32_t afr = gpio + (pin < 8u ? 0x20u : 0x24u);
    REG32(afr) = (REG32(afr) & ~(15u << shift)) | (6u << shift);
    shift = pin * 2u;
    REG32(gpio + 0x08u) = (REG32(gpio + 0x08u) & ~(3u << shift)) | (2u << shift);
    REG32(gpio + 0x0cu) &= ~(3u << shift);
    REG32(gpio + 0x00u) = (REG32(gpio + 0x00u) & ~(3u << shift)) | (2u << shift);
}

void audio_init(void)
{
    REG32(RCC + 0xe0u) |= (1u << 0) | (1u << 2);
    (void)REG32(RCC + 0xe0u);
    REG32(RCC + 0xe8u) |= 1u << 15;
    (void)REG32(RCC + 0xe8u);
    alt6(GPIOC, 7);
    alt6(GPIOC, 10);
    alt6(GPIOC, 12);
    alt6(GPIOA, 15);
    REG32(SPI3 + 0x00u) = 0;
    REG32(SPI3 + 0x08u) = 0x20u;
    REG32(SPI3 + 0x0cu) = 0x80000000u;
    REG32(SPI3 + 0x50u) = 0x03024615u;  /* MCLK, /5, 32-bit MSB, master TX */
    REG32(SPI3 + 0x00u) = 1u;
    REG32(SPI3 + 0x00u) |= 1u << 9;
}

static void send(uint32_t v)
{
    while (!(REG32(SPI3 + 0x14u) & 2u)) { } /* TXP; callers run a watchdog */
    REG32(SPI3 + 0x20u) = v;
}

void audio_write(int32_t first, int32_t second)
{
    /* An underrun (SR.UDR) stops the I2S stream on this part; observed on
       hardware after a display update starved it. Restart at a frame
       boundary so channel order is kept. DMA-fed audio will replace this. */
    if (REG32(SPI3 + 0x14u) & (1u << 5)) {
        REG32(SPI3 + 0x00u) = 0;
        REG32(SPI3 + 0x18u) = 0xff8u;   /* clear flags */
        REG32(SPI3 + 0x00u) = 1u;
        REG32(SPI3 + 0x00u) |= 1u << 9;
    }
    send((uint32_t)first);
    send((uint32_t)second);
}

uint32_t audio_sample_rate(void)
{
    return clocks_spi123_hz() / 1280u;  /* 256 * (2 * I2SDIV + ODD) = 256 * 5 */
}
