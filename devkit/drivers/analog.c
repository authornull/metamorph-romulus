/* Register map: STM32H750 CMSIS header / RM0433. ADC kernel clock: PLL3R
 * 96 MHz (stock ADC clock source), /8 = 12 MHz, BOOST range 6.25-12.5 MHz.
 * Long sampling time (387.5 cycles) favours accuracy over speed here. */
#include "analog.h"
#include "victor_dev.h"

#define RCC 0x58024400u
#define ADC1 0x40022000u
#define ADC2 0x40022100u
#define ADC12_CCR 0x40022308u
#define ADC3 0x58026000u
#define ADC3_CCR 0x58026308u
#define DAC1 0x40007400u
#define GPIOA 0x58020000u
#define GPIOB 0x58020400u
#define GPIOC 0x58020800u
#define GPIOD 0x58020c00u

#define ISR 0x00u
#define CR 0x08u
#define CFGR 0x0cu
#define SMPR1 0x14u
#define SMPR2 0x18u
#define PCSEL 0x1cu
#define SQR1 0x30u
#define DR 0x40u

static const uint8_t adc1_channel[ANALOG_ADC1_COUNT] = {16, 17, 14, 4, 11, 7, 8, 5};

static void analog_pin(uint32_t port, unsigned pin)
{
    REG32(port) |= 3u << (2u * pin);
    REG32(port + 0x0cu) &= ~(3u << (2u * pin));
}

static void wait(uint32_t addr, uint32_t mask, uint32_t want)
{
    for (uint32_t n = 0; n < 1000000u && (REG32(addr) & mask) != want; ++n) { }
}

static void adc_enable(uint32_t adc, uint32_t channels)
{
    REG32(adc + CR) = 1u << 28;                       /* DEEPPWD off, ADVREGEN on */
    for (volatile uint32_t d = 0; d < 20000u; ++d) { } /* > 10 us regulator start-up */
    REG32(adc + CR) |= 1u << 8;                       /* BOOST: 6.25-12.5 MHz */
    REG32(adc + CFGR) = 1u << 12;                     /* 16-bit, single, software, OVRMOD */
    REG32(adc + SMPR1) = 0x36db6db6u;                 /* 387.5 cycles, channels 0-9 */
    REG32(adc + SMPR2) = 0x36db6db6u;                 /* channels 10-19 */
    REG32(adc + PCSEL) = channels;
    REG32(adc + CR) |= (1u << 16) | (1u << 31);       /* ADCALLIN, ADCAL */
    wait(adc + CR, 1u << 31, 0);
    REG32(adc + ISR) = 1u;
    REG32(adc + CR) |= 1u;                            /* ADEN */
    wait(adc + ISR, 1u, 1u);
}

static uint16_t convert(uint32_t adc, unsigned channel)
{
    REG32(adc + SQR1) = channel << 6;                 /* one conversion */
    REG32(adc + ISR) = 1u << 2;
    REG32(adc + CR) |= 1u << 2;                       /* ADSTART */
    wait(adc + ISR, 1u << 2, 1u << 2);                /* EOC */
    return (uint16_t)REG32(adc + DR);
}

void analog_init(void)
{
    REG32(RCC + 0x58u) = (REG32(RCC + 0x58u) & ~(3u << 16)) | (1u << 16); /* ADCSEL = PLL3R */
    REG32(RCC + 0xd8u) |= 1u << 5;                    /* ADC12 */
    REG32(RCC + 0xe0u) |= 0xfu | (1u << 24);          /* GPIOA-D, ADC3 */
    REG32(RCC + 0xe8u) |= 1u << 29;                   /* DAC12 */
    (void)REG32(RCC + 0xe8u);

    analog_pin(GPIOA, 0); analog_pin(GPIOA, 1); analog_pin(GPIOA, 2); analog_pin(GPIOA, 7);
    analog_pin(GPIOC, 4); analog_pin(GPIOC, 1); analog_pin(GPIOC, 5); analog_pin(GPIOB, 1);
    analog_pin(GPIOC, 0); analog_pin(GPIOA, 4); analog_pin(GPIOA, 5);
    for (unsigned pin = 0; pin < 4; ++pin) {           /* mux select + inhibit */
        REG32(GPIOD + 0x18u) = pin == 3 ? 1u << 3 : 1u << (pin + 16u);
        REG32(GPIOD + 0x04u) &= ~(1u << pin);
        REG32(GPIOD) = (REG32(GPIOD) & ~(3u << (2u * pin))) | (1u << (2u * pin));
    }

    REG32(ADC12_CCR) = (REG32(ADC12_CCR) & ~((15u << 18) | (3u << 16))) | (4u << 18); /* async /8 */
    REG32(ADC3_CCR) = (REG32(ADC3_CCR) & ~((15u << 18) | (3u << 16))) | (4u << 18);
    uint32_t pcsel = 0;
    for (unsigned i = 0; i < ANALOG_ADC1_COUNT; ++i) pcsel |= 1u << adc1_channel[i];
    adc_enable(ADC1, pcsel);
    adc_enable(ADC2, 1u << 10);
    adc_enable(ADC3, 1u << 1);

    REG32(DAC1) = 1u | (1u << 16);                    /* EN1, EN2 (buffered) */
}

uint16_t analog_adc1(unsigned rank)
{
    return convert(ADC1, adc1_channel[rank & 7u]);
}

uint16_t analog_adc2(void)
{
    return convert(ADC2, 10);
}

uint16_t analog_mux(unsigned select)
{
    REG32(GPIOD + 0x18u) = 1u << 3;                   /* inhibit */
    REG32(GPIOD + 0x18u) = (7u << 16) | (select & 7u);
    REG32(GPIOD + 0x18u) = 1u << (3u + 16u);          /* enable */
    for (volatile uint32_t d = 0; d < 2000u; ++d) { } /* settle */
    return convert(ADC3, 1);
}

void analog_dac(unsigned channel, uint16_t value)
{
    REG32(DAC1 + (channel == 1 ? 0x08u : 0x14u)) = value & 0xfffu;
}

#define DMA1 0x40020000u
#define S1 (DMA1 + 0x28u)
#define DMAMUX1_C1 0x40020804u
#define SQR2 0x34u

static volatile uint16_t scan[ANALOG_ADC1_COUNT] VICTOR_DMA;

static void adc_stop(uint32_t adc)
{
    if (REG32(adc + CR) & (1u << 2)) {
        REG32(adc + CR) |= 1u << 4;               /* ADSTP */
        wait(adc + CR, 1u << 2, 0);
    }
}

void analog_scan_start(void)
{
    adc_stop(ADC1);
    adc_stop(ADC2);
    adc_stop(ADC3);
    /* Faster sampling for scanning: 64.5 cycles (code 5). At 12 MHz the
       8-rank ADC1 sequence repeats about every 50 us. */
    REG32(ADC1 + SMPR1) = 0x2db6db6du;
    REG32(ADC1 + SMPR2) = 0x2db6db6du;
    REG32(ADC1 + SQR1) = 7u | (16u << 6) | (17u << 12) | (14u << 18) | (4u << 24);
    REG32(ADC1 + SQR2) = 11u | (7u << 6) | (8u << 12) | (5u << 18);
    REG32(ADC1 + CFGR) = (1u << 13) | (1u << 12) | 3u; /* CONT, OVRMOD, DMA circular */

    REG32(RCC + 0xd8u) |= 1u;                     /* DMA1 */
    (void)REG32(RCC + 0xd8u);
    REG32(S1) = 0;
    while (REG32(S1) & 1u) { }
    REG32(DMA1 + 0x08u) = 0x3du << 6;             /* clear stream 1 flags */
    REG32(DMAMUX1_C1) = 9u;                       /* ADC1 */
    REG32(S1 + 0x08u) = ADC1 + DR;
    REG32(S1 + 0x0cu) = (uint32_t)(uintptr_t)scan;
    REG32(S1 + 0x04u) = ANALOG_ADC1_COUNT;
    REG32(S1 + 0x14u) = 0;
    /* PL medium, MSIZE/PSIZE 16-bit, MINC, CIRC, periph->mem, no interrupts */
    REG32(S1) = (1u << 16) | (1u << 13) | (1u << 11) | (1u << 10) | (1u << 8);
    REG32(S1) |= 1u;
    REG32(ADC1 + CR) |= 1u << 2;                  /* ADSTART */

    REG32(ADC2 + SQR1) = 10u << 6;
    REG32(ADC2 + CFGR) = (1u << 13) | (1u << 12); /* CONT, OVRMOD; read DR */
    /* V/OCT: 64.5-cycle samples, hardware oversampling x32 >> 5 (a 16-bit
       result about every 0.4 ms). A single conversion has ~900 counts of
       noise; stock similarly averages (v = (7 v + new) / 8 per conversion). */
    REG32(ADC2 + SMPR2) = 0x2db6db6du;
    REG32(ADC2 + 0x10u) = (31u << 16) | (5u << 5) | 1u; /* CFGR2: OVSR, OVSS, ROVSE */
    REG32(ADC2 + CR) |= 1u << 2;
    REG32(ADC3 + SQR1) = 1u << 6;
    REG32(ADC3 + CFGR) = (1u << 13) | (1u << 12);
    REG32(ADC3 + CR) |= 1u << 2;
}

uint16_t analog_scan_adc1(unsigned rank) { return scan[rank & 7u]; }
uint16_t analog_scan_adc2(void) { return (uint16_t)REG32(ADC2 + DR); }
uint16_t analog_scan_mux(void) { return (uint16_t)REG32(ADC3 + DR); }

void analog_mux_select(unsigned select)
{
    /* Select and enable together: analog_init leaves the mux inhibited (PD3
       high), and scan mode never goes through analog_mux(). */
    REG32(GPIOD + 0x18u) = (0xfu << 16) | (select & 7u);
}
