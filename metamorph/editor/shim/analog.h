/* Browser build stand-in for devkit/drivers/analog.h: the page sets the
 * knob, joystick and jack values (web_api.c). */
#ifndef VICTOR_ANALOG_H
#define VICTOR_ANALOG_H
#include <stdint.h>
#define ANALOG_ADC1_COUNT 8
uint16_t analog_scan_adc1(unsigned rank);
uint16_t analog_scan_adc2(void);
uint16_t analog_scan_mux(void);
void analog_mux_select(unsigned select);
void analog_dac(unsigned channel, uint16_t value);
enum {
    ANALOG_JOY_X = 0, ANALOG_JOY_Y = 1, ANALOG_VOCT_KNOB = 2, ANALOG_X_IN = 3,
    ANALOG_FM_IN = 4, ANALOG_FM_KNOB = 5, ANALOG_Y_IN = 6, ANALOG_GATE_IN = 7,
};
enum { MUX_GATE_DETECT = 3, MUX_Y_DETECT = 5, MUX_X_DETECT = 6 };
#endif
