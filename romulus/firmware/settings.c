#include "settings.h"
#include "eeprom.h"
#include <stdint.h>

#define SLOT0 0x1300u
#define SLOT1 0x1340u
#define MAGIC1 0x31534d56u                 /* 'VMS1': 16 bytes (0.3.0-0.3.4) */
#define MAGIC2 0x32534d56u                 /* 'VMS2': 24 bytes */
#define MAGIC3 0x33534d56u                 /* 'VMS3': 32 bytes (master volume) */
#define RECORD1 16u
#define RECORD2 24u
#define RECORD 32u
/* Record: magic, seq, crc (of the bytes after it), then channel, clock out,
   output mode, brightness, screen saver, last slot, last page, value popup
   (stored inverted: 0 = on), page slide (likewise), brightness % + 1 (0 = not
   stored yet: taken from the older 4-step byte), screen saver step + 1 (0 = not
   stored yet: the older on/off byte, on = 10 min), level env mode (0 AUTO,
   1 ALWAYS, 2 IGNORE), master volume % + 1 (0 = not stored: 100), GATE IN
   mode (0 GATE, 1 TRIGGER). */

static uint8_t channel, clock_out, output_mode, brightness = 31, saver = 69, last_slot, last_page, no_popup, no_slide, gate_env, master = 100, gate_mode;
static uint32_t seq;
static unsigned pending_ms;                /* > 0: save when it runs out */

static uint32_t crc(const uint8_t *p, unsigned n)
{
    uint32_t c = 0xffffffffu;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u))); }
    return ~c;
}
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint32_t get32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* Reads either layout; the older one leaves the newer fields at defaults. */
static int read_slot(unsigned addr, uint8_t r[RECORD], uint32_t *s)
{
    for (unsigned i = 0; i < RECORD; ++i) r[i] = 0;
    if (eeprom_read((uint16_t)addr, r, RECORD)) return 0;
    unsigned len = get32(r) == MAGIC3 ? RECORD : get32(r) == MAGIC2 ? RECORD2 : get32(r) == MAGIC1 ? RECORD1 : 0;
    if (!len || crc(r + 12, len - 12) != get32(r + 8)) return 0;
    for (unsigned i = len; i < RECORD; ++i) r[i] = 0;      /* newer fields: not stored */
    if (len == RECORD1) { r[15] = 2; r[16] = 1; r[17] = 0; r[18] = 0; }
    *s = get32(r + 4);
    return 1;
}

void settings_load(void)
{
    uint8_t a[RECORD], b[RECORD];
    uint32_t sa = 0, sb = 0;
    int ok_a = read_slot(SLOT0, a, &sa), ok_b = read_slot(SLOT1, b, &sb);
    channel = 0; clock_out = 0; output_mode = OUTPUT_MODE_MAIN;
    brightness = 31; saver = 69; last_slot = 0; last_page = 0; no_popup = 0; no_slide = 0; gate_env = 0; gate_mode = 0;
    seq = 0;
    if (!ok_a && !ok_b) return;
    const uint8_t *r = ok_a && (!ok_b || (int32_t)(sa - sb) > 0) ? a : b;
    seq = r == a ? sa : sb;
    channel = r[12] <= 16u ? r[12] : 0u;
    clock_out = r[13] ? 1u : 0u;
    output_mode = r[14] < OUTPUT_MODE_COUNT ? r[14] : OUTPUT_MODE_MAIN;
    static const uint8_t old_pct[4] = {8, 19, 31, 62};                      /* the old 4 steps */
    brightness = r[21] >= 1u && r[21] <= 101u ? (uint8_t)(r[21] - 1u) : old_pct[r[15] <= 3u ? r[15] : 2u];
    saver = r[22] >= 1u && r[22] <= SAVER_STEPS ? (uint8_t)(r[22] - 1u) : (r[16] ? 69u : 0u);   /* on = 10 min */
    last_slot = r[17] < 64u ? r[17] : 0u;
    last_page = r[18] < 32u ? r[18] : 0u;
    no_popup = r[19] ? 1u : 0u;
    gate_env = r[23] < LEVEL_ENV_MODES ? r[23] : LEVEL_ENV_AUTO;
    no_slide = r[20] ? 1u : 0u;
    master = r[24] >= 1u && r[24] <= 101u ? (uint8_t)(r[24] - 1u) : 100u;
    gate_mode = r[25] < GATE_MODES ? r[25] : GATE_MODE_GATE;
}

static void save(void)
{
    uint8_t r[RECORD] = {0};
    ++seq;
    put32(r, MAGIC3);
    put32(r + 4, seq);
    r[12] = channel; r[13] = clock_out; r[14] = output_mode;
    r[15] = brightness; r[16] = saver != 0; r[17] = last_slot; r[18] = last_page; r[19] = no_popup; r[20] = no_slide; r[21] = (uint8_t)(brightness + 1u); r[22] = (uint8_t)(saver + 1u); r[23] = gate_env; r[24] = (uint8_t)(master + 1u); r[25] = gate_mode;
    put32(r + 8, crc(r + 12, RECORD - 12));
    eeprom_write((uint16_t)(seq & 1u ? SLOT1 : SLOT0), r, RECORD);   /* the other copy stays valid */
}

void settings_service(unsigned elapsed_ms)
{
    if (!pending_ms) return;
    if (pending_ms <= elapsed_ms) { pending_ms = 0; save(); }
    else pending_ms -= elapsed_ms;
}

static void changed(void) { pending_ms = 2000u; }

static void set_u8(uint8_t *field, int v)
{
    if ((uint8_t)v != *field) { *field = (uint8_t)v; changed(); }
}

int settings_midi_channel(void) { return channel; }
void settings_set_midi_channel(int c) { set_u8(&channel, c < 0 ? 0 : (c > 16 ? 16 : c)); }

int settings_clock_out(void) { return clock_out; }
void settings_set_clock_out(int on) { set_u8(&clock_out, on != 0); }

int settings_output_mode(void) { return output_mode; }
void settings_set_output_mode(int m) { set_u8(&output_mode, m < 0 ? 0 : (m >= OUTPUT_MODE_COUNT ? OUTPUT_MODE_COUNT - 1 : m)); }

int settings_brightness(void) { return brightness; }
void settings_set_brightness(int b) { set_u8(&brightness, b < 0 ? 0 : (b > 100 ? 100 : b)); }

int settings_saver(void) { return saver; }
void settings_set_saver(int s) { set_u8(&saver, s < 0 ? 0 : (s >= SAVER_STEPS ? SAVER_STEPS - 1 : s)); }
int settings_gate_mode(void) { return gate_mode; }
void settings_set_gate_mode(int m) { set_u8(&gate_mode, m < 0 ? 0 : (m >= GATE_MODES ? GATE_MODES - 1 : m)); }
int settings_level_env(void) { return gate_env; }
void settings_set_level_env(int m) { set_u8(&gate_env, m < 0 ? 0 : (m >= LEVEL_ENV_MODES ? LEVEL_ENV_MODES - 1 : m)); }

unsigned settings_saver_seconds(void) { return saver == 0 ? 0u : saver < 60u ? saver : (saver - 59u) * 60u; }

int settings_last_slot(void) { return last_slot; }
void settings_set_last_slot(int s) { if (s >= 0 && s < 64) set_u8(&last_slot, s); }

int settings_last_page(void) { return last_page; }
void settings_set_last_page(int p) { if (p >= 0 && p < 32) set_u8(&last_page, p); }

int settings_popup(void) { return !no_popup; }
void settings_set_popup(int on) { set_u8(&no_popup, on == 0); }

int settings_slide(void) { return !no_slide; }
int settings_master(void) { return master; }
void settings_set_master(int pct) { set_u8(&master, pct < 0 ? 0 : (pct > 100 ? 100 : pct)); }
void settings_set_slide(int on) { set_u8(&no_slide, on == 0); }
