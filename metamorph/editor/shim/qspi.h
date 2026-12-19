/* Browser build stand-in for devkit/drivers/qspi.h: the module's flash is a
 * 2 MiB buffer the page fills with what it read from the module over USB
 * (factory waves, wave names, patches). Erase and program work inside the
 * module's write window only, like the real driver (web_api.c). */
#ifndef VICTOR_QSPI_H
#define VICTOR_QSPI_H
#include <stdint.h>

#define QSPI_SIZE 0x200000u
extern uint8_t web_flash[QSPI_SIZE];
#define QSPI_MAPPED ((uintptr_t)web_flash)
#define QSPI_WRITE_MIN 0x100000u
#define QSPI_WRITE_END 0x1ff000u
#define QSPI_SECTOR 0x1000u
int qspi_erase_sector(uint32_t offset);
int qspi_program(uint32_t offset, const uint8_t *data, uint32_t len);

#endif
