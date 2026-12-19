#include "rombank.h"
#include "qspi.h"
#include "victor_dev.h"

#define BANK 0x040000u
#define MAGIC 0x31424d52u          /* 'RMB1' */
#define HEADER 48u
#define MAX_ZONES 1024u
#define SEG_A_END 0x180000u
#define SEG_B 0x1b1000u
#define SEG_B_END 0x1bf000u

typedef struct {
    char name[ROM_NAME_LEN + 1];
    uint16_t first, count;
} bank_program;

static bank_program programs[ROM_PROGRAMS];
static rom_zone zones[MAX_ZONES] VICTOR_SRAM2;      /* 48 KiB: out of the main RAM (stack room) */
static unsigned zone_count;
static rombank_state state;

#define N(i) programs[i].name
const char *const rombank_names[ROM_PROGRAMS] = {
    N(0), N(1), N(2), N(3), N(4), N(5), N(6), N(7), N(8), N(9), N(10), N(11), N(12), N(13), N(14), N(15),
    N(16), N(17), N(18), N(19), N(20), N(21), N(22), N(23), N(24), N(25), N(26), N(27), N(28), N(29), N(30), N(31),
    N(32), N(33), N(34), N(35), N(36), N(37), N(38), N(39), N(40), N(41), N(42), N(43), N(44), N(45), N(46), N(47),
    N(48), N(49), N(50), N(51), N(52), N(53), N(54), N(55), N(56), N(57), N(58), N(59), N(60), N(61), N(62), N(63),
    N(64), N(65), N(66), N(67), N(68), N(69), N(70), N(71), N(72), N(73), N(74), N(75), N(76), N(77), N(78), N(79),
    N(80), N(81), N(82), N(83), N(84), N(85), N(86), N(87), N(88), N(89), N(90), N(91), N(92), N(93), N(94), N(95),
    N(96), N(97), N(98), N(99), N(100), N(101), N(102), N(103), N(104), N(105), N(106), N(107), N(108), N(109), N(110), N(111),
    N(112), N(113), N(114), N(115), N(116), N(117), N(118), N(119), N(120), N(121), N(122), N(123), N(124), N(125), N(126), N(127),
};
#undef N

#ifndef ROMBANK_READ_BYTE
#define ROMBANK_READ_BYTE(offset) (*(const volatile uint8_t *)(QSPI_MAPPED + (offset)))
#endif

static uint32_t rd32(uint32_t a)
{
    return (uint32_t)ROMBANK_READ_BYTE(a) | (uint32_t)ROMBANK_READ_BYTE(a + 1u) << 8 |
           (uint32_t)ROMBANK_READ_BYTE(a + 2u) << 16 | (uint32_t)ROMBANK_READ_BYTE(a + 3u) << 24;
}

static uint32_t crc_update(uint32_t c, uint32_t from, uint32_t to)
{
    for (uint32_t a = from; a < to; ++a) {
        c ^= ROMBANK_READ_BYTE(a);
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
        if (!(a & 0xffffu)) victor_watchdog_kick();
    }
    return c;
}

static void clear(void)
{
    zone_count = 0;
    for (int p = 0; p < ROM_PROGRAMS; ++p) {
        programs[p].name[0] = programs[p].name[1] = programs[p].name[2] = '-';
        programs[p].name[3] = 0;
        programs[p].first = programs[p].count = 0;
    }
}

rombank_state rombank_load(int verify_data)
{
    clear();
    state = ROMBANK_MISSING;
    uint32_t h[12];
    for (unsigned i = 0; i < 12; ++i) h[i] = rd32(BANK + 4u * i);
    if (h[0] != MAGIC || h[1] != 1u || h[2] != ROM_PROGRAMS || h[3] > MAX_ZONES ||
        h[4] != ROM_PROGRAMS * 32u + h[3] * sizeof(rom_zone) || crc_update(0xffffffffu, BANK, BANK + 44u) != ~h[11])
        return state;
    uint32_t table = BANK + HEADER;
    if (~crc_update(0xffffffffu, table, table + h[4]) != h[5]) return state;
    /* Data segments must lie inside the bank's areas. */
    if (h[6] != table + h[4] || h[7] < h[6] || h[7] > SEG_A_END || h[8] != SEG_B || h[9] < h[8] || h[9] > SEG_B_END)
        return state;
    for (unsigned p = 0; p < ROM_PROGRAMS; ++p) {
        uint32_t e = table + 32u * p;
        for (unsigned k = 0; k < ROM_NAME_LEN; ++k) {
            char c = (char)ROMBANK_READ_BYTE(e + k);
            programs[p].name[k] = c >= 0x20 && c < 0x7f ? c : 0;
        }
        programs[p].name[ROM_NAME_LEN] = 0;
        uint32_t fc = rd32(e + 20u);
        programs[p].first = (uint16_t)fc;
        programs[p].count = (uint16_t)(fc >> 16);
        if (programs[p].first + programs[p].count > h[3]) programs[p].count = 0;
        if (!programs[p].name[0]) { programs[p].name[0] = '?'; programs[p].name[1] = 0; }
    }
    uint32_t zt = table + 32u * ROM_PROGRAMS;
    uint8_t *dst = (uint8_t *)zones;
    for (uint32_t i = 0; i < h[3] * sizeof(rom_zone); ++i) dst[i] = ROMBANK_READ_BYTE(zt + i);
    zone_count = h[3];
    /* Reject zones whose samples leave the data segments. */
    for (unsigned z = 0; z < zone_count; ++z) {
        rom_zone *r = &zones[z];
        uint32_t end = r->addr + 2u * r->length;
        int in_a = r->addr >= h[6] && end <= h[7], in_b = r->addr >= h[8] && end <= h[9];
        if (!(in_a || in_b) || r->length < 2u || (r->addr & 1u) || r->loop_end > r->length || r->loop_start >= r->loop_end ||
            r->key_lo > r->key_hi || r->rate < 1000u || r->rate > 192000u)
            r->length = 0;                                /* never matches */
    }
    state = ROMBANK_OK;
    if (verify_data) {
        uint32_t c = crc_update(0xffffffffu, h[6], h[7]);
        c = crc_update(c, h[8], h[9]);
        if (~c != h[10]) state = ROMBANK_DATA_CRC;
    }
    return state;
}

rombank_state rombank_state_now(void) { return state; }

int rombank_find(int program, int key, int velocity, const rom_zone **out, int max)
{
    if (program < 0 || program >= ROM_PROGRAMS || max < 1) return 0;
    const bank_program *p = &programs[program];
    const rom_zone *best = 0;
    int best_d = 1000, n = 0;
    for (unsigned i = 0; i < p->count; ++i) {
        const rom_zone *z = &zones[p->first + i];
        if (!z->length) continue;
        int d = key < z->key_lo ? z->key_lo - key : (key > z->key_hi ? key - z->key_hi : 0);
        /* Velocity mismatches rank after every key-range match. */
        if (velocity < z->vel_lo || velocity > z->vel_hi) d += 200;
        if (!d && n < max) out[n++] = z;
        if (d < best_d) { best_d = d; best = z; }
    }
    if (!n && best) out[n++] = best;
    return n;
}
