#include "synth/model.h"
#include "mathx.h"

/* These models expose oscillator detune, frequency ratio, chord, or pitch
 * spread on their original X input. Keep pitch off the joystick. */
int model_pitch_on_timbre(int model)
{
    switch (model) {
    case 1:  /* SCAN: detuned voice spread */
    case 2:  /* ANALOG: detune */
    case 6:  /* CHOIR: detune spread */
    case 7:  /* VIRTUAL ANALOG: detune */
    case 10: /* VOWEL: formant spread */
    case 11: /* GLISSON: grain pitch scatter */
    case 14: /* TOY OSC: note-tracked clock */
    case 20: /* PULSAR: formant ratio */
    case 24: /* PARTICLE BURST: chord width */
    case 25: /* PHASE FLOCK: oscillator detune spread */
    case 27: /* PLUCKED: chord */
    case 28: /* TWO OP FM: ratio */
    case 29: /* GRAIN FORMANT: ratio */
    case 31: /* SWARM: oscillator pitch spread */
    case 32: /* FILTER NOISE: frequency offset */
    case 33: /* PARTICLES: pitch spread */
    case 35: /* PHASE DISTORT: ratio */
        return 1;
    default: return 0;
    }
}
int model_pitch_on_color(int model)
{
    return model==27; /* PLUCKED: Y controls stochastic string detuning. */
}
void model_map_controls(int model, model_frame *f)
{
    if (model_pitch_on_timbre(model)) {
        float t=clampf(f->timbre,0.0f,1.0f);
        f->timbre=0.5f*(clampf(f->x,-1.0f,1.0f)+1.0f);
        f->x=2.0f*t-1.0f;
    }
    if (model_pitch_on_color(model)) {
        float c=clampf(f->color,0.0f,1.0f);
        f->color=0.5f*(clampf(f->y,-1.0f,1.0f)+1.0f);
        f->y=2.0f*c-1.0f;
    }
}
