#include "scales.h"
#include "mathx.h"

typedef struct { uint8_t n; uint16_t deg[12]; } scale_def;

static const scale_def scales[SCALE_COUNT] = {
    {0, {0}},                                                                 /* OFF */
    {12, {0, 128, 256, 384, 512, 640, 768, 896, 1024, 1152, 1280, 1408}},     /* SEMITONE */
    {7, {0, 256, 512, 640, 896, 1152, 1408}},                                 /* IONIAN */
    {7, {0, 256, 384, 640, 896, 1152, 1280}},                                 /* DORIAN */
    {7, {0, 128, 384, 640, 896, 1024, 1280}},                                 /* PHRYGIAN */
    {7, {0, 256, 512, 768, 896, 1152, 1408}},                                 /* LYDIAN */
    {7, {0, 256, 512, 640, 896, 1152, 1280}},                                 /* MIXOLYDIAN */
    {7, {0, 256, 384, 640, 896, 1024, 1280}},                                 /* AEOLIAN */
    {7, {0, 128, 384, 640, 768, 1024, 1280}},                                 /* LOCRIAN */
    {6, {0, 384, 512, 896, 1152, 1280}},                                      /* BLUES MAJOR */
    {6, {0, 384, 640, 768, 896, 1280}},                                       /* BLUES MINOR */
    {5, {0, 256, 512, 896, 1152}},                                            /* PENTATONIC MAJOR */
    {5, {0, 384, 640, 896, 1280}},                                            /* PENTATONIC MINOR */
    {8, {0, 128, 384, 512, 640, 896, 1024, 1280}},                            /* FOLK */
    {5, {0, 128, 640, 896, 1024}},                                            /* JAPANESE */
    {5, {0, 128, 384, 896, 1024}},                                            /* GAMELAN */
    {7, {0, 256, 384, 768, 896, 1024, 1408}},                                 /* GYPSY */
    {7, {0, 128, 512, 640, 896, 1024, 1408}},                                 /* ARABIAN */
    {7, {0, 128, 512, 640, 896, 1024, 1280}},                                 /* FLAMENCO */
    {6, {0, 256, 512, 768, 1024, 1280}},                                      /* WHOLE TONE */
    {12, {0, 115, 261, 376, 522, 637, 783, 899, 1014, 1160, 1275, 1421}},     /* PYTHAGOREAN */
    {12, {0, 128, 256, 384, 448, 640, 768, 896, 1024, 1152, 1280, 1344}},     /* EB/4 */
    {12, {0, 128, 256, 384, 448, 640, 768, 896, 1024, 1152, 1280, 1408}},     /* E /4 */
    {12, {0, 128, 256, 384, 448, 640, 768, 896, 1024, 1088, 1280, 1408}},     /* EA/4 */
    {7, {0, 115, 494, 637, 899, 1014, 1393}},                                 /* BHAIRAV */
    {6, {0, 143, 494, 755, 1132, 1393}},                                      /* MARWA */
    {7, {0, 261, 522, 783, 899, 1160, 1421}},                                 /* YAMAN */
    {7, {0, 233, 376, 637, 899, 1132, 1275}},                                 /* KAFI */
    {7, {0, 261, 404, 637, 899, 1160, 1303}},                                 /* BHIMPALASREE */
    {5, {0, 115, 637, 899, 1275}},                                            /* BAIRAGI */
    {5, {0, 256, 384, 896, 1024}},                                            /* HIRAJOSHI */
    {7, {0, 261, 494, 637, 899, 1132, 1239}},                                 /* SCOTTISH BAGPIPES */
    {7, {0, 219, 439, 658, 878, 1097, 1317}},                                 /* THAI RANAT */
};

const char *const scale_labels[SCALE_COUNT] = {
    "OFF", "SEMITONE", "IONIAN", "DORIAN", "PHRYGIAN", "LYDIAN", "MIXOLYDIAN", "AEOLIAN", "LOCRIAN",
    "BLUES MAJ", "BLUES MIN", "PENTA MAJ", "PENTA MIN", "FOLK", "JAPANESE", "GAMELAN", "GYPSY", "ARABIAN",
    "FLAMENCO", "WHOLE TONE", "PYTHAGORAS", "EB/4", "E /4", "EA/4", "BHAIRAV", "MARWA", "YAMAN", "KAFI",
    "BHIMPALASI", "BAIRAGI", "HIRAJOSHI", "BAGPIPES", "THAI RANAT",
};

float scale_quantize(float note, int scale)
{
    static float held = -1000.0f;
    static int held_scale = -1;
    if (scale <= 0 || scale >= SCALE_COUNT) { held_scale = -1; return note; }
    if (scale != held_scale) { held = -1000.0f; held_scale = scale; }
    const scale_def *s = &scales[scale];
    /* Nearest degree, checking this octave's degrees and their neighbours a
       octave down and up. */
    float oct = floorf_fast(note * (1.0f / 12.0f)) * 12.0f, best = note, best_d = 1e9f;
    for (int o = -1; o <= 1; ++o)
        for (int i = 0; i < s->n; ++i) {
            float c = oct + 12.0f * (float)o + (float)s->deg[i] * (1.0f / 128.0f);
            float d = fabsf_fast(note - c);
            if (d < best_d) { best_d = d; best = c; }
        }
    if (held > -999.0f && fabsf_fast(note - held) < best_d + 0.1f) return held;
    held = best;
    return best;
}

/* Old order: OFF, CHROMATIC, MAJOR, MINOR, PENTA MAJ, PENTA MIN, WHOLE TONE. */
static const uint8_t legacy[7] = {0, 1, 2, 7, 11, 12, 19};

int scale_from_legacy(int old)
{
    return old >= 0 && old < 7 ? legacy[old] : 0;
}

int scale_to_legacy(int scale)
{
    for (int i = 0; i < 7; ++i) if (legacy[i] == scale) return i;
    return scale > 0 ? 1 : 0;                      /* others: CHROMATIC for older firmware */
}
