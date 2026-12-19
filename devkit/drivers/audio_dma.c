/* Registers: STM32H750 CMSIS header; DMAMUX request SPI3_TX = 62 (ST HAL
 * stm32h7xx_hal_dma.h). Pins and I2SCFGR as drivers/audio.c. */
#include "audio_dma.h"
#include "clocks.h"
#include "victor_dev.h"

#define RCC 0x58024400u
#define GPIOA 0x58020000u
#define GPIOC 0x58020800u
#define SPI3 0x40003c00u
#define DMA1 0x40020000u
#define S0 (DMA1 + 0x10u)
#define DMAMUX1_C0 0x40020800u

static int32_t buffer[2 * AUDIO_BLOCK * 2] VICTOR_DMA;   /* two halves of interleaved frames */
static float scratch[AUDIO_BLOCK];
static audio_render_fn render_fn;
static uint32_t load, peak;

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

static void fill(int32_t *dst)
{
    uint32_t start = victor_cycles();
    render_fn(scratch, AUDIO_BLOCK);
    for (unsigned i = 0; i < AUDIO_BLOCK; ++i) {
        float s = scratch[i];
        if (s > 0.999999f) s = 0.999999f;
        if (s < -1.0f) s = -1.0f;
        dst[2 * i] = (int32_t)(s * 2147483648.0f);
        dst[2 * i + 1] = 0;
    }
    uint32_t period = (uint32_t)(((uint64_t)CLOCKS_SYSCLK_HZ * AUDIO_BLOCK) / audio_dma_rate());
    load = (victor_cycles() - start) * 1000u / period;
    if (load > peak) peak = load;
}

void DMA1_Stream0_IRQHandler(void)
{
    uint32_t flags = REG32(DMA1 + 0x00u);         /* LISR */
    REG32(DMA1 + 0x08u) = 0x3du;                  /* clear stream 0 flags */
    if (flags & (1u << 4)) fill(buffer);                       /* half: first half free */
    if (flags & (1u << 5)) fill(buffer + AUDIO_BLOCK * 2);     /* complete: second half */
}

void audio_dma_start(audio_render_fn render)
{
    render_fn = render;
    for (unsigned i = 0; i < sizeof buffer / sizeof buffer[0]; ++i) buffer[i] = 0;
    REG32(RCC + 0xd8u) |= 1u;                     /* DMA1 */
    REG32(RCC + 0xe0u) |= (1u << 0) | (1u << 2);  /* GPIOA, GPIOC */
    REG32(RCC + 0xe8u) |= 1u << 15;               /* SPI3 */
    (void)REG32(RCC + 0xe8u);
    alt6(GPIOC, 7); alt6(GPIOC, 10); alt6(GPIOC, 12); alt6(GPIOA, 15);

    REG32(SPI3 + 0x00u) = 0;
    REG32(S0) = 0;
    while (REG32(S0) & 1u) { }
    REG32(DMA1 + 0x08u) = 0x3du;
    REG32(DMAMUX1_C0) = 62u;                      /* SPI3_TX */
    REG32(S0 + 0x08u) = SPI3 + 0x20u;             /* PAR = TXDR */
    REG32(S0 + 0x0cu) = (uint32_t)(uintptr_t)buffer;
    REG32(S0 + 0x04u) = sizeof buffer / sizeof buffer[0];
    REG32(S0 + 0x14u) = 0;                        /* direct mode */
    /* PL high, MSIZE/PSIZE 32-bit, MINC, CIRC, mem->periph, HTIE, TCIE */
    REG32(S0) = (2u << 16) | (2u << 13) | (2u << 11) | (1u << 10) | (1u << 8) |
                (1u << 6) | (1u << 3) | (1u << 4);
    *(volatile uint8_t *)(uintptr_t)(0xe000e400u + 11u) = 0x20u; /* NVIC IPR is byte-wide */
    REG32(0xe000e100u) = 1u << 11;                /* enable DMA1_Stream0 IRQ */
    REG32(S0) |= 1u;

    REG32(SPI3 + 0x08u) = 0x20u | (1u << 15);     /* FIFO threshold, TXDMAEN */
    REG32(SPI3 + 0x0cu) = 0x80000000u;
    REG32(SPI3 + 0x50u) = 0x03024615u;            /* MCLK, /5, 32-bit MSB, master TX */
    REG32(SPI3 + 0x00u) = 1u;
    REG32(SPI3 + 0x00u) |= 1u << 9;               /* CSTART */
}

uint32_t audio_dma_rate(void) { return clocks_spi123_hz() / 1280u; }
uint32_t audio_dma_load_permille(void) { return load; }
uint32_t audio_dma_peak_permille(void) { return peak; }
