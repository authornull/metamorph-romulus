#include "synth/basic_waves.h"
#include "mathx.h"

#define HARMONICS 24

const char *const basic_wave_names[BASIC_WAVES] = {
    "SINE", "TRIANGLE", "SAW", "SQUARE", "PULSE 25", "ORGAN", "HOLLOW", "BRIGHT",
};

static float tables[BASIC_WAVES][WAVE_LEN + 1];

/* Amplitude of harmonic h (1-based) for each wave; sine terms only. */
static float harmonic(int wave, int h)
{
    switch (wave) {
    case 0: return h == 1 ? 1.0f : 0.0f;
    case 1: return (h & 1) ? ((h & 3) == 1 ? 1.0f : -1.0f) / (float)(h * h) : 0.0f;
    case 2: return 1.0f / (float)h;
    case 3: return (h & 1) ? 1.0f / (float)h : 0.0f;
    case 4: return sin2pi(0.25f * (float)h * 0.5f) * 2.0f / (float)h;      /* 25 % pulse */
    case 5: return h == 1 ? 1.0f : (h == 2 ? 0.7f : (h == 3 ? 0.5f : (h == 4 ? 0.35f : (h == 6 ? 0.25f : (h == 8 ? 0.2f : 0.0f)))));
    case 6: return (h & 1) ? 1.0f / (float)(h > 1 ? h - 1 : 1) * (h > 9 ? 0.0f : 1.0f) : 0.0f;
    default: return 1.0f / sqrtf_fast((float)h);
    }
}

void basic_waves_init(void)
{
    for (int w = 0; w < BASIC_WAVES; ++w) {
        float peak = 1e-6f;
        for (int i = 0; i < WAVE_LEN; ++i) {
            float p = (float)i / (float)WAVE_LEN, v = 0.0f;
            for (int h = 1; h <= HARMONICS; ++h) {
                float a = harmonic(w, h);
                /* Fejer-style taper against ringing at the cut. */
                if (a != 0.0f) v += a * (1.0f - (float)(h - 1) / (float)HARMONICS) * sin2pi(p * (float)h);
            }
            tables[w][i] = v;
            if (fabsf_fast(v) > peak) peak = fabsf_fast(v);
        }
        for (int i = 0; i < WAVE_LEN; ++i) tables[w][i] /= peak;
        tables[w][WAVE_LEN] = tables[w][0];
    }
}

const float *basic_wave(int index)
{
    if (index < 0) index = 0;
    if (index >= BASIC_WAVES) index = BASIC_WAVES - 1;
    return tables[index];
}
