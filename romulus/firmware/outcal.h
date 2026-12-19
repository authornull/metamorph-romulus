/* X / Y OUT pitch calibration: per output, DAC codes per volt and the code
 * for 0 V, measured by looping the output into the (calibrated) V/OCT input
 * (SYSTEM > CALIBRATE X/Y OUT). Two EEPROM copies at 0x1180 / 0x11C0 with a
 * sequence number and CRC, like the V/OCT record. Uncalibrated, the outputs
 * assume the 12-bit DAC spans -5 V .. +5 V (not measured on the module). */
#ifndef ROMULUS_OUTCAL_H
#define ROMULUS_OUTCAL_H

typedef struct { float per_volt[2], zero[2]; } out_calibration;

void outcal_default(out_calibration *c);
int outcal_load(out_calibration *c);           /* 1 if a stored record was found */
int outcal_save(const out_calibration *c);     /* 0 = saved and verified */
/* From two measurements of one channel: DAC codes a, b gave volts va, vb.
   Returns 0 if the span is too small to use. */
int outcal_solve(out_calibration *c, int channel, float a, float va, float b, float vb);

#endif
