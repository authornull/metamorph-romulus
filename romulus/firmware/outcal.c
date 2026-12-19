#include "outcal.h"
#include "eeprom.h"
#include <stdint.h>

#define SLOT0 0x1180u
#define SLOT1 0x11c0u
#define MAGIC 0x314f5856u          /* 'VXO1' */
#define RECORD 28u                 /* magic, seq, 4 floats, crc */

static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void put32(uint8_t *p, uint32_t v) { for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8 * i)); }
static uint32_t crc(const uint8_t *p, unsigned n)
{
    uint32_t c = 0xffffffffu;
    while (n--) { c ^= *p++; for (unsigned i = 0; i < 8; ++i) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u))); }
    return ~c;
}
static float as_float(uint32_t u) { float f; __builtin_memcpy(&f, &u, 4); return f; }
static uint32_t as_u32(float f) { uint32_t u; __builtin_memcpy(&u, &f, 4); return u; }

void outcal_default(out_calibration *c)
{
    for (int ch = 0; ch < 2; ++ch) { c->per_volt[ch] = 409.5f; c->zero[ch] = 2047.5f; }
}

static int sane(const out_calibration *c)
{
    for (int ch = 0; ch < 2; ++ch) {
        float g = c->per_volt[ch] < 0.0f ? -c->per_volt[ch] : c->per_volt[ch];
        if (!(g > 100.0f && g < 4000.0f) || !(c->zero[ch] > -40000.0f && c->zero[ch] < 44000.0f)) return 0;
    }
    return 1;
}

static int read_slot(unsigned addr, out_calibration *c, uint32_t *seq)
{
    uint8_t r[RECORD];
    if (eeprom_read((uint16_t)addr, r, RECORD) || get32(r) != MAGIC || get32(r + 24) != crc(r, 24)) return 0;
    *seq = get32(r + 4);
    for (int ch = 0; ch < 2; ++ch) { c->per_volt[ch] = as_float(get32(r + 8 + 8 * ch)); c->zero[ch] = as_float(get32(r + 12 + 8 * ch)); }
    return sane(c);
}

int outcal_load(out_calibration *c)
{
    out_calibration a, b;
    uint32_t sa = 0, sb = 0;
    int ok_a = read_slot(SLOT0, &a, &sa), ok_b = read_slot(SLOT1, &b, &sb);
    if (!ok_a && !ok_b) { outcal_default(c); return 0; }
    *c = ok_a && (!ok_b || (int32_t)(sa - sb) > 0) ? a : b;
    return 1;
}

int outcal_save(const out_calibration *c)
{
    if (!sane(c)) return 1;
    out_calibration a, b;
    uint32_t sa = 0, sb = 0;
    int ok_a = read_slot(SLOT0, &a, &sa), ok_b = read_slot(SLOT1, &b, &sb);
    int newest_a = ok_a && (!ok_b || (int32_t)(sa - sb) > 0);
    uint32_t seq = (newest_a ? sa : (ok_b ? sb : 0u)) + 1u;
    unsigned addr = newest_a ? SLOT1 : SLOT0;                 /* overwrite the older copy */
    uint8_t r[RECORD], check[RECORD];
    put32(r, MAGIC);
    put32(r + 4, seq);
    for (int ch = 0; ch < 2; ++ch) { put32(r + 8 + 8 * ch, as_u32(c->per_volt[ch])); put32(r + 12 + 8 * ch, as_u32(c->zero[ch])); }
    put32(r + 24, crc(r, 24));
    if (eeprom_write((uint16_t)addr, r, RECORD) || eeprom_read((uint16_t)addr, check, RECORD)) return 2;
    for (unsigned i = 0; i < RECORD; ++i) if (check[i] != r[i]) return 3;
    return 0;
}

int outcal_solve(out_calibration *c, int channel, float a, float va, float b, float vb)
{
    float dv = vb - va;
    if (dv < 0.5f && dv > -0.5f) return 0;                    /* not looped back, or no swing */
    float g = (b - a) / dv;
    c->per_volt[channel] = g;
    c->zero[channel] = a - g * va;
    return 1;
}
