/* QUANTIZE scales (TUNE page): the Braids quantizer set, pitch degrees in
 * 1/128 semitone above the root (octave = 1536), so microtonal scales
 * (Pythagorean, quarter-tone, ragas, bagpipes, ranat) are exact. Values from
 * Mutable Instruments Braids quantizer_scales.h (MIT; many from midipal and
 * Yarns), except HIRAJOSHI (0 2 3 7 8 semitones), BAGPIPES (Highland pipe in
 * just intonation: 0 204 386 498 702 884 968 cents) and THAI RANAT (7 equal
 * steps per octave). Index 0 is OFF. Stored in patches as P_SCALE: append,
 * never reorder. */
#ifndef ROMULUS_SCALES_H
#define ROMULUS_SCALES_H
#include <stdint.h>

#define SCALE_COUNT 33                    /* OFF + 32 */

extern const char *const scale_labels[SCALE_COUNT];
/* Nearest degree of the scale to note (MIDI note number, fractional), with
   hysteresis: a held degree changes only once the note is 0.1 semitone closer
   to another. scale 0 (OFF) passes the note through. Audio interrupt only. */
float scale_quantize(float note, int scale);
/* Old 7-entry QUANTIZE values (patches before P_SCALE) <-> P_SCALE. */
int scale_from_legacy(int old);
int scale_to_legacy(int scale);

#endif
