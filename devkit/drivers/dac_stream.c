/* Registers: STM32H750 CMSIS header; DAC trigger code 5 = TIM6_TRGO and
 * DMAMUX request 67 = DAC1_CH1 from ST's HAL (stm32h7xx_hal_dac.h / _dma.h). */
#include "dac_stream.h"
#include "victor_dev.h"

#define RCC 0x58024400u
#define GPIOA 0x58020000u
#define DAC1 0x40007400u
#define TIM6 0x40001000u
#define DMA1 0x40020000u
#define S2 (DMA1 + 0x40u)
#define DMAMUX1_C2 0x40020808u

#define RING 512u                    /* 8 blocks of 64 */
#define TARGET 192u                  /* writer stays ~3 blocks ahead of the DMA */
static uint32_t ring[RING] VICTOR_DMA;
static unsigned wr;
volatile uint32_t dac_stream_slips;

void dac_stream_start(void)
{
    for (unsigned i = 0; i < RING; ++i) ring[i] = 0x08000800u;     /* mid-scale */
    REG32(RCC + 0xd8u) |= 1u;                                       /* DMA1 */
    REG32(RCC + 0xe8u) |= (1u << 29) | (1u << 4);                   /* DAC12, TIM6 */
    REG32(RCC + 0xe0u) |= 1u;                                       /* GPIOA */
    (void)REG32(RCC + 0xe8u);
    REG32(GPIOA) |= (3u << 8) | (3u << 10);                         /* PA4, PA5 analog */

    REG32(DAC1) = 0;
    /* Both channels: trigger TIM6 (5), enabled triggers, buffered output;
       DMA request from channel 1 writes DHR12RD (both channels). */
    REG32(DAC1) = (5u << 2) | (1u << 1) | (1u << 12) | (5u << 18) | (1u << 17);
    REG32(DAC1) |= 1u | (1u << 16);                                 /* EN1, EN2 */

    REG32(S2) = 0;
    while (REG32(S2) & 1u) { }
    REG32(DMA1 + 0x08u) = 0x3du << 16;                              /* clear stream 2 flags */
    REG32(DMAMUX1_C2) = 67u;                                        /* DAC1_CH1 */
    REG32(S2 + 0x08u) = DAC1 + 0x20u;                               /* DHR12RD */
    REG32(S2 + 0x0cu) = (uint32_t)(uintptr_t)ring;
    REG32(S2 + 0x04u) = RING;
    REG32(S2 + 0x14u) = 0;
    /* PL high, 32-bit both sides, MINC, CIRC, memory -> peripheral */
    REG32(S2) = (2u << 16) | (2u << 13) | (2u << 11) | (1u << 10) | (1u << 8) | (1u << 6);
    REG32(S2) |= 1u;

    REG32(TIM6 + 0x00u) = 0;
    REG32(TIM6 + 0x28u) = 0;                                        /* PSC */
    REG32(TIM6 + 0x2cu) = 1487u;                                    /* ARR: 200 MHz / 1488 */
    REG32(TIM6 + 0x04u) = 2u << 4;                                  /* MMS = update -> TRGO */
    REG32(TIM6 + 0x00u) = 1u;                                       /* CEN */
    wr = TARGET;
}

void dac_stream_push(const uint16_t *x, const uint16_t *y, unsigned n)
{
    unsigned rd = RING - REG32(S2 + 0x04u);                         /* DMA position (NDTR) */
    unsigned ahead = (wr - rd) & (RING - 1u);
    unsigned count = n;
    if (ahead < TARGET - 64u) { ++count; ++dac_stream_slips; }      /* DMA catching up: repeat one */
    else if (ahead > TARGET + 64u) { --count; ++dac_stream_slips; } /* writer gaining: drop one */
    for (unsigned i = 0; i < count; ++i) {
        unsigned k = i < n ? i : n - 1u;
        ring[wr] = (x[k] & 0xfffu) | (uint32_t)(y[k] & 0xfffu) << 16;
        wr = (wr + 1u) & (RING - 1u);
    }
}
