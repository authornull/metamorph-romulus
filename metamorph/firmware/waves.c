#include "waves.h"
#include "qspi.h"
#include "victor_dev.h"

#define WAVE_BASE (QSPI_MAPPED + 0x40808u)

static int16_t tables[WAVE_GROUPS][WAVE_VARIANTS][WAVE_LEN] VICTOR_SRAM2;   /* 126 KiB; read only by waves_bandlimit (main loop) */
static float gains[WAVE_GROUPS][WAVE_VARIANTS];
static float cos_table[WAVE_LEN];
static char names[WAVE_GROUPS][WAVE_NAME_LEN + 1];
static float centroid[WAVE_GROUPS];
static float sort_key[WAVE_GROUPS];   /* strongest partial >= 2, then centroid */
static uint8_t family_of[WAVE_GROUPS], order[WAVE_GROUPS], rank[WAVE_GROUPS];
static uint8_t family_start[WAVE_GROUPS + 1], family_count;
static int names_valid;
static char family_names[WAVE_GROUPS][WAVE_NAME_LEN + 1];

static void load_names(void);
static void measure_brightness(void);
static void build_families(void);

static float sin_approx(float x)          /* x in [-pi, pi] */
{
    if (x > 1.5707963f) x = 3.1415927f - x;
    if (x < -1.5707963f) x = -3.1415927f - x;
    float x2 = x * x;
    return x * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f)));
}

int waves_init(void)
{
    for (unsigned i = 0; i < WAVE_LEN; ++i) {
        float x = 6.2831853f * (float)i / WAVE_LEN + 1.5707963f;   /* cos = sin(x + pi/2) */
        while (x > 3.1415927f) x -= 6.2831853f;
        cos_table[i] = sin_approx(x);
    }
    const volatile float *src = (const volatile float *)WAVE_BASE;
    for (unsigned g = 0; g < WAVE_GROUPS; ++g)
        for (unsigned v = 0; v < WAVE_VARIANTS; ++v) {
            float sum = 0.0f, mean = 0.0f;
            const volatile float *t = src + (g * WAVE_VARIANTS + v) * WAVE_LEN;
            for (unsigned i = 0; i < WAVE_LEN; ++i) mean += t[i];
            mean /= WAVE_LEN;
            for (unsigned i = 0; i < WAVE_LEN; ++i) {
                float s = t[i];
                if (!(s >= -1.0f)) s = -1.0f;   /* also catches NaN */
                if (s > 1.0f) s = 1.0f;
                tables[g][v][i] = (int16_t)(s * 32767.0f);
                float d = s - mean;
                sum += d * d;
            }
            float rms = sum / WAVE_LEN;
            /* Newton square root; target RMS 0.25 (-12 dBFS), cap the gain. */
            float r = rms > 1e-6f ? rms : 1e-6f, s = r > 1.0f ? r : 1.0f;
            for (int k = 0; k < 20; ++k) s = 0.5f * (s + r / s);
            float gain = 0.25f / s;
            gains[g][v] = gain > 8.0f ? 8.0f : gain;
        }
    load_names();
    measure_brightness();
    build_families();
    return 0;
}

#define NAME_TABLE (QSPI_MAPPED + 0x1178cu)

static unsigned stem_length(const char *n)
{
    unsigned len = 0;
    while (n[len]) ++len;
    while (len && ((n[len - 1] >= '0' && n[len - 1] <= '9') || n[len - 1] == ' ')) --len;
    return len;
}

static int same_family(const char *a, unsigned la, const char *b, unsigned lb, unsigned raw_a, unsigned raw_b)
{
    if (la == lb) {
        for (unsigned i = 0; i < la; ++i) if (a[i] != b[i]) return 0;
        return 1;
    }
    /* A shorter stem only matches if its name was cut at the 10-character
       limit (a name like "LONG STEM12" stored as "LONG STEM1"), so
       short stems stay apart from longer names that merely start with them. */
    const char *s = la < lb ? a : b, *l = la < lb ? b : a;
    unsigned ls = la < lb ? la : lb, raw = la < lb ? raw_a : raw_b;
    if (raw < WAVE_NAME_LEN || ls < 4) return 0;
    for (unsigned i = 0; i < ls; ++i) if (s[i] != l[i]) return 0;
    return 1;
}

static void load_names(void)
{
    const volatile char *table = (const volatile char *)NAME_TABLE;
    names_valid = table[32 * 11] == 'S' && table[32 * 11 + 1] == 'I' && table[32 * 11 + 2] == 'N' &&
                table[32 * 11 + 3] == 'E' && table[32 * 11 + 4] == ' ';
    for (unsigned g = 0; g < WAVE_GROUPS; ++g) {
        char *n = names[g];
        if (names_valid) {
            unsigned len = 0;
            for (unsigned i = 0; i < WAVE_NAME_LEN; ++i) {
                char ch = table[g * 11 + i];
                n[i] = (ch >= 32 && ch < 127) ? ch : ' ';
                if (n[i] != ' ') len = i + 1;
            }
            n[len] = 0;
        } else {
            const char *p = "WAVE ";
            unsigned i = 0;
            while (*p) n[i++] = *p++;
            n[i++] = (char)('0' + g / 100); n[i++] = (char)('0' + g / 10 % 10); n[i++] = (char)('0' + g % 10);
            n[i] = 0;
        }
    }
}

static void build_families(void)
{
    unsigned stem[WAVE_GROUPS], raw[WAVE_GROUPS];
    for (unsigned g = 0; g < WAVE_GROUPS; ++g) {
        stem[g] = stem_length(names[g]);
        raw[g] = 0;
        while (names[g][raw[g]]) ++raw[g];
        if (!names_valid) stem[g] = raw[g];
        if (!stem[g]) stem[g] = raw[g];
    }
    uint8_t rep[WAVE_GROUPS];   /* representative group of each family */
    family_count = 0;
    for (unsigned g = 0; g < WAVE_GROUPS; ++g) {
        unsigned f = 0;
        for (; names_valid && f < family_count; ++f) {
            unsigned r = rep[f];
            if (same_family(names[g], stem[g], names[r], stem[r], raw[g], raw[r])) break;
        }
        if (!names_valid) f = family_count; /* numbered fallbacks are individual waves */
        if (f == family_count) { rep[f] = (uint8_t)g; ++family_count; }
        family_of[g] = (uint8_t)f;
        if (stem[g] > stem[rep[f]]) rep[f] = (uint8_t)g;   /* name from the longest stem */
    }
    unsigned n = 0;
    for (unsigned f = 0; f < family_count; ++f) {
        family_start[f] = (uint8_t)n;
        unsigned r = rep[f], i = 0;
        for (; i < stem[r]; ++i) family_names[f][i] = names[r][i];
        family_names[f][i] = 0;
        unsigned first = n;
        for (unsigned g = 0; g < WAVE_GROUPS; ++g) {
            if (family_of[g] != f) continue;
            unsigned k = n++;                     /* insertion by brightness */
            while (k > first && sort_key[order[k - 1]] > sort_key[g]) { order[k] = order[k - 1]; --k; }
            order[k] = (uint8_t)g;
        }
    }
    family_start[family_count] = (uint8_t)n;
    for (unsigned k = 0; k < n; ++k) rank[order[k]] = (uint8_t)k;
}

static void measure_brightness(void)
{
    for (unsigned g = 0; g < WAVE_GROUPS; ++g) {
        const int16_t *t = tables[g][0];
        float weighted = 0.0f, total = 0.0f, best = -1.0f;
        unsigned peak = 2;
        for (unsigned k = 1; k <= WAVE_HARMONICS; ++k) {
            float a = 0.0f, b = 0.0f;
            for (unsigned n = 0; n < WAVE_LEN; ++n) {
                unsigned idx = (k * n) & (WAVE_LEN - 1u);
                a += t[n] * cos_table[idx];
                b += t[n] * cos_table[(idx + WAVE_LEN * 3u / 4u) & (WAVE_LEN - 1u)];
            }
            float m2 = a * a + b * b, m = m2 > 0.0f ? m2 : 0.0f;
            /* magnitude via a few Newton steps (no libm) */
            float r = m > 1.0f ? m : 1.0f;
            for (int i = 0; i < 12; ++i) r = 0.5f * (r + m / r);
            weighted += (float)k * r;
            total += r;
            if (k >= 2 && r > best) { best = r; peak = k; }
        }
        centroid[g] = total > 0.0f ? weighted / total : 1.0f;
        /* Order within a family by the strongest partial above the
           fundamental (the audible resonance; centroid alone left those
           peaks out of order), then by centroid (< 64, so it
           only breaks ties). */
        sort_key[g] = (float)peak + centroid[g] / 100.0f;
    }
}

const char *waves_name(unsigned group) { return group < WAVE_GROUPS ? names[group] : "?"; }
unsigned waves_family_count(void) { return family_count; }
unsigned waves_family_of(unsigned group) { return group < WAVE_GROUPS ? family_of[group] : 0; }
const char *waves_family_name(unsigned f) { return f < family_count ? family_names[f] : "?"; }
unsigned waves_family_size(unsigned f) { return f < family_count ? family_start[f + 1] - family_start[f] : 0; }
unsigned waves_member_index(unsigned group) { return group < WAVE_GROUPS ? rank[group] - family_start[family_of[group]] : 0; }
float waves_brightness(unsigned group) { return group < WAVE_GROUPS ? centroid[group] : 1.0f; }

unsigned waves_family_member(unsigned f, unsigned index)
{
    if (f >= family_count) return 0;
    unsigned size = waves_family_size(f);
    return order[family_start[f] + (index < size ? index : size - 1u)];
}

unsigned waves_step_family(unsigned group, int delta)
{
    int f = (int)waves_family_of(group) + delta;
    if (f < 0) f = 0;
    if (f >= (int)family_count) f = (int)family_count - 1;
    return waves_family_member((unsigned)f, 0);
}

unsigned waves_step(unsigned group, int delta)
{
    int k = (group < WAVE_GROUPS ? (int)rank[group] : 0) + delta;
    if (k < 0) k = 0;
    if (k >= WAVE_GROUPS) k = WAVE_GROUPS - 1;
    return order[k];
}

const int16_t *waves_table(unsigned group, unsigned variant)
{
    if (group >= WAVE_GROUPS || variant >= WAVE_VARIANTS) group = variant = 0;
    return tables[group][variant];
}

float waves_gain(unsigned group, unsigned variant)
{
    if (group >= WAVE_GROUPS || variant >= WAVE_VARIANTS) group = variant = 0;
    return gains[group][variant];
}

void waves_bandlimit(unsigned group, unsigned variant, unsigned max_harmonic, float *out)
{
    const int16_t *t = waves_table(group, variant);
    float gain = waves_gain(group, variant) / 32767.0f;
    if (max_harmonic > WAVE_HARMONICS) max_harmonic = WAVE_HARMONICS;
    float re[WAVE_HARMONICS + 1], im[WAVE_HARMONICS + 1];
    for (unsigned k = 1; k <= max_harmonic; ++k) {
        float a = 0.0f, b = 0.0f;
        for (unsigned n = 0; n < WAVE_LEN; ++n) {
            unsigned idx = (k * n) & (WAVE_LEN - 1u);
            a += t[n] * cos_table[idx];
            b += t[n] * cos_table[(idx + WAVE_LEN * 3u / 4u) & (WAVE_LEN - 1u)]; /* sin */
        }
        float w = (k == WAVE_HARMONICS) ? 1.0f : 2.0f;   /* Nyquist bin counted once */
        re[k] = a * w / WAVE_LEN;
        im[k] = b * w / WAVE_LEN;
    }
    for (unsigned n = 0; n < WAVE_LEN; ++n) {
        float s = 0.0f;
        for (unsigned k = 1; k <= max_harmonic; ++k) {
            unsigned idx = (k * n) & (WAVE_LEN - 1u);
            s += re[k] * cos_table[idx] + im[k] * cos_table[(idx + WAVE_LEN * 3u / 4u) & (WAVE_LEN - 1u)];
        }
        out[n] = s * gain;
    }
    out[WAVE_LEN] = out[0];
}

unsigned waves_harmonic_limit(float freq_hz, float sample_rate, float ceiling)
{
    if (freq_hz <= 0.0f) return WAVE_HARMONICS;
    float h = ceiling * sample_rate / freq_hz;
    if (h >= (float)WAVE_HARMONICS) return WAVE_HARMONICS;
    return h < 1.0f ? 1u : (unsigned)h;
}
