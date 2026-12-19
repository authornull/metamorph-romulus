/* Patches: name + sound (base parameters, routes, motion recordings), in
 * the external QSPI flash (0x1BF000-0x1FEFFF). Each slot has two copies; a
 * save erases and rewrites the older copy with a higher sequence number and
 * a CRC, so an interrupted save leaves the previous version loadable.
 * Nothing is written except on an explicit save. */
#ifndef MACRO_PATCH_H
#define MACRO_PATCH_H
#include <stdint.h>
#include "engine.h"

#define PATCH_SLOTS 32
#define PATCH_NAME_LEN 12

typedef struct {
    char name[PATCH_NAME_LEN + 1];
    engine_sound sound;
} patch;

void patch_init_default(patch *p);
/* The INIT patch's routes from the panel controls and jacks (joystick, X / Y
   IN, FM knob, FM IN); MOD > hold Y/MOD > DEFAULT CONTROLS restores them. */
#define PATCH_DEFAULT_CONTROLS 6
extern const mod_route patch_default_controls[PATCH_DEFAULT_CONTROLS];
/* Serialise to / from bytes (exposed for tests). Returns bytes or 0. */
unsigned patch_encode(const patch *p, uint32_t seq, uint8_t *out, unsigned size);
int patch_decode(const uint8_t *in, unsigned size, patch *p, uint32_t *seq);

/* 0 on success; nonzero: 1 empty or corrupt, 2 bus error, 3 refused. */
int patch_load(unsigned slot, patch *p);
int patch_save(unsigned slot, const patch *p);
/* Mark a slot empty (it then loads as empty, not as its factory preset). */
int patch_delete(unsigned slot);
/* Name only (for the browser); returns 0 if the slot holds a valid patch. */
int patch_peek_name(unsigned slot, char name[PATCH_NAME_LEN + 1]);

uint32_t crc32(const uint8_t *data, unsigned len);

#endif
