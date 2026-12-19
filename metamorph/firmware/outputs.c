#include "outputs.h"
#include "mathx.h"

float output_signal(unsigned channel, unsigned mode, const mod_matrix *m)
{
    float v=0.0f;
    if (mode==OUTPUT_JOY) v=m->source[channel ? SRC_JOY_Y : SRC_JOY_X];
    else if (mode==OUTPUT_MATRIX) v=2.0f*m->dest[channel ? P_Y_OUT_CV : P_X_OUT_CV];
    else if (mode==OUTPUT_X_IN) v=m->source[SRC_X_IN];
    else if (mode==OUTPUT_Y_IN) v=m->source[SRC_Y_IN];
    else if (mode>=OUTPUT_LFO1 && mode<=OUTPUT_LFO4) v=m->source[SRC_LFO1+mode-OUTPUT_LFO1];
    else if (mode>=OUTPUT_ENV1 && mode<=OUTPUT_ENV4) v=m->source[SRC_ENV1+mode-OUTPUT_ENV1];
    else if (mode==OUTPUT_GATE) v=m->source[SRC_GATE];
    return clampf(v,-1.0f,1.0f);
}
uint16_t output_dac_code(float signal)
{
    return (uint16_t)(2047.5f + 2047.0f * clampf(signal,-1.0f,1.0f));
}
