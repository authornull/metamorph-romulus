#ifndef MACRO_PRESETS_H
#define MACRO_PRESETS_H
#include "patch.h"
#define FACTORY_PRESET_COUNT 32u
/* 0 on success, 1 if this slot has no built-in preset. */
int preset_factory(unsigned slot, patch *out);
#endif
