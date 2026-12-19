/* Text formatting without a C library. Buffers must hold FMT_MAX bytes. */
#ifndef MACRO_UI_FORMAT_H
#define MACRO_UI_FORMAT_H
#include "params.h"

#define FMT_MAX 16

/* Integer with optional forced sign; returns the length. */
int fmt_int(char *buf, int value, int force_sign);
/* Fixed point: value with 'decimals' digits after the point. */
int fmt_fixed(char *buf, float value, int decimals, int force_sign);
/* A parameter's value (normalised) in its units, e.g. "62%", "-12 st",
 * "1.20 s", "440 Hz", "SINE". */
void fmt_param(char *buf, param_id id, float norm);
/* A modulation depth (fraction of range) in the destination's units, signed:
 * "+12 st", "-25%", "+0.50 s" (approximate for exponential ranges). */
void fmt_depth(char *buf, param_id id, float depth);

#endif
