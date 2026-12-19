/* Browser build stand-in: no calibration storage. */
#ifndef VICTOR_EEPROM_H
#define VICTOR_EEPROM_H
#include <stdint.h>
static inline int eeprom_read(uint16_t a, uint8_t *d, unsigned n) { (void)a; (void)d; (void)n; return 1; }
static inline int eeprom_write(uint16_t a, const uint8_t *s, unsigned n) { (void)a; (void)s; (void)n; return 3; }
#endif
