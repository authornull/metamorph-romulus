#ifndef MACRO_OUTPUTS_H
#define MACRO_OUTPUTS_H
#include <stdint.h>
#include "mod.h"

enum { OUTPUT_JOY, OUTPUT_MATRIX, OUTPUT_CENTER, OUTPUT_X_IN, OUTPUT_Y_IN,
       OUTPUT_LFO1, OUTPUT_LFO2, OUTPUT_LFO3, OUTPUT_LFO4,
       OUTPUT_ENV1, OUTPUT_ENV2, OUTPUT_ENV3, OUTPUT_ENV4, OUTPUT_GATE,
       OUTPUT_AUDIO_MAIN, OUTPUT_AUDIO_AUX,     /* audio-rate (engine.c) */
       /* 1 V/oct pitch (0 V = C4, calibrated by SYSTEM > CALIBRATE X/Y OUT):
          the last MIDI note; MIDI + SEQ / ARP; the whole played pitch after
          QUANTIZE. Then the last MIDI velocity. Appended: stored in patches. */
       OUTPUT_PITCH_MIDI, OUTPUT_PITCH_SEQ, OUTPUT_PITCH_QNT, OUTPUT_VELOCITY, OUTPUT_MODES };
/* Output is normalized, not a calibrated voltage. */
float output_signal(unsigned channel, unsigned mode, const mod_matrix *matrix);
uint16_t output_dac_code(float signal);
#endif
