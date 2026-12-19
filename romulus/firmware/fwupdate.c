/* Firmware image is programmed to the existing guarded 0x180000 slot.
 * The 32-byte VMFW header is committed last, after readback CRC and vector
 * verification. Incomplete transfers therefore cannot look bootable. */
#include "fwupdate.h"
#include "qspi.h"
#include "flashguard.h"
#include "victor_dev.h"

#define TARGET 0x180000u
#define END 0x1b1000u
#define LOAD 0x24040000u
#define MAX_APP 0x30000u
#define HEADER 32u
#define CHUNK_MAX 256u
#define MAGIC 0x57464d56u

/* Injected by the host tests; production reads the memory mapped flash. */
#ifndef FWUPDATE_READ_BYTE
#define FWUPDATE_READ_BYTE(offset) (*(const volatile uint8_t *)(QSPI_MAPPED + (offset)))
#endif

static uint32_t total, expected_crc, received, erased_through;
static int state; /* 0 idle, 1 receiving, 2 committed, 3 failed */

static uint32_t read32(uint32_t off)
{
    return (uint32_t)FWUPDATE_READ_BYTE(off) | (uint32_t)FWUPDATE_READ_BYTE(off + 1u) << 8 |
           (uint32_t)FWUPDATE_READ_BYTE(off + 2u) << 16 | (uint32_t)FWUPDATE_READ_BYTE(off + 3u) << 24;
}

static uint32_t crc_flash(uint32_t offset, uint32_t length)
{
    uint32_t crc = 0xffffffffu;
    for (uint32_t i = 0; i < length; ++i) {
        crc ^= FWUPDATE_READ_BYTE(offset + i);
        for (unsigned b = 0; b < 8; ++b) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
        if (!(i & 0x1fffu)) victor_watchdog_kick();
    }
    return ~crc;
}

int fwupdate_begin(uint32_t length, uint32_t crc)
{
    if (state == 1 && !received && length == total && crc == expected_crc) return FWU_OK;
    if (state) return FWU_STATE;
    if (length < 8u || length > MAX_APP || length > END - TARGET - HEADER) return FWU_RANGE;
    /* At QSPI 0 the stock loader stores its 16-byte program header followed
       by our selector. Refuse legacy/RAM-booted configurations: they may not
       use this slot at next boot. */
    if (read32(0x12c58u) != 0x32534d56u || read32(0x12c5cu) != 1u) return FWU_LOADER;
    /* Invalidate the old header first; it is never reconstructed until verified. */
    state = 3;
    victor_watchdog_kick();
    if (flash_erase_sector(TARGET)) return FWU_FLASH;
    for (uint32_t i = 0; i < QSPI_SECTOR; ++i)
        if (FWUPDATE_READ_BYTE(TARGET + i) != 0xffu) return FWU_VERIFY;
    total = length; expected_crc = crc; received = 0; erased_through = TARGET + QSPI_SECTOR;
    state = 1;
    return FWU_OK;
}

int fwupdate_write(uint32_t offset, const uint8_t *data, uint32_t length)
{
    if (state != 1) return FWU_STATE;
    if (!data || !length || length > CHUNK_MAX || offset > total || length > total - offset) return FWU_RANGE;
    /* Retried, fully accepted requests are idempotent; mismatches are refused. */
    if (offset < received) {
        if (length > received - offset) return FWU_STATE;
        for (uint32_t i = 0; i < length; ++i)
            if (FWUPDATE_READ_BYTE(TARGET + HEADER + offset + i) != data[i]) return FWU_VERIFY;
        return FWU_OK;
    }
    if (offset != received) return FWU_STATE;
    uint32_t done = 0;
    while (done < length) {
        uint32_t addr = TARGET + HEADER + offset + done;
        if (addr >= erased_through) {
            victor_watchdog_kick();
            if (addr != erased_through || flash_erase_sector(addr)) { state = 3; return FWU_FLASH; }
            for (uint32_t i = 0; i < QSPI_SECTOR; ++i)
                if (FWUPDATE_READ_BYTE(addr + i) != 0xffu) { state = 3; return FWU_VERIFY; }
            erased_through += QSPI_SECTOR;
        }
        uint32_t n = erased_through - addr;
        if (n > length - done) n = length - done;
        victor_watchdog_kick();
        if (flash_program(addr, data + done, n)) { state = 3; return FWU_FLASH; }
        for (uint32_t i = 0; i < n; ++i)
            if (FWUPDATE_READ_BYTE(addr + i) != data[done + i]) { state = 3; return FWU_VERIFY; }
        done += n;
    }
    received += length;
    return FWU_OK;
}

int fwupdate_finish(void)
{
    if (state == 2) return FWU_OK;
    if (state != 1 || received != total) return FWU_STATE;
    if (crc_flash(TARGET + HEADER, total) != expected_crc) { state = 3; return FWU_VERIFY; }
    uint32_t sp = read32(TARGET + HEADER), reset = read32(TARGET + HEADER + 4u);
    if (sp != LOAD || !(reset & 1u) || (reset & ~1u) < LOAD || (reset & ~1u) >= LOAD + total) {
        state = 3; return FWU_IMAGE;
    }
    uint32_t h[8] = {MAGIC, 1u, total, expected_crc, LOAD, 0, 0, 0};
    if (flash_program(TARGET, (const uint8_t *)h, HEADER)) { state = 3; return FWU_FLASH; }
    for (unsigned i = 0; i < 8; ++i)
        if (read32(TARGET + 4u * i) != h[i]) { state = 3; return FWU_VERIFY; }
    state = 2;
    return FWU_OK;
}

void fwupdate_abort(void) { state = 0; }
int fwupdate_active(void) { return state != 0; }
int fwupdate_ready(void) { return state == 2; }
