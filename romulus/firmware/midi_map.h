/* MIDI CC map (MIDI learn): which CC controls which parameter. Global, not
 * per patch; stored in the EEPROM (two copies at 0x1200 / 0x1240, inside the
 * firmware's write window, like the V/OCT calibration). Defaults when nothing
 * is stored: CC1 TIMBRE, CC74 COLOR, CC16 X, CC17 Y, CC7 LEVEL. */
#ifndef MACRO_MIDI_MAP_H
#define MACRO_MIDI_MAP_H
#include "params.h"

#define MIDI_MAP_SIZE 24

void midi_map_load(void);                       /* boot, after eeprom_init */
/* Next CC received is assigned to 'id' (cancel with id < 0). */
void midi_map_learn(int id);
int midi_map_learning(void);                    /* parameter being learned, or -1 */
/* A CC arrived (main loop). Returns the parameter it was learned for, if this
   CC completed a learn; otherwise -1. *param_out: mapped parameter or -1. */
int midi_map_cc(unsigned cc, int *param_out);
int midi_map_cc_of(int id);                     /* CC mapped to 'id', or -1 */
void midi_map_forget(int id);                   /* remove 'id' from the map (saved) */
/* n-th learned entry (0-based); 0 when there are fewer. */
int midi_map_entry(unsigned n, unsigned *cc, int *param);

#endif
