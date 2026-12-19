/* QSPI writes and the audio interrupt. While an erase or program runs the
 * flash is out of memory-mapped mode, and a mapped read stalls the bus
 * (qspi.h), so the sample models must not read samples then. Every QSPI
 * write in this firmware goes through these wrappers; the models output
 * silence while flash_guard_busy(). The main loop is the only writer, and the
 * audio interrupt cannot be interrupted by it, so the flag is set before the
 * first and cleared after the last flash command. */
#ifndef ROMULUS_FLASHGUARD_H
#define ROMULUS_FLASHGUARD_H
#include <stdint.h>

extern volatile int flash_guard_writing;
static inline int flash_guard_busy(void) { return flash_guard_writing != 0; }

int flash_erase_sector(uint32_t offset);
int flash_program(uint32_t offset, const uint8_t *data, uint32_t len);

#endif
