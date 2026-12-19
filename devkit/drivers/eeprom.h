/* I2C1 storage chip (24C256, address 0xA0, 16-bit memory addresses,
 * 64-byte pages; from the stock helpers 0x24003e6c, 0x240084f0, 0x24010080).
 * Writes are confined to EEPROM_WRITE_MIN..EEPROM_WRITE_END: below and above
 * that hold the stock settings, calibration, presets and update flag, which
 * this firmware never modifies (except the update flag, on request). */
#ifndef VICTOR_EEPROM_H
#define VICTOR_EEPROM_H
#include <stdint.h>

void eeprom_init(void);               /* after clocks_init() (100 MHz PCLK1) */
/* Returns 0 on success, else an error code (1 timeout, 2 NACK). */
int eeprom_read(uint16_t addr, uint8_t *dst, unsigned len);

#define EEPROM_WRITE_MIN 0x1100u
#define EEPROM_WRITE_END 0x7f00u
/* Blocking (about 5 ms per 64-byte page). Returns 3 if any byte falls
 * outside the permitted range (nothing is written), else as eeprom_read. */
int eeprom_write(uint16_t addr, const uint8_t *src, unsigned len);
/* Sets only the Behringer bootloader's update flag (0x7FC0 = 0xAA): after the
   next reset it starts its USB updater instead of the firmware. Returns 0, an
   error code as above, or 4 if the byte did not read back. */
int eeprom_request_updater(void);

#endif
