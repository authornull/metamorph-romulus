/* Device helpers shared by the firmware images: memory setup, cycle
 * counter, watchdog, DFU request and crash record. */
#ifndef VICTOR_DEV_H
#define VICTOR_DEV_H
#include <stdint.h>

#define REG32(a) (*(volatile uint32_t *)(uintptr_t)(a))
/* Data memory barrier (mailboxes between the main loop and interrupts). */
#define VICTOR_DMB() __asm volatile ("dmb" ::: "memory")

/* Reset with a ROM DFU request in RTC_BKP0R (honoured only by a loader that
 * checks it; Behringer's does not). Does not return. */
void victor_request_dfu(void) __attribute__((noreturn));

/* Crash record, kept across the reset into DFU (read it over DFU).
 * kind: 1 fault, 2 unexpected interrupt. */
/* Not 0x2407ff00: its first word was observed overwritten across the
 * reset into ROM DFU. */
#define VICTOR_CRASH_RECORD 0x2407fc00u
#define VICTOR_CRASH_MAGIC 0x43525348u   /* 'CRSH' */
void victor_crash(const uint32_t *frame, uint32_t kind) __attribute__((noreturn));

/* Independent watchdog, 1..4095 ms: on expiry the module resets. It keeps
 * running across a software reset; only a power cycle stops it. */
void victor_watchdog_start(uint32_t ms);
void victor_watchdog_kick(void);

/* Large CPU-only tables: DTCM (0x20000000, 128 KiB), fastest RAM, not
 * reachable by DMA and not cleared at startup (initialise before use). */
#define VICTOR_DTCM __attribute__((section(".dtcm"), aligned(8)))

/* Large CPU buffers (effect delay memory): SRAM2 (0x30020000, 128 KiB),
   cacheable, not cleared at startup (initialise before use). */
#define VICTOR_SRAM2 __attribute__((section(".sram2"), aligned(8)))
/* SRAM4 (64 KiB at 0x38000000, D3 domain), cacheable, CPU buffers, not cleared. */
#define VICTOR_SRAM4 __attribute__((section(".sram4"), aligned(8)))

/* Place DMA-accessed buffers here: SRAM1 (0x30000000), non-cacheable. */
#define VICTOR_DMA __attribute__((section(".dma"), aligned(32)))

/* Called by startup before main(): MPU (SRAM1 non-cacheable) and D-cache on. */
void victor_memory_init(void);
/* Write dirty D-cache lines for [addr, addr+len) back to RAM. */
void victor_dcache_clean(const void *addr, uint32_t len);

/* CCR as left by the ROM at entry (D-cache was found enabled; startup
 * disables and invalidates it). */
extern uint32_t victor_rom_ccr;

/* Cycle counter (DWT CYCCNT) at SYSCLK; started on first use. */
uint32_t victor_cycles(void);
/* Busy-wait; assumes the 400 MHz clocks_init() configuration. */
void victor_delay_us(uint32_t us);

/* X/MOD button (PD9, active low; inferred from stock code). */
void victor_xmod_init(void);
int victor_xmod_pressed(void);

#endif
