/* Sequential, guarded USB firmware transfer to the standalone image slot. */
#ifndef VICTOR_FWUPDATE_H
#define VICTOR_FWUPDATE_H
#include <stdint.h>

enum { FWU_OK = 0, FWU_STATE = 1, FWU_RANGE = 2, FWU_FLASH = 3,
       FWU_VERIFY = 4, FWU_IMAGE = 5, FWU_LOADER = 6 };
int fwupdate_begin(uint32_t length, uint32_t crc);
int fwupdate_write(uint32_t offset, const uint8_t *data, uint32_t length);
int fwupdate_finish(void);
void fwupdate_abort(void);
int fwupdate_active(void);
int fwupdate_ready(void);
#endif
