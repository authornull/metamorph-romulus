/* USB MIDI remote control: the editor/librarian protocol (PROTOCOL.md),
 * MIDI notes (gate + pitch) and a default CC map. Main loop only. */
#include "remote.h"
#include "engine.h"
#include "patch.h"
#include "usb_midi.h"
#include "ui/app.h"
#include "synth/model.h"
#include "mathx.h"
#include "victor_dev.h"
#include "qspi.h"
#include "version.h"
#include "midi_map.h"
#include "settings.h"
#ifndef VICTOR_WEB
#include "fwupdate.h"
#include "eeprom.h"
#endif

#define PROTO_VERSION 1
#define HDR 4                           /* F0 7D 56 4D */
#define BLOB_MAX 4096
static uint8_t in[5120], out[5120], blob[BLOB_MAX], raw[BLOB_MAX];
static unsigned on;                     /* bytes in 'out' */

/* ---- encoding ---- */

static void begin(uint8_t cmd)
{
    out[0] = 0xf0; out[1] = 0x7d; out[2] = 0x56; out[3] = 0x4d; out[4] = cmd;
    on = 5;
}

static void put7(unsigned v) { if (on < sizeof out - 2) out[on++] = (uint8_t)(v & 0x7fu); }
static void put14(unsigned v) { put7(v); put7(v >> 7); }
static void put21(unsigned v) { put7(v); put7(v >> 7); put7(v >> 14); }
static void put35(int32_t v) { uint32_t u = (uint32_t)v; put21(u); put14(u >> 21); }   /* any 32-bit value */
static void put_str(const char *s) { while (*s) put7((unsigned char)*s++); put7(0); }

/* 8-bit data as 7-bit: groups of up to 7 bytes, preceded by their MSBs. */
static void put_packed(const uint8_t *d, unsigned n)
{
    for (unsigned i = 0; i < n; i += 7) {
        unsigned k = n - i < 7u ? n - i : 7u, msb = 0;
        for (unsigned j = 0; j < k; ++j) msb |= (unsigned)(d[i + j] >> 7) << j;
        put7(msb);
        for (unsigned j = 0; j < k; ++j) put7(d[i + j]);
    }
}

static unsigned unpack(const uint8_t *s, unsigned n, uint8_t *d, unsigned max)
{
    unsigned o = 0;
    for (unsigned i = 0; i < n && o < max; i += 8) {
        unsigned msb = s[i];
        for (unsigned j = 1; j < 8 && i + j < n && o < max; ++j)
            d[o++] = (uint8_t)(s[i + j] | ((msb >> (j - 1)) & 1u) << 7);
    }
    return o;
}

static void finish(void)
{
    out[on++] = 0xf7;
    usb_midi_send_sysex(out, on);
}

static void ack(uint8_t cmd, unsigned code)      /* 0 = ok */
{
    begin(0x7e);
    put7(cmd);
    put7(code);
    finish();
}

/* ---- commands ---- */

static void send_param_desc(unsigned id)
{
    const param_desc *d = param_get((param_id)id);
    begin(0x41);
    put14(id);
    if (!d) { put7(0); finish(); return; }
    put7(1);
    put7(d->unit); put7(d->curve); put7(d->modulatable);
    put35((int32_t)(d->min * 1000.0f)); put35((int32_t)(d->max * 1000.0f)); put35((int32_t)(d->def * 1000.0f));
    put_str(d->name);
    unsigned labels = d->unit == UNIT_ENUM && d->labels ? (unsigned)(d->max - d->min + 1.0f) : 0u;
    put7(labels);
    for (unsigned i = 0; i < labels; ++i) put_str(d->labels[i]);
    finish();
}

static void model_info(unsigned m)
{
    if (m >= MODEL_COUNT) { ack(0x02, 2); return; }
    begin(0x42);
    put7(m);
    put_str(models[m]->name);
    put_str(model_param_name((int)m, P_TIMBRE));
    put_str(model_param_name((int)m, P_COLOR));
    put_str(model_param_name((int)m, P_VEC_X));
    put_str(model_param_name((int)m, P_VEC_Y));
    for (unsigned w = 0; w < 4; ++w)
        put_str(model_uses_param((int)m, (param_id)(P_WAVE_A + w)) ? model_param_name((int)m, (param_id)(P_WAVE_A + w)) : "");
    put_str(model_group_name(model_group((int)m)));
    put7((unsigned)model_position((int)m));
    /* Named choices (GM programs). The count is one 7-bit byte, so the
       editor gets programs 1-127; the panel and MIDI reach all 128. */
    int choices = models[m]->choice_count < 127 ? models[m]->choice_count : 127;
    put7((unsigned)choices);
    for (int c = 0; c < choices; ++c) put_str(models[m]->choice_names[c]);
    finish();
}

static void send_patch(uint8_t cmd, int slot, const patch *p, int valid)
{
    unsigned n = valid ? patch_encode(p, 0, blob, sizeof blob) : 0u;
    begin(cmd);
    put7((unsigned)slot);
    put7((unsigned)valid);
    put7((unsigned)ui_remote_dirty());
    put_packed(blob, n);
    finish();
}

static void status(void)
{
    static engine_status st;
    engine_get_status(&st);
    begin(0x54);
    put7(SRC_COUNT);
    for (unsigned s = 0; s < SRC_COUNT; ++s) put14((unsigned)(clampf(st.source[s], -1.0f, 1.0f) * 8191.0f + 8192.0f));
    put7(st.gate);
    for (int g = 0; g < 4; ++g) put14((unsigned)(clampf(st.lfo_phase[g], 0.0f, 1.0f) * 16383.0f));
    for (int g = 0; g < 4; ++g) put7(st.env_stage[g]);
    put21((unsigned)(st.freq_hz * 10.0f));
    put14(st.peak_permille);
    /* Appended (Romulus): load now, the largest block load and the overruns
       since the last STATUS, sample chunk reads and their microseconds. */
    {
        extern volatile uint32_t rom_fills, rom_fill_cycles;
        static uint32_t fills_seen, cycles_seen;
        uint32_t mx, ov, f = rom_fills, c = rom_fill_cycles;
        engine_diag_take(&mx, &ov);
        put14(st.load_permille);
        put14(mx < 16383u ? mx : 16383u);
        put14(ov < 16383u ? ov : 16383u);
        put21((f - fills_seen) & 0x1fffffu);
        put35((int32_t)((c - cycles_seen) / 400u));
        fills_seen = f;
        cycles_seen = c;
    }
    finish();
}

static void scope(void)
{
    float w[64];
    engine_preview_wave(w, 64);
    begin(0x55);
    for (int i = 0; i < 64; ++i) put7((unsigned)(clampf(w[i], -1.0f, 1.0f) * 63.0f + 64.0f));
    finish();
}

static void list_patches(void)
{
    begin(0x60);
    put7(PATCH_SLOTS);
    for (int s = 0; s < PATCH_SLOTS; ++s) {
        int valid;
        const char *name = ui_remote_slot_name(s, &valid);
        put7((unsigned)valid);
        put_str(valid ? name : "");
    }
    put7((unsigned)ui_remote_slot());
    finish();
}

static void handle(const uint8_t *m, unsigned n)
{
    if (n < HDR + 2 || m[1] != 0x7d || m[2] != 0x56 || m[3] != 0x4d) return;   /* not ours */
    uint8_t cmd = m[4];
    const uint8_t *a = m + 5;
    unsigned len = n - 6;                                /* payload without F7 */
#ifndef VICTOR_WEB
    if (fwupdate_active() && cmd != 0x31 && cmd != 0x32 && cmd != 0x33 && cmd != 0x34 && cmd != 0x35) {
        ack(cmd, 4); return; /* no patch writes or unrelated operations mid-transfer */
    }
#endif
    switch (cmd) {
    case 0x00:                                           /* HELLO */
        begin(0x40);
        put7(PROTO_VERSION); put14(P_COUNT); put7(MODEL_COUNT); put7(SRC_COUNT);
        put7(MOD_ROUTES); put7(PATCH_SLOTS); put7(INPUT_COUNT); put7(MOTION_POINTS);
        put_str("VICTOR METAMORPH");
        put_str(VICTOR_CFW_VERSION);
        finish();
        break;
    case 0x01: if (len >= 2) send_param_desc(a[0] | a[1] << 7); break;
    case 0x02: if (len >= 1) model_info(a[0]); break;
    case 0x03:                                           /* SOURCE NAME */
        if (len >= 1 && a[0] < SRC_COUNT) { begin(0x43); put7(a[0]); put_str(mod_source_name((mod_source)a[0])); finish(); }
        break;
    case 0x10: send_patch(0x50, ui_remote_slot(), ui_remote_current(), 1); break;
    case 0x11: {                                         /* SET CURRENT (edit buffer, not saved) */
        static patch p;
        uint32_t seq;
        unsigned k = unpack(a, len, raw, sizeof raw);
        if (patch_decode(raw, k, &p, &seq)) { ack(cmd, 3); break; }
        ack(cmd, ui_remote_load_sound(&p) ? 0 : 4);
        break;
    }
    case 0x12:                                           /* SET PARAM: id14, value 16-bit as 3x7 */
        if (len >= 5) {
            unsigned id = a[0] | a[1] << 7, v = a[2] | a[3] << 7 | (unsigned)a[4] << 14;
            if (!ui_remote_set_param((param_id)id, (float)v / 65535.0f)) ack(cmd, 2);
        }
        break;
    case 0x13:                                           /* SET ROUTE */
        if (len >= 11) {
            mod_route r;
            r.enabled = a[1] & 1u;
            r.source = a[2] < SRC_COUNT ? a[2] : SRC_NONE;
            r.dest = (uint8_t)(a[3] | a[4] << 7);
            r.depth = ((float)(int32_t)(a[5] | a[6] << 7 | (unsigned)a[7] << 14) - 65536.0f) / 32767.0f;
            int32_t off = (int32_t)(a[8] | a[9] << 7 | (unsigned)a[10] << 14);
            r.offset = ((float)off - 65536.0f) / 32767.0f;
            r.depth = clampf(r.depth, -1.0f, 1.0f);
            r.offset = clampf(r.offset, -1.0f, 1.0f);
            if (r.source == SRC_NONE) r.enabled = 0;
            ack(cmd, ui_remote_set_route(a[0], &r) ? 0 : 5);
        }
        break;
    case 0x14: status(); break;
    case 0x15: scope(); break;
    case 0x18: {                                         /* PROFILE: blocks u21, then cycles per stage u35 x 16 */
        uint32_t c[16];
        unsigned blocks = engine_profile_take(c, 16);
        begin(0x58);
        put21(blocks);
        for (int i = 0; i < 16; ++i) put35((int32_t)c[i]);
        finish();
        break;
    }
    case 0x16: engine_diag_capture_arm(len >= 1 && a[0]); ack(cmd, 0); break;   /* diagnostics: capture model output */
    case 0x17:                                           /* CAPTURE READ: offset u21 -> 57: offset, packed int16 x 256 */
        if (len >= 3) {
            static int16_t cap[256];
            unsigned off = a[0] | a[1] << 7 | (unsigned)a[2] << 14, n = engine_diag_capture_read(off, cap, 256);
            begin(0x57); put21(off); put_packed((const uint8_t *)cap, 2u * n); finish();
        }
        break;
    case 0x20: list_patches(); break;
    case 0x21:                                           /* READ SLOT */
        if (len >= 1 && a[0] < PATCH_SLOTS) {
            static patch p;
            int valid = patch_load(a[0], &p) == 0;
            send_patch(0x61, a[0], &p, valid);
        }
        break;
    case 0x22:                                           /* WRITE SLOT: slot, blob (saves) */
        if (len >= 2 && a[0] < PATCH_SLOTS) {
            static patch p;
            uint32_t seq;
            unsigned k = unpack(a + 1, len - 1, raw, sizeof raw);
            if (patch_decode(raw, k, &p, &seq)) { ack(cmd, 3); break; }
            int err = patch_save(a[0], &p);
            if (!err) ui_remote_saved_elsewhere(a[0], p.name);
            ack(cmd, err ? 6 : 0);
        }
        break;
    case 0x23: if (len >= 1) { ui_remote_load_slot(a[0]); ack(cmd, 0); } break;
    case 0x24: if (len >= 1) ack(cmd, ui_remote_save_slot(a[0]) ? 0 : 6); break;
    case 0x25: {                                         /* RENAME current */
        char name[PATCH_NAME_LEN + 1];
        unsigned i = 0;
        for (; i < len && i < PATCH_NAME_LEN && a[i]; ++i) name[i] = (char)a[i];
        name[i] = 0;
        ui_remote_rename(name);
        ack(cmd, 0);
        break;
    }
    case 0x30:                                           /* READ FLASH: offset u21, length u14 */
        if (len >= 5) {
            static uint8_t chunk[1024];
            uint32_t off = a[0] | a[1] << 7 | (uint32_t)a[2] << 14, n = a[3] | a[4] << 7;
            if (n == 0 || n > sizeof chunk || off >= QSPI_SIZE || n > QSPI_SIZE - off) { ack(cmd, 2); break; }
            const volatile uint8_t *src = (const volatile uint8_t *)(QSPI_MAPPED + off);
            for (uint32_t i = 0; i < n; ++i) chunk[i] = src[i];
            begin(0x70); put21(off); put_packed(chunk, n); finish();
        }
        break;
#ifndef VICTOR_WEB
    case 0x31: {                                         /* FW BEGIN: length u21, CRC32 u35 */
        if (len != 8 || a[7] > 15u) { ack(cmd, FWU_RANGE); break; }
        uint32_t size = a[0] | (uint32_t)a[1] << 7 | (uint32_t)a[2] << 14;
        uint32_t crc = a[3] | (uint32_t)a[4] << 7 | (uint32_t)a[5] << 14 |
                       (uint32_t)a[6] << 21 | (uint32_t)a[7] << 28;
        ack(cmd, fwupdate_begin(size, crc));
        break;
    }
    case 0x32: {                                         /* FW DATA: offset u21, packed bytes */
        if (len < 5) { ack(cmd, FWU_RANGE); break; }
        uint32_t offset = a[0] | (uint32_t)a[1] << 7 | (uint32_t)a[2] << 14;
        unsigned k = unpack(a + 3, len - 3, raw, 256);
        if (!k || k + (k + 6u) / 7u != len - 3) { ack(cmd, FWU_RANGE); break; }
        ack(cmd, fwupdate_write(offset, raw, k));
        break;
    }
    case 0x33: ack(cmd, len ? FWU_RANGE : fwupdate_finish()); break;
    case 0x34:                                           /* ABORT: running image stays in RAM */
        if (len) ack(cmd, FWU_RANGE);
        else { fwupdate_abort(); ack(cmd, FWU_OK); }
        break;
    case 0x35:                                           /* reboot after verified commit */
        if (len || !fwupdate_ready()) { ack(cmd, FWU_STATE); break; }
        ack(cmd, FWU_OK);
        for (uint32_t t = victor_cycles(); victor_cycles() - t < 40000000u; ) { }
        victor_watchdog_kick();
        usb_midi_disconnect();
        REG32(0xe000ed0cu) = 0x05fa0004u;
        __asm volatile ("dsb sy" ::: "memory");
        for (;;) { }
    case 0x36:                                           /* ARM UPDATER: Behringer's, at the next power-on */
        /* Only sets the bootloader's EEPROM flag. No reset: the 2 s watchdog
           survives a reset and the Behringer updater never refreshes it, so the
           user switches the module off and on (which stops the watchdog). */
        ack(cmd, len ? 2 : eeprom_request_updater() ? 6 : 0);
        break;
    case 0x70:                                           /* ENTER DFU (for updates) */
        ack(cmd, 0);
        for (uint32_t t = victor_cycles(); victor_cycles() - t < 40000000u; ) { }   /* 100 ms: let the ack go out */
        usb_midi_disconnect();
        victor_request_dfu();
        break;
#endif
    default: ack(cmd, 1);
    }
}


void remote_service(void)
{
    uint8_t st, d1, d2;
    int n;
    /* MIDI clock out (SYSTEM page): the SEQ internal clock, 24 ppqn. */
    unsigned ticks = engine_take_clock_ticks();
    if (settings_clock_out()) while (ticks--) usb_midi_send_short(0xf8, 0, 0);
    for (int budget = 0; budget < 64 && (n = usb_midi_poll(in, sizeof in, &st, &d1, &d2)) != 0; ++budget) {
        if (n > 0) { handle(in, (unsigned)n); continue; }
        if (st >= 0xf8) { engine_midi_realtime(st); continue; }
        unsigned ch = (unsigned)settings_midi_channel();     /* global (SYSTEM page) */
        if (ch && (st & 0x0fu) + 1u != ch) continue;
        switch (st & 0xf0u) {
        case 0x90: engine_midi_note(d1, d2); break;
        case 0x80: engine_midi_note(d1, 0); break;
        case 0xc0: ui_midi_program(d1); break;          /* GM program for the current model */
        case 0xb0: {                                     /* CC: learned map (midi_map.c) */
            int id;
            int learned = midi_map_cc(d1, &id);
            if (learned >= 0) ui_midi_learned(learned, d1);
            if (id >= 0) ui_remote_set_param((param_id)id, (float)d2 / 127.0f);
            break;
        }
        }
    }
}
