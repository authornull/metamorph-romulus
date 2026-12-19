#include "midi_map.h"
#include "eeprom.h"

#define SLOT0 0x1200u
#define SLOT1 0x1240u
#define MAGIC 0x314d4d56u                  /* 'VMM1' */
#define RECORD (12u + 2u * MIDI_MAP_SIZE)  /* magic, seq, crc, entries */

typedef struct { uint8_t cc, param; } entry;   /* cc 0xff = unused */
static entry map[MIDI_MAP_SIZE];
static uint32_t seq;
static int learning = -1;

static const entry defaults[] = {{1, P_TIMBRE}, {74, P_COLOR}, {16, P_VEC_X}, {17, P_VEC_Y}, {7, P_LEVEL}};

static uint32_t crc(const uint8_t *p, unsigned n)
{
    uint32_t c = 0xffffffffu;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u))); }
    return ~c;
}
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint32_t get32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static int read_slot(unsigned addr, entry *out, uint32_t *s)
{
    uint8_t r[RECORD];
    if (eeprom_read((uint16_t)addr, r, RECORD) || get32(r) != MAGIC || crc(r + 12, RECORD - 12) != get32(r + 8)) return 0;
    *s = get32(r + 4);
    for (unsigned i = 0; i < MIDI_MAP_SIZE; ++i) { out[i].cc = r[12 + 2 * i]; out[i].param = r[13 + 2 * i]; }
    return 1;
}

static void save(void)
{
    uint8_t r[RECORD];
    ++seq;
    put32(r, MAGIC); put32(r + 4, seq);
    for (unsigned i = 0; i < MIDI_MAP_SIZE; ++i) { r[12 + 2 * i] = map[i].cc; r[13 + 2 * i] = map[i].param; }
    put32(r + 8, crc(r + 12, RECORD - 12));
    eeprom_write((uint16_t)(seq & 1u ? SLOT1 : SLOT0), r, RECORD);   /* the other copy stays valid */
}

void midi_map_load(void)
{
    entry a[MIDI_MAP_SIZE], b[MIDI_MAP_SIZE];
    uint32_t sa = 0, sb = 0;
    int ok_a = read_slot(SLOT0, a, &sa), ok_b = read_slot(SLOT1, b, &sb);
    if (ok_a || ok_b) {
        const entry *src = ok_a && (!ok_b || (int32_t)(sa - sb) > 0) ? a : b;
        seq = src == a ? sa : sb;
        for (unsigned i = 0; i < MIDI_MAP_SIZE; ++i) map[i] = src[i];
        return;
    }
    for (unsigned i = 0; i < MIDI_MAP_SIZE; ++i) map[i].cc = 0xff;
    for (unsigned i = 0; i < sizeof defaults / sizeof defaults[0]; ++i) map[i] = defaults[i];
    seq = 0;
}

void midi_map_learn(int id) { learning = id >= 0 && id < P_COUNT ? id : -1; }
int midi_map_learning(void) { return learning; }

int midi_map_cc_of(int id)
{
    for (unsigned i = 0; i < MIDI_MAP_SIZE; ++i) if (map[i].cc != 0xff && map[i].param == id) return map[i].cc;
    return -1;
}

void midi_map_forget(int id)
{
    int changed = 0;
    for (unsigned i = 0; i < MIDI_MAP_SIZE; ++i)
        if (map[i].cc != 0xff && map[i].param == id) { map[i].cc = 0xff; changed = 1; }
    if (changed) save();
}

int midi_map_cc(unsigned cc, int *param_out)
{
    if (learning >= 0) {
        int id = learning;
        learning = -1;
        for (unsigned i = 0; i < MIDI_MAP_SIZE; ++i)               /* one CC -> one parameter */
            if (map[i].cc == cc || (map[i].cc != 0xff && map[i].param == id)) map[i].cc = 0xff;
        for (unsigned i = 0; i < MIDI_MAP_SIZE; ++i)
            if (map[i].cc == 0xff) { map[i].cc = (uint8_t)cc; map[i].param = (uint8_t)id; break; }
        save();
        *param_out = id;
        return id;
    }
    *param_out = -1;
    for (unsigned i = 0; i < MIDI_MAP_SIZE; ++i)
        if (map[i].cc == cc) { *param_out = map[i].param; break; }
    return -1;
}

int midi_map_entry(unsigned n, unsigned *cc, int *param)
{
    for (unsigned i = 0; i < MIDI_MAP_SIZE; ++i) {
        if (map[i].cc == 0xff) continue;
        if (n-- == 0) { *cc = map[i].cc; *param = map[i].param; return 1; }
    }
    return 0;
}
