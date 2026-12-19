#ifndef MACRO_CALIBRATION_H
#define MACRO_CALIBRATION_H
#include <stdint.h>

typedef struct { uint16_t one, three; } voct_calibration;
int calibration_valid(voct_calibration c);
int calibration_load(voct_calibration *out);
/* 0 = saved; otherwise a CAL_SAVE_* step, ORed with the I2C error (1 timeout,
   2 NACK, 3 outside the write window) where there is one. */
enum { CAL_SAVE_SPAN = 0x10, CAL_SAVE_READ = 0x20, CAL_SAVE_WRITE = 0x30, CAL_SAVE_VERIFY = 0x40 };
int calibration_save(voct_calibration c);
float calibration_semitones(voct_calibration c, uint16_t raw);

#endif
