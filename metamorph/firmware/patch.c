#include "patch.h"
#include "qspi.h"
#include "mathx.h"
#include "presets.h"
#include "scales.h"

/* Storage: external QSPI flash, inside the driver's write window. Slot n,
   copy c occupies one 4 KiB sector at AREA + (2n + c) * 4 KiB, so a save
   erases and rewrites only the older copy (64 slots: 0x100000-0x17FFFF).
   Format v2: integer/enum parameters stored as values (adding enum entries
   cannot shift them), others normalised; plus 8 motion recordings; then
   (appended, ignored by older firmware) a 'SQ' block with the 16 sequencer
   steps. A deleted slot is a header-only record (version DELETED), so it
   reads as empty instead of falling back to its factory preset. */
#define MAGIC 0x32504d56u          /* 'VMP2' (v2 and v3 share it) */
#define VERSION 3u                 /* v3 = v2 + parameter count; v2 had 80 */
#define V2_PARAMS 80u
#define HEADER 16u
#define COPY_SIZE QSPI_SECTOR
#define AREA 0x100000u
#define MOTION_BYTES (2u + 2u * MOTION_POINTS)
#define SEQ_BYTES (2u + 2u * SEQ_STEPS)
#define DELETED 0xde1eu

uint32_t crc32(const uint8_t *data, unsigned len)
{
    uint32_t c = 0xffffffffu;
    while (len--) {
        c ^= *data++;
        for (int k = 0; k < 8; ++k) c = c & 1u ? 0xedb88320u ^ (c >> 1) : c >> 1;
    }
    return ~c;
}

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }
static uint32_t get16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t get32(const uint8_t *p) { return get16(p) | get16(p + 2) << 16; }

const mod_route patch_default_controls[PATCH_DEFAULT_CONTROLS] = {
    {1, SRC_JOY_X, P_VEC_X, 0.5f, 0.0f}, {1, SRC_JOY_Y, P_VEC_Y, 0.5f, 0.0f},
    {1, SRC_X_IN, P_VEC_X, 0.5f, 0.0f}, {1, SRC_Y_IN, P_VEC_Y, 0.5f, 0.0f},
    {1, SRC_FM_KNOB, P_TIMBRE, 1.0f, 0.0f}, {1, SRC_FM_IN, P_TIMBRE, 0.5f, 0.0f},
};

void patch_init_default(patch *p)
{
    const char *n = "INIT";
    unsigned i = 0;
    for (; n[i]; ++i) p->name[i] = n[i];
    for (; i <= PATCH_NAME_LEN; ++i) p->name[i] = 0;
    for (unsigned id = 0; id < P_COUNT; ++id) p->sound.base[id] = param_default_norm((param_id)id);
    for (unsigned r = 0; r < MOD_ROUTES; ++r) p->sound.routes[r] = (mod_route){0};
    for (unsigned g = 0; g < 8; ++g) p->sound.motion[g] = (motion_rec){0};
    for (unsigned i = 0; i < SEQ_STEPS; ++i) { p->sound.seq_note[i] = 0; p->sound.seq_flags[i] = SEQ_ON; }
    /* Every input and knob except V/OCT is an ordinary route; these are
       the defaults:
       joystick X/Y and X/Y IN -> vector position (CV adds to the stick);
       FM knob -> TIMBRE (manual family scan), FM IN -> TIMBRE (CV);
       LFO 1 drifts the vector slightly; ENV 1 (GATE IN or joystick press)
       brightens COLOR. */
    for (unsigned r = 0; r < PATCH_DEFAULT_CONTROLS; ++r) p->sound.routes[r] = patch_default_controls[r];
    p->sound.routes[6] = (mod_route){1, SRC_LFO1, P_VEC_X, 0.08f, 0.0f};
    p->sound.routes[7] = (mod_route){1, SRC_ENV1, P_COLOR, 0.4f, 0.0f};
    p->sound.base[P_TIMBRE] = 0.0f;
    p->sound.base[P_COLOR] = param_from_value(P_COLOR, 55.0f);
    p->sound.base[LFO_PARAM(0, P_LFO1_RATE)] = param_from_value(P_LFO1_RATE, 0.2f);
    p->sound.base[P_X_OUT_MODE] = param_from_value(P_X_OUT_MODE, 14.0f);   /* STR L */
    p->sound.base[P_Y_OUT_MODE] = param_from_value(P_Y_OUT_MODE, 15.0f);   /* STR R */
}

unsigned patch_encode(const patch *p, uint32_t seq, uint8_t *out, unsigned size)
{
    unsigned len = HEADER + PATCH_NAME_LEN + 2u + 2u * P_COUNT + 8u * MOD_ROUTES + 8u * MOTION_BYTES + SEQ_BYTES;
    if (size < len) return 0;
    uint8_t *q = out + HEADER;
    for (unsigned i = 0; i < PATCH_NAME_LEN; ++i) *q++ = (uint8_t)p->name[i];
    put16(q, P_COUNT);
    q += 2;
    for (unsigned id = 0; id < P_COUNT; ++id, q += 2) {
        const param_desc *d = param_get((param_id)id);
        if (id == P_QUANTIZE)                     /* for older firmware: the nearest old scale */
            put16(q, (uint32_t)(scale_to_legacy((int)param_to_value(P_SCALE, p->sound.base[P_SCALE])) + 32768));
        else if (d && d->curve == CURVE_INT)
            put16(q, (uint32_t)((int32_t)param_to_value((param_id)id, p->sound.base[id]) + 32768));
        else
            put16(q, (uint32_t)(clampf(p->sound.base[id], 0.0f, 1.0f) * 65535.0f + 0.5f));
    }
    for (unsigned r = 0; r < MOD_ROUTES; ++r, q += 8) {
        const mod_route *rt = &p->sound.routes[r];
        q[0] = rt->enabled; q[1] = rt->source; q[2] = rt->dest; q[3] = 0;
        put16(q + 4, (uint32_t)(int32_t)roundf_fast(clampf(rt->depth, -1.0f, 1.0f) * 32767.0f));
        put16(q + 6, (uint32_t)(int32_t)roundf_fast(clampf(rt->offset, -1.0f, 1.0f) * 32767.0f));
    }
    for (unsigned g = 0; g < 8; ++g) {
        const motion_rec *m = &p->sound.motion[g];
        put16(q, m->duration_ms);
        q += 2;
        for (unsigned i = 0; i < MOTION_POINTS; ++i) *q++ = (uint8_t)m->x[i];
        for (unsigned i = 0; i < MOTION_POINTS; ++i) *q++ = (uint8_t)m->y[i];
    }
    *q++ = 'S'; *q++ = 'Q';
    for (unsigned i = 0; i < SEQ_STEPS; ++i) *q++ = (uint8_t)p->sound.seq_note[i];
    for (unsigned i = 0; i < SEQ_STEPS; ++i) *q++ = p->sound.seq_flags[i];
    put32(out, MAGIC);
    put16(out + 4, VERSION);
    put16(out + 6, len - HEADER);
    put32(out + 8, seq);
    put32(out + 12, crc32(out + HEADER, len - HEADER));
    for (unsigned i = len; i < size; ++i) out[i] = 0xff;
    return len;
}

int patch_decode(const uint8_t *in, unsigned size, patch *p, uint32_t *seq)
{
    if (size < HEADER || get32(in) != MAGIC) return 1;
    unsigned version = get16(in + 4), len = get16(in + 6);
    if (version == DELETED && len == 0u) { *seq = get32(in + 8); return 4; }
    if ((version != 2u && version != VERSION) || HEADER + len > size) return 1;
    if (crc32(in + HEADER, len) != get32(in + 12)) return 1;
    unsigned stored = V2_PARAMS;
    if (version >= 3u) {
        if (len < PATCH_NAME_LEN + 2u) return 1;
        stored = get16(in + HEADER + PATCH_NAME_LEN);
    }
    unsigned extra = version >= 3u ? 2u : 0u;
    if (len < PATCH_NAME_LEN + extra + 2u * stored + 8u * MOD_ROUTES + 8u * MOTION_BYTES) return 1;
    *seq = get32(in + 8);
    const uint8_t *q = in + HEADER;
    for (unsigned i = 0; i < PATCH_NAME_LEN; ++i) p->name[i] = (char)((q[i] >= 32 && q[i] < 127) ? q[i] : 0);
    p->name[PATCH_NAME_LEN] = 0;
    q += PATCH_NAME_LEN;
    q += extra;                                   /* v3 parameter count */
    for (unsigned id = 0; id < P_COUNT; ++id) p->sound.base[id] = param_default_norm((param_id)id);
    for (unsigned id = 0; id < stored; ++id, q += 2) {
        if (id >= P_COUNT) continue;              /* from a newer firmware */
        const param_desc *d = param_get((param_id)id);
        if (d && d->curve == CURVE_INT)
            p->sound.base[id] = param_from_value((param_id)id, (float)((int32_t)get16(q) - 32768));
        else
            p->sound.base[id] = param_quantise((param_id)id, (float)get16(q) / 65535.0f);
    }
    if (stored <= P_SCALE)                        /* before P_SCALE: translate the old QUANTIZE */
        p->sound.base[P_SCALE] = param_from_value(P_SCALE,
            (float)scale_from_legacy((int)param_to_value(P_QUANTIZE, p->sound.base[P_QUANTIZE])));
    for (unsigned r = 0; r < MOD_ROUTES; ++r, q += 8) {
        mod_route *rt = &p->sound.routes[r];
        rt->enabled = q[0] ? 1 : 0;
        rt->source = q[1] < SRC_COUNT ? q[1] : SRC_NONE;
        rt->dest = q[2] < P_COUNT ? q[2] : 0;
        rt->depth = (float)(int16_t)get16(q + 4) / 32767.0f;
        rt->offset = (float)(int16_t)get16(q + 6) / 32767.0f;
        if (!param_get((param_id)rt->dest) || !param_get((param_id)rt->dest)->modulatable) rt->enabled = 0;
    }
    for (unsigned g = 0; g < 8; ++g) {
        motion_rec *m = &p->sound.motion[g];
        m->duration_ms = (uint16_t)get16(q);
        q += 2;
        for (unsigned i = 0; i < MOTION_POINTS; ++i) m->x[i] = (int8_t)*q++;
        for (unsigned i = 0; i < MOTION_POINTS; ++i) m->y[i] = (int8_t)*q++;
    }
    for (unsigned i = 0; i < SEQ_STEPS; ++i) { p->sound.seq_note[i] = 0; p->sound.seq_flags[i] = SEQ_ON; }
    if ((unsigned)(q - in) + SEQ_BYTES <= HEADER + len && q[0] == 'S' && q[1] == 'Q') {
        q += 2;
        for (unsigned i = 0; i < SEQ_STEPS; ++i) { int n = (int8_t)*q++; p->sound.seq_note[i] = (int8_t)(n < -24 ? -24 : (n > 24 ? 24 : n)); }
        for (unsigned i = 0; i < SEQ_STEPS; ++i) p->sound.seq_flags[i] = *q++ & (SEQ_ON | SEQ_TIE);
    }
    return 0;
}

static uint32_t copy_addr(unsigned slot, unsigned copy)
{
    return AREA + (slot * 2u + copy) * COPY_SIZE;
}

/* Memory-mapped read (the QSPI window is strongly ordered, see devkit). */
static int flash_read(uint32_t addr, uint8_t *dst, unsigned len)
{
    const volatile uint8_t *src = (const volatile uint8_t *)(QSPI_MAPPED + addr);
    for (unsigned i = 0; i < len; ++i) dst[i] = src[i];
    return 0;
}

/* Reads both copies; returns the newest copy index (a patch or a deletion
   record, *deleted says which) or -1 if neither copy is valid. */
static int newest(unsigned slot, patch *p, uint32_t *seq_out, int *bus_error, int *deleted)
{
    static uint8_t buf[COPY_SIZE];
    static patch tmp;
    int best = -1, best_deleted = 0;
    uint32_t best_seq = 0;
    *bus_error = 0;
    for (unsigned c = 0; c < 2; ++c) {
        uint32_t seq;
        if (flash_read(copy_addr(slot, c), buf, COPY_SIZE)) { *bus_error = 1; continue; }
        int r = patch_decode(buf, COPY_SIZE, &tmp, &seq);
        if (r != 0 && r != 4) continue;
        if (best < 0 || (int32_t)(seq - best_seq) > 0) {
            best = (int)c;
            best_seq = seq;
            best_deleted = r == 4;
            if (p && r == 0) *p = tmp;
        }
    }
    if (seq_out) *seq_out = best_seq;
    if (deleted) *deleted = best_deleted;
    return best;
}

int patch_load(unsigned slot, patch *p)
{
    int bus, deleted;
    if (slot >= PATCH_SLOTS) return 3;
    if (newest(slot, p, 0, &bus, &deleted) < 0) return bus ? 2 : preset_factory(slot, p);
    return deleted ? 1 : 0;
}

int patch_peek_name(unsigned slot, char name[PATCH_NAME_LEN + 1])
{
    static patch tmp;
    int r = patch_load(slot, &tmp);
    for (unsigned i = 0; i <= PATCH_NAME_LEN; ++i) name[i] = r ? 0 : tmp.name[i];
    return r;
}

/* Write a record (a patch, or a deletion when p is 0) over the older copy. */
static int write_record(unsigned slot, const patch *p)
{
    static uint8_t buf[COPY_SIZE];
    if (slot >= PATCH_SLOTS) return 3;
    uint32_t seq;
    int bus, deleted, cur = newest(slot, 0, &seq, &bus, &deleted);
    if (bus) return 2;
    unsigned target = cur < 0 ? 0u : (unsigned)(cur ^ 1);
    uint32_t next = cur < 0 ? 1u : seq + 1u;
    unsigned len;
    if (p) {
        len = patch_encode(p, next, buf, COPY_SIZE);
        if (!len) return 3;
    } else {
        put32(buf, MAGIC); put16(buf + 4, DELETED); put16(buf + 6, 0); put32(buf + 8, next); put32(buf + 12, 0);
        len = HEADER;
    }
    int err = qspi_erase_sector(copy_addr(slot, target));
    if (!err) err = qspi_program(copy_addr(slot, target), buf, len);
    if (err) return err == 2 ? 3 : 2;
    /* Verify by reading back through the normal load path. */
    uint32_t check;
    return newest(slot, 0, &check, &bus, &deleted) == (int)target && deleted == !p ? 0 : 1;
}

int patch_save(unsigned slot, const patch *p) { return write_record(slot, p); }
int patch_delete(unsigned slot) { return write_record(slot, 0); }
