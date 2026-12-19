#include "flashguard.h"
#include "qspi.h"
#include "victor_dev.h"

volatile int flash_guard_writing;

int flash_erase_sector(uint32_t offset)
{
    flash_guard_writing = 1;
    VICTOR_DMB();
    int r = qspi_erase_sector(offset);
    VICTOR_DMB();
    flash_guard_writing = 0;
    return r;
}

int flash_program(uint32_t offset, const uint8_t *data, uint32_t len)
{
    flash_guard_writing = 1;
    VICTOR_DMB();
    int r = qspi_program(offset, data, len);
    VICTOR_DMB();
    flash_guard_writing = 0;
    return r;
}
