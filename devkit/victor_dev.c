/* Register addresses and bits: STM32H750 CMSIS device header (RCC, PWR,
 * RTC_BKP0R, IWDG1, GPIOD). */
#include "victor_dev.h"

#define RCC_AHB4ENR 0x580244e0u
#define RCC_APB4ENR 0x580244f4u
#define PWR_CR1 0x58024800u
#define RTC_BKP0R 0x58004050u
#define IWDG1 0x58004800u
#define GPIOD 0x58020c00u
#define SCB_AIRCR 0xe000ed0cu
#define DFU_REQUEST 0x44465530u /* 'DFU0' */

static int watchdog_running;

void victor_request_dfu(void)
{
    __asm volatile ("cpsid i" ::: "memory");
    /* A running IWDG survives the reset (only power-on stops it) and the ROM
       DFU never reloads it: with our 2 s timeout the chip reset before the
       host could enumerate DFU, and the boot loader sent the watchdog reset
       back to DFU, endlessly. Stretch it to the maximum (/256, 4095: ~33 s
       per DFU session; on expiry the loader re-enters DFU). */
    if (watchdog_running) {
        for (uint32_t n = 0; n < 1000000u && (REG32(IWDG1 + 0x0cu) & 7u); ++n) { }
        REG32(IWDG1 + 0x00u) = 0x5555u;
        REG32(IWDG1 + 0x04u) = 6u;
        REG32(IWDG1 + 0x08u) = 4095u;
        for (uint32_t n = 0; n < 1000000u && (REG32(IWDG1 + 0x0cu) & 7u); ++n) { }
        REG32(IWDG1 + 0x00u) = 0xaaaau;
    }
    REG32(RCC_APB4ENR) |= 1u << 16;          /* RTCAPBEN */
    (void)REG32(RCC_APB4ENR);
    REG32(PWR_CR1) |= 1u << 8;               /* DBP */
    for (uint32_t n = 0; n < 100000u && !(REG32(PWR_CR1) & (1u << 8)); ++n) { }
    REG32(RTC_BKP0R) = DFU_REQUEST;
    __asm volatile ("dsb sy" ::: "memory");
    REG32(SCB_AIRCR) = 0x05fa0004u;          /* SYSRESETREQ */
    __asm volatile ("dsb sy" ::: "memory");
    for (;;) { }
}

void victor_watchdog_start(uint32_t ms)
{
    if (ms < 1u) ms = 1u;
    if (ms > 4095u) ms = 4095u;
    REG32(IWDG1 + 0x00u) = 0xccccu;          /* start (LSI ~32 kHz) */
    watchdog_running = 1;
    /* The ROM can leave a PR update pending (SR.PVU set, PR=6
       i.e. /256) that only lands once LSI runs; writes before it completes
       are lost, giving an 8x longer timeout. Let it finish first. */
    for (uint32_t n = 0; n < 1000000u && (REG32(IWDG1 + 0x0cu) & 7u); ++n) { }
    REG32(IWDG1 + 0x00u) = 0x5555u;          /* unlock PR/RLR */
    REG32(IWDG1 + 0x04u) = 3u;               /* /32: ~1 ms per count */
    REG32(IWDG1 + 0x08u) = ms;
    for (uint32_t n = 0; n < 1000000u && (REG32(IWDG1 + 0x0cu) & 7u); ++n) { }
    REG32(IWDG1 + 0x00u) = 0xaaaau;
}

void victor_watchdog_kick(void)
{
    REG32(IWDG1 + 0x00u) = 0xaaaau;
}

void victor_xmod_init(void)
{
    REG32(RCC_AHB4ENR) |= 1u << 3;           /* GPIODEN */
    (void)REG32(RCC_AHB4ENR);
    REG32(GPIOD + 0x00u) &= ~(3u << 18);     /* PD9 input */
    REG32(GPIOD + 0x0cu) = (REG32(GPIOD + 0x0cu) & ~(3u << 18)) | (1u << 18); /* pull-up */
}

int victor_xmod_pressed(void)
{
    return !(REG32(GPIOD + 0x10u) & (1u << 9));
}

uint32_t victor_cycles(void)
{
    if (!(REG32(0xe0001000u) & 1u)) {
        REG32(0xe000edfcu) |= 1u << 24;          /* DEMCR.TRCENA */
        REG32(0xe0001fb0u) = 0xc5acce55u;        /* DWT lock access (Cortex-M7) */
        REG32(0xe0001004u) = 0;
        REG32(0xe0001000u) |= 1u;                /* CYCCNTENA */
    }
    return REG32(0xe0001004u);
}

void victor_delay_us(uint32_t us)
{
    uint32_t start = victor_cycles();
    while (victor_cycles() - start < us * 400u) { }
}

void victor_crash(const uint32_t *frame, uint32_t kind)
{
    uint32_t ipsr;
    __asm volatile ("mrs %0, ipsr" : "=r"(ipsr));
    uint32_t rec[10] = {
        VICTOR_CRASH_MAGIC, kind, ipsr,
        REG32(0xe000ed28u),            /* CFSR */
        REG32(0xe000ed2cu),            /* HFSR */
        REG32(0xe000ed38u),            /* BFAR */
        REG32(0xe000ed34u),            /* MMFAR */
        frame ? frame[6] : 0,          /* stacked PC */
        frame ? frame[5] : 0,          /* stacked LR */
        0,
    };
    /* Copy as whole 64-bit doublewords: AXI SRAM ECC works on 64-bit units,
       and sub-doubleword writes just before the reset were observed lost. */
    volatile uint64_t *dst = (volatile uint64_t *)VICTOR_CRASH_RECORD;
    for (unsigned i = 0; i < 5; ++i) dst[i] = rec[2 * i] | ((uint64_t)rec[2 * i + 1] << 32);
    dst[6] = 0;                        /* push the last write out of the ECC buffer */
    victor_dcache_clean((const void *)VICTOR_CRASH_RECORD, 64);
    victor_request_dfu();
}

uint32_t victor_rom_ccr;

void victor_dcache_clean(const void *addr, uint32_t len)
{
    uint32_t a = (uint32_t)(uintptr_t)addr & ~31u, end = (uint32_t)(uintptr_t)addr + len;
    __asm volatile ("dsb sy" ::: "memory");
    for (; a < end; a += 32u) REG32(0xe000ef68u) = a;  /* DCCMVAC */
    __asm volatile ("dsb sy" ::: "memory");
}

void victor_memory_init(void)
{
    REG32(0x580244dcu) |= 7u << 29;              /* RCC_AHB2ENR: SRAM1-3 clocks */
    (void)REG32(0x580244dcu);
    /* MPU region 0: 0x30000000, 128 KiB, normal non-cacheable (TEX=1 C=0
       B=0), shareable, full access, execute never. ARMv7-M MPU registers. */
    __asm volatile ("dsb sy" ::: "memory");
    REG32(0xe000ed94u) = 0;                      /* MPU_CTRL off */
    REG32(0xe000ed9cu) = 0x30000000u | (1u << 4) | 0u;   /* RBAR: VALID, region 0 */
    REG32(0xe000eda0u) = (1u << 28) | (3u << 24) | (1u << 19) | (1u << 18) | (16u << 1) | 1u;
    /* MPU region 1: QSPI window 0x90000000, 2 MiB, strongly ordered
       (TEX=0 C=0 B=0), execute never. The default (cacheable normal memory)
       lets the Cortex-M7 read speculatively; during an erase/program the
       controller is out of memory-mapped mode and such a read stalls the bus
       (observed: hang and a corrupted byte). QSPI is only read at boot and
       for patches, so losing the cache there costs little. */
    REG32(0xe000ed9cu) = 0x90000000u | (1u << 4) | 1u;   /* RBAR: VALID, region 1 */
    REG32(0xe000eda0u) = (1u << 28) | (3u << 24) | (20u << 1) | 1u;
    REG32(0xe000ed94u) = (1u << 2) | 1u;         /* PRIVDEFENA, ENABLE */
    __asm volatile ("dsb sy" ::: "memory");
    __asm volatile ("isb sy" ::: "memory");
    REG32(0xe000ed14u) |= 1u << 16;              /* CCR.DC: cache already invalidated */
    __asm volatile ("dsb sy" ::: "memory");
    __asm volatile ("isb sy" ::: "memory");
}
