#include "autosave.h"
#include "eeprom.h"
#include "ui/app.h"
#include "victor_dev.h"

#define COPY0 0x2000u
#define COPY1 0x3000u
#define COPY_MAX 0x1000u
#define PAGE 64u
#define MAGIC 0x31574d56u          /* 'VMW1' */
#define HEADER 16u                 /* magic, seq, length, CRC of the body */
#define BODY_EXTRA 4u              /* slot, dirty, two spare bytes, then the patch record */
#define POLL_MS 500u
#define STABLE_MS 3000u            /* unchanged this long before writing */
#define MIN_GAP_MS 10000u          /* and at most one copy per 10 s (EEPROM wear) */

uint32_t crc32(const uint8_t *data, unsigned len);   /* patch.c */

static uint8_t buf[COPY_MAX] VICTOR_DTCM;
static patch snap VICTOR_DTCM;
static uint32_t seq, written_crc, candidate_crc;
static int stored_dirty;                              /* the newest copy holds an edited sound */
static unsigned stable_ms, poll_ms, gap_ms = MIN_GAP_MS;
static unsigned job_len, job_pos, job_addr;          /* job_len 0: no write in progress */

static void put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8 * i)); }
static uint32_t get32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* Copy at addr into buf; returns its body length, or 0 if it is not valid. */
static unsigned read_copy(unsigned addr, uint32_t *seq_out)
{
    if (eeprom_read((uint16_t)addr, buf, HEADER)) return 0;
    unsigned len = get32(buf + 8);
    if (get32(buf) != MAGIC || len < BODY_EXTRA || len > COPY_MAX - HEADER) return 0;
    if (eeprom_read((uint16_t)(addr + HEADER), buf + HEADER, len)) return 0;
    if (crc32(buf + HEADER, len) != get32(buf + 12)) return 0;
    *seq_out = get32(buf + 4);
    return len;
}

int autosave_load(patch *p, int *slot, int *dirty)
{
    uint32_t s0 = 0, s1 = 0;
    unsigned l0 = read_copy(COPY0, &s0), l1 = read_copy(COPY1, &s1);
    if (!l0 && !l1) return 0;
    int use1 = l1 && (!l0 || (int32_t)(s1 - s0) > 0);
    unsigned len = use1 ? l1 : read_copy(COPY0, &s0);   /* buf holds the last read; reread copy 0 if needed */
    if (!len) return 0;
    seq = use1 ? s1 : s0;
    written_crc = get32(buf + 12);                     /* nothing to write until it changes */
    if (!buf[HEADER + 1]) return 0;                    /* a "clean" record: the saved patch is enough */
    uint32_t pseq;
    if (patch_decode(buf + HEADER + BODY_EXTRA, len - BODY_EXTRA, p, &pseq)) return 0;
    stored_dirty = 1;
    *slot = buf[HEADER] < PATCH_SLOTS ? buf[HEADER] : 0;
    *dirty = buf[HEADER + 1] != 0;
    return 1;
}

void autosave_service(unsigned elapsed_ms)
{
    if (gap_ms < MIN_GAP_MS) gap_ms += elapsed_ms;
    if (job_len) {
        /* One page per frame (about 5 ms): the body's later pages first, the
           first page (with the header) last. */
        unsigned total = HEADER + job_len;
        /* Pages already holding the same bytes are skipped (a typical edit
           changes one or two of about 41), which divides the wear. */
        static uint8_t old[PAGE];
        unsigned at = job_pos < total ? job_pos : 0u, n = total - at < PAGE ? total - at : PAGE;
        int same = !eeprom_read((uint16_t)(job_addr + at), old, n);
        for (unsigned i = 0; same && i < n; ++i) same = old[i] == buf[at + i];
        if (!same) eeprom_write((uint16_t)(job_addr + at), buf + at, n);
        if (job_pos < total) job_pos += PAGE;
        else { job_len = 0; gap_ms = 0; }
        return;
    }
    if ((poll_ms += elapsed_ms) < POLL_MS) return;
    poll_ms = 0;
    int slot, dirty;
    if (!ui_app_working(&snap, &slot, &dirty)) return;  /* e.g. COMPARE: not the working sound */
    /* Only an edited (unsaved) sound is stored: a saved one
       comes back through the last slot (settings). When the sound turns
       clean, one small record says so, so an old edit is not recalled. */
    if (!dirty && !stored_dirty) return;
    unsigned len = 0;
    if (dirty) {
        len = patch_encode(&snap, 0, buf + HEADER + BODY_EXTRA, COPY_MAX - HEADER - BODY_EXTRA);
        if (!len) return;
    }
    buf[HEADER] = (uint8_t)slot; buf[HEADER + 1] = (uint8_t)(dirty != 0); buf[HEADER + 2] = buf[HEADER + 3] = 0;
    len += BODY_EXTRA;
    uint32_t crc = crc32(buf + HEADER, len);
    if (crc == written_crc) { stable_ms = 0; return; }
    if (crc != candidate_crc) { candidate_crc = crc; stable_ms = 0; return; }
    /* An edit waits until it has settled; the clean record (one page) goes
       at once, so a power cut just after SAVE cannot bring the edit back. */
    if (dirty && ((stable_ms += POLL_MS) < STABLE_MS || gap_ms < MIN_GAP_MS)) return;
    ++seq;
    put32(buf, MAGIC); put32(buf + 4, seq); put32(buf + 8, len); put32(buf + 12, crc);
    job_addr = seq & 1u ? COPY1 : COPY0;
    job_len = len;
    job_pos = PAGE;
    written_crc = crc;
    stored_dirty = dirty != 0;
}
