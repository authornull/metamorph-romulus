/* External W25Q16 flash, memory-mapped at 0x90000000 for reading.
 * Reads: 9F (JEDEC ID), 0B (fast read). Status reads 05/35/15.
 * Writes are confined to QSPI_WRITE_MIN..QSPI_WRITE_END: 06 (write enable),
 * 20 (4 KiB sector erase), 02 (page program). Never issued: chip/block
 * erase, status-register writes, security-register or protection commands.
 * Below QSPI_WRITE_MIN are the stock program copy (0x000000-0x03FFFF) and
 * the factory waves and presets (0x040000-0x080848); see ../README.md. */
#ifndef VICTOR_QSPI_H
#define VICTOR_QSPI_H
#include <stdint.h>

#define QSPI_MAPPED 0x90000000u
#define QSPI_SIZE 0x200000u

/* After clocks_init(). Returns the JEDEC ID (bytes 0..2 in bits 0..23) on
 * success, or 0 if the ID is not the expected Winbond 16 Mbit part (in which
 * case memory-mapped mode is not enabled). */
uint32_t qspi_init_mapped(void);

#define QSPI_WRITE_MIN 0x100000u
#define QSPI_WRITE_END 0x1ff000u   /* last sector unused (erratum margin) */
#define QSPI_SECTOR 0x1000u
/* Restore only (examples/qspirestore): allow writes from 0x000000, where the
   stock loader keeps its program and waveform records, until reset. Every
   other program keeps the QSPI_WRITE_MIN floor. Returns 1 if unlocked. */
#define QSPI_STOCK_UNLOCK_KEY 0x52545352u   /* 'RSTR' */
int qspi_unlock_stock_region(uint32_t key);

/* Status registers 1..3 (bits 0-7, 8-15, 16-23). Leaves mapped mode active. */
uint32_t qspi_status(void);
/* 0 on success; 1 timeout, 2 refused (outside the window, misaligned, or
 * block protection set), 3 write enable not latched. Blocking: an erase
 * takes up to ~400 ms, a 256-byte page ~3 ms. Mapped mode is restored and
 * the D-cache over the range invalidated before returning. Nothing may read
 * the mapped region from an interrupt while these run. */
int qspi_erase_sector(uint32_t offset);
int qspi_program(uint32_t offset, const uint8_t *data, uint32_t len);

#endif
