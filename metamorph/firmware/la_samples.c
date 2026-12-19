#include "la_samples.h"
#include "qspi.h"
#include "mathx.h"
#include "victor_dev.h"

#define AREA 0x1b1000u
#define AREA_END 0x1c0000u
#define MAX_SAMPLES 16
#define MAX_TOTAL 40960u

static int16_t pcm[MAX_TOTAL] VICTOR_DMA;        /* SRAM1: read sequentially, no cache needed */
static la_sample table[MAX_SAMPLES];
static int count;

static uint32_t crc32_area(const volatile uint8_t *p, uint32_t n)
{
    uint32_t c = 0xffffffffu;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static uint32_t rd32(const volatile uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* 12-bit code: bit 11 sign, bits 0-10 = LA32 log magnitude >> 4. The LA32
   unlogs (32787 - L) * 2 with 4096 per octave (Munt, LA32WaveGenerator), so
   the stored magnitude L has 2048 steps per octave: |x| = 2^((L - 32787) / 2048). */
static int16_t decode(uint32_t code)
{
    float mag = exp2f_fast((float)((int)((code & 0x7ffu) << 4) + 8 - 32787) * (1.0f / 2048.0f));
    float v = mag * 32767.0f;
    return (int16_t)(code & 0x800u ? -v : v);
}

int la_samples_load(void)
{
    count = 0;
    const volatile uint8_t *a = (const volatile uint8_t *)(QSPI_MAPPED + AREA);
    uint32_t len = rd32(a + 8);
    if (rd32(a) != 0x57464d56u || rd32(a + 4) != 2u || rd32(a + 20) != AREA ||
        len < 16u || len > AREA_END - AREA - 32u) return 0;
    const volatile uint8_t *pl = a + 32;
    if (crc32_area(pl, len) != rd32(a + 12) || rd32(pl) != 0x3153414cu) return 0;   /* 'LAS1' */
    uint32_t n = rd32(pl + 4), used = 0;
    if (n > MAX_SAMPLES) n = MAX_SAMPLES;
    for (uint32_t i = 0; i < n; ++i) {
        const volatile uint8_t *e = pl + 16 + 32 * i;
        uint32_t off = rd32(e + 12), samples = rd32(e + 16), loop = rd32(e + 20), rootbits = rd32(e + 24);
        if (off + (samples * 3u + 1u) / 2u > len || used + samples > MAX_TOTAL || samples < 2u) break;
        la_sample *s = &table[i];
        for (int k = 0; k < 12; ++k) s->name[k] = (char)e[k];
        s->name[12] = 0;
        float root;
        __builtin_memcpy(&root, &rootbits, 4);
        s->root_hz = root > 1.0f ? root : 261.6f;
        s->loop = (uint8_t)(loop != 0);
        s->length = samples;
        s->data = pcm + used;
        const volatile uint8_t *d = pl + off;
        for (uint32_t k = 0; k < samples; k += 2) {
            uint32_t b0 = d[0], b1 = d[1], b2 = d[2];
            d += 3;
            pcm[used + k] = decode(b0 | (b1 & 0x0fu) << 8);
            if (k + 1 < samples) pcm[used + k + 1] = decode(b1 >> 4 | b2 << 4);
        }
        used += samples;
        count = (int)i + 1;
        if ((i & 3u) == 3u) victor_watchdog_kick();
    }
    return count;
}

int la_samples_count(void) { return count; }
const la_sample *la_sample_get(int index) { return index >= 0 && index < count ? &table[index] : 0; }
