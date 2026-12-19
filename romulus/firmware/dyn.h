/* Dynamics (DYN tab): a compressor or a limiter at the end of the effects,
 * stereo-linked (one gain for both channels, from the louder). Audio
 * interrupt, full rate.
 *   COMP: above THRESHOLD the level rises 1/RATIO as fast; ATTACK / RELEASE
 *         shape the detector; MAKEUP adds gain after.
 *   LIMIT: THRESHOLD with automatic gain: lowering it limits harder and
 *         raises the level by as much, peaks staying at the CEILING (the
 *         MAKEUP parameter shown as 0..-24 dB). 0.7 ms lookahead: nothing
 *         passes the ceiling and nothing is flattened; RELEASE as set. */
#ifndef MACRO_DYN_H
#define MACRO_DYN_H

enum { DYN_OFF, DYN_COMP, DYN_LIMIT, DYN_TYPES };

typedef struct {
    int type;
    float thresh_db, ratio, attack_s, release_s, makeup_db;
} dyn_settings;

void dyn_process(const dyn_settings *s, float *l, float *r, unsigned frames, float rate);
float dyn_reduction_db(void);   /* gain reduction now, <= 0 (for the DYN graph) */

#endif
