/* Browser build: X / Y OUT codes are kept for the page (web_api.c). */
#ifndef VICTOR_DAC_STREAM_H
#define VICTOR_DAC_STREAM_H
#include <stdint.h>
void dac_stream_start(void);
void dac_stream_push(const uint16_t *x, const uint16_t *y, unsigned n);
#endif
