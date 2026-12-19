/* The virtual module's "front panel": the ui_remote_* interface that
 * remote.c uses (ui/app.c on the module), and the USB MIDI transport as two
 * byte queues the page fills and drains. Patches live in web_flash's patch
 * area (patch.c, unchanged); the page persists that area. */
#include <stdint.h>
#include "engine.h"
#include "patch.h"
#include "remote.h"
#include "usb_midi.h"
#include "ui/app.h"

#define EXPORT __attribute__((visibility("default")))

static struct {
    patch current;
    int slot, dirty;
    int valid[PATCH_SLOTS];
    char names[PATCH_SLOTS][PATCH_NAME_LEN + 1];
    uint32_t route_dirty;                /* routes waiting for the engine */
    int sound_pending;
    int morph_dirty;                     /* MORPH TO changed: give the engine its sound */
} ui;

static void copy_name(char *d, const char *s)
{
    unsigned i = 0;
    for (; s[i] && i < PATCH_NAME_LEN; ++i) d[i] = s[i];
    for (; i <= PATCH_NAME_LEN; ++i) d[i] = 0;
}

void web_ui_init(void)
{
    patch_init_default(&ui.current);
    ui.slot = 0;
    for (int s = 0; s < PATCH_SLOTS; ++s) {
        char name[PATCH_NAME_LEN + 1];
        ui.valid[s] = patch_peek_name((unsigned)s, name) == 0;
        copy_name(ui.names[s], ui.valid[s] ? name : "");
    }
}
const patch *web_ui_initial(void) { return &ui.current; }

/* After each rendered block: hand queued changes to the engine. On the
 * module the UI waits for the audio interrupt instead; here both run on one
 * thread, so changes wait for the next block. */
void web_ui_after_block(void)
{
    if (ui.morph_dirty && !engine_morph_busy() && !ui.sound_pending) {
        static patch tp;
        static float target[P_COUNT];
        int t = (int)param_to_value(P_MORPH_TARGET, engine_base[P_MORPH_TARGET]);
        int ok = t > 0 && patch_load((unsigned)(t - 1), &tp) == 0;
        if (ok) for (unsigned p = 0; p < P_COUNT; ++p) target[p] = tp.sound.base[p];
        if (engine_set_morph_target(ok ? target : 0)) ui.morph_dirty = 0;
    }
    if (engine_busy()) return;
    if (ui.sound_pending) { if (engine_load_sound(&ui.current.sound)) { ui.sound_pending = 0; ui.route_dirty = 0; ui.morph_dirty = 1; } return; }
    for (unsigned r = 0; r < MOD_ROUTES; ++r)
        if (ui.route_dirty & (1u << r)) {
            engine_set_route(r, &ui.current.sound.routes[r]);   /* validated when queued */
            ui.route_dirty &= ~(1u << r);
            return;
        }
}

const patch *ui_remote_current(void)
{
    for (unsigned p = 0; p < P_COUNT; ++p) ui.current.sound.base[p] = engine_base[p];
    return &ui.current;
}
int ui_remote_slot(void) { return ui.slot; }
int ui_remote_dirty(void) { return ui.dirty; }
int ui_remote_set_param(param_id id, float norm)
{
    if (!param_get(id)) return 0;
    engine_base[id] = param_quantise(id, norm < 0.0f ? 0.0f : norm > 1.0f ? 1.0f : norm);
    ui.dirty = 1;
    if (id == P_MORPH_TARGET) ui.morph_dirty = 1;
    return 1;
}
int ui_remote_set_route(int slot, const mod_route *r)
{
    if (slot < 0 || slot >= MOD_ROUTES) return 0;
    /* Validate against the routes as they will be (engine copy may lag). */
    mod_matrix m;
    mod_init(&m);
    for (unsigned k = 0; k < MOD_ROUTES; ++k) m.routes[k] = ui.current.sound.routes[k];
    mod_update_order(&m);
    if (!mod_route_allowed(&m, (unsigned)slot, r)) return 0;
    ui.current.sound.routes[slot] = *r;
    ui.route_dirty |= 1u << slot;
    ui.dirty = 1;
    return 1;
}
int ui_remote_load_sound(const patch *p)
{
    ui.current = *p;
    ui.sound_pending = 1;
    ui.dirty = 1;
    return 1;
}
void ui_remote_load_slot(int slot)
{
    static patch p;
    if (slot < 0 || slot >= PATCH_SLOTS || patch_load((unsigned)slot, &p)) return;
    ui.current = p;
    ui.sound_pending = 1;
    ui.slot = slot;
    ui.dirty = 0;
}
int ui_remote_save_slot(int slot)
{
    if (slot < 0 || slot >= PATCH_SLOTS) return 0;
    ui_remote_current();
    if (patch_save((unsigned)slot, &ui.current)) return 0;
    ui.slot = slot;
    ui.dirty = 0;
    ui.valid[slot] = 1;
    copy_name(ui.names[slot], ui.current.name);
    return 1;
}
void ui_remote_rename(const char *name) { copy_name(ui.current.name, name); ui.dirty = 1; }
const char *ui_remote_slot_name(int slot, int *valid) { *valid = ui.valid[slot]; return ui.names[slot]; }
void ui_midi_learned(int id, unsigned cc) { (void)id; (void)cc; }
void ui_remote_saved_elsewhere(int slot, const char *name) { ui.valid[slot] = 1; copy_name(ui.names[slot], name); }

/* ---- USB MIDI stand-in: the page writes raw MIDI bytes in, reads replies out ---- */
static uint8_t inq[16384], outq[65536];
static unsigned in_len, in_pos, out_len;

EXPORT uint8_t *web_midi_in_buffer(void) { return inq; }
EXPORT unsigned web_midi_in_size(void) { return sizeof inq; }
EXPORT uint8_t *web_midi_out_buffer(void) { return outq; }
/* Bytes placed in web_midi_in_buffer(); handles them, returns reply bytes
 * now in web_midi_out_buffer() (complete messages). */
EXPORT unsigned web_midi(unsigned length)
{
    in_len = length < sizeof inq ? length : sizeof inq;
    in_pos = 0;
    out_len = 0;
    remote_service();
    while (in_pos < in_len) remote_service();
    return out_len;
}

int usb_midi_send_sysex(const uint8_t *msg, unsigned len)
{
    if (len > sizeof outq - out_len) return 0;
    for (unsigned i = 0; i < len; ++i) outq[out_len++] = msg[i];
    return 1;
}
void usb_midi_send_short(uint8_t status, uint8_t d1, uint8_t d2)
{
    uint8_t m[3] = {status, d1, d2};
    usb_midi_send_sysex(m, 3);
}
int usb_midi_poll(uint8_t *buf, unsigned size, uint8_t *status, uint8_t *d1, uint8_t *d2)
{
    while (in_pos < in_len) {
        uint8_t b = inq[in_pos];
        if (b == 0xf0) {
            unsigned n = 0;
            while (in_pos < in_len) {
                uint8_t c = inq[in_pos++];
                if (n < size) buf[n] = c;
                ++n;
                if (c == 0xf7) return n <= size ? (int)n : 0;
            }
            return 0;
        }
        if (b >= 0x80 && b < 0xf0) {
            unsigned need = (b & 0xf0u) == 0xc0u || (b & 0xf0u) == 0xd0u ? 1u : 2u;
            if (in_pos + need >= in_len) { in_pos = in_len; return 0; }   /* incomplete */
            *status = b;
            *d1 = inq[in_pos + 1] & 0x7fu;
            *d2 = need == 2u ? inq[in_pos + 2] & 0x7fu : 0u;
            in_pos += 1u + need;
            return -1;
        }
        if (b >= 0xf8) { *status = b; *d1 = *d2 = 0; ++in_pos; return -1; }   /* realtime */
        ++in_pos;                                    /* stray data byte */
    }
    return 0;
}
