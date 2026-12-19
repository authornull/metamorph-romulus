/* ADC inputs and DAC1 outputs, as mapped from the stock program
 * (../../../VICTOR_IO_AND_BOOT_RESEARCH.md, "Newly decoded ADC sequence").
 * Polled single conversions for bring-up; DMA scanning comes later. */
#ifndef VICTOR_ANALOG_H
#define VICTOR_ANALOG_H
#include <stdint.h>

/* ADC1 ranks 1-8 in stock order: INP16 PA0, INP17 PA1, INP14 PA2, INP4 PC4,
 * INP11 PC1, INP7 PA7, INP8 PC5, INP5 PB1. ADC2: INP10 PC0.
 * ADC3 INP1 on PC3_C reads the HC4051 output; select on PD0-PD2, PD3 is
 * pulsed around select changes (inhibit). */
#define ANALOG_ADC1_COUNT 8

void analog_init(void);                 /* after clocks_init() */
uint16_t analog_adc1(unsigned rank);    /* rank 0..7, 16-bit result */
uint16_t analog_adc2(void);
uint16_t analog_mux(unsigned select);   /* select 0..7 */
/* Continuous background scanning, after analog_init(): ADC1 ranks by DMA1
 * stream 1 into a circular buffer, ADC2 and ADC3 free-running. The polled
 * functions above must not be used afterwards. */
void analog_scan_start(void);
/* Latest ADC1 rank 0..7, ADC2 (V/OCT jack), and ADC3 (current mux input). */
uint16_t analog_scan_adc1(unsigned rank);
uint16_t analog_scan_adc2(void);
uint16_t analog_scan_mux(void);
/* Switch the HC4051; allow settling before analog_scan_mux() is trusted. */
void analog_mux_select(unsigned select);

/* Board signals (confirmed on hardware). */
enum {
    ANALOG_JOY_X = 0, ANALOG_JOY_Y = 1, ANALOG_VOCT_KNOB = 2, ANALOG_X_IN = 3,
    ANALOG_FM_IN = 4, ANALOG_FM_KNOB = 5, ANALOG_Y_IN = 6, ANALOG_GATE_IN = 7,
};
enum { MUX_GATE_DETECT = 3, MUX_Y_DETECT = 5, MUX_X_DETECT = 6 };

/* DAC1 channel 1 (PA4) and 2 (PA5), 12-bit. */
void analog_dac(unsigned channel, uint16_t value);

#endif
