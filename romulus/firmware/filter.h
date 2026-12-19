/* FLT page: a filter after the model, before LEVEL and the effects, at the
 * full audio rate on both channels. TYPE OFF (the default) bypasses it, so
 * older patches sound as before. Type numbers are stored in patches: append
 * new types, never reorder. */
#ifndef MACRO_FILTER_H
#define MACRO_FILTER_H

typedef enum {
    FILTER_OFF, FILTER_LP12, FILTER_LADDER, FILTER_BP, FILTER_HP,
    FILTER_NOTCH, FILTER_FORMANT, FILTER_COMB, FILTER_PHASER, FILTER_TYPES
} filter_type;

typedef struct {
    int type;
    float cutoff_hz;      /* with modulation and key tracking applied */
    float resonance;      /* 0..1 (1 = self-oscillation / maximum feedback) */
    float drive;          /* 0..1 */
    float spread;         /* 0..1: FORMANT peak spacing, COMB damping, PHASER notch spacing */
    float input;          /* 0..1: level into the filter, before DRIVE */
} filter_settings;

void filter_reset(void);
/* l / r: one block in place. 'stereo' 0: r is a copy of l, filtered once. */
void filter_process(const filter_settings *s, float *l, float *r, unsigned frames, float rate, int stereo);

#endif
