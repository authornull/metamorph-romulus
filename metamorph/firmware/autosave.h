/* Working sound: while the current sound has unsaved edits it is kept in the
 * EEPROM, so a power cycle comes back to it without touching any patch slot
 * (a saved sound comes back through the last slot instead). Two copies
 * (0x2000, 0x3000) written alternately, each with a sequence number and CRC;
 * a copy is written a page per UI frame a few seconds after the sound stops
 * changing, unchanged pages skipped, header last, so a power cut mid-write
 * leaves the other copy in use. Turning clean writes one small record. */
#ifndef MACRO_AUTOSAVE_H
#define MACRO_AUTOSAVE_H
#include "patch.h"

/* At boot: 1 with the working sound, its patch slot and whether it differs
   from that slot's saved version; 0 if there is none. */
int autosave_load(patch *p, int *slot, int *dirty);
/* Main loop, once per UI frame. */
void autosave_service(unsigned elapsed_ms);

#endif
