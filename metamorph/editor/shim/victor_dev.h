/* Browser build stand-in for devkit/victor_dev.h. */
#ifndef VICTOR_DEV_H
#define VICTOR_DEV_H
#include <stdint.h>

volatile uint32_t *web_reg(uintptr_t address);
#define REG32(a) (*web_reg((uintptr_t)(a)))
#define VICTOR_DMB() __sync_synchronize()
#define VICTOR_DTCM
#define VICTOR_DMA
#define VICTOR_SRAM2
#define VICTOR_SRAM4
static inline void victor_dcache_clean(const void *a, uint32_t n) { (void)a; (void)n; }
static inline uint32_t victor_cycles(void) { return 0; }
static inline void victor_watchdog_kick(void) { }

#endif
