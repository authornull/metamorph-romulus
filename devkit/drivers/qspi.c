/* QUADSPI bank 1 pins:
 * PB2 CLK, PB10 nCS, PD11 IO0, PD12 IO1 (AF9); WP# (PE2) and HOLD# (PD13)
 * driven high for single-line operation.
 * Kernel clock: HCLK3 200 MHz (reset default), /4 = 50 MHz. Fast read 0B
 * with 8 dummy cycles, 24-bit address, single line. Registers: RM0433. */
#include "qspi.h"
#include "victor_dev.h"

#define RCC 0x58024400u
#define GPIOB 0x58020400u
#define GPIOD 0x58020c00u
#define GPIOE 0x58021000u
#define QSPI 0x52005000u
#define CR (QSPI + 0x00u)
#define DCR (QSPI + 0x04u)
#define SR (QSPI + 0x08u)
#define FCR (QSPI + 0x0cu)
#define DLR (QSPI + 0x10u)
#define CCR (QSPI + 0x14u)
#define DR8 (*(volatile uint8_t *)(uintptr_t)(QSPI + 0x20u))

static void alt9(uint32_t port, unsigned pin)
{
    unsigned shift = (pin & 7u) * 4u;
    uint32_t afr = port + (pin < 8u ? 0x20u : 0x24u);
    REG32(afr) = (REG32(afr) & ~(15u << shift)) | (9u << shift);
    REG32(port + 0x08u) |= 3u << (2u * pin);
    REG32(port + 0x0cu) &= ~(3u << (2u * pin));
    REG32(port) = (REG32(port) & ~(3u << (2u * pin))) | (2u << (2u * pin));
}

static void high(uint32_t port, unsigned pin)
{
    REG32(port + 0x18u) = 1u << pin;
    REG32(port + 0x04u) &= ~(1u << pin);
    REG32(port) = (REG32(port) & ~(3u << (2u * pin))) | (1u << (2u * pin));
}

static int wait_clear(uint32_t mask)
{
    for (uint32_t n = 0; n < 1000000u; ++n)
        if (!(REG32(SR) & mask)) return 1;
    return 0;
}

uint32_t qspi_init_mapped(void)
{
    REG32(RCC + 0xe0u) |= (1u << 1) | (1u << 3) | (1u << 4);   /* GPIOB, D, E */
    REG32(RCC + 0xd4u) |= 1u << 14;                            /* QSPI */
    (void)REG32(RCC + 0xd4u);
    high(GPIOE, 2);
    high(GPIOD, 13);
    alt9(GPIOB, 2);
    alt9(GPIOB, 10);
    alt9(GPIOD, 11);
    alt9(GPIOD, 12);

    REG32(CR) = 0;
    wait_clear(1u << 5);
    /* Declared 4 MiB (FSIZE 21) for a 2 MiB part: a memory-mapped read of the
       last bytes of the declared size returns bad data and the prefetch then
       stalls the controller (STM32H7 QUADSPI erratum; observed at 0x1FFFFF).
       Addresses above 2 MiB alias the chip and are never used. */
    REG32(DCR) = (21u << 16) | (2u << 8);
    REG32(CR) = (3u << 24) | (1u << 4) | 1u;      /* /4, sample shift half cycle, EN */
    REG32(FCR) = 0x1fu;
    REG32(DLR) = 2u;
    REG32(CCR) = 0x0500019fu;                     /* indirect read: 9F, 1-line data */
    uint32_t id = 0;
    for (unsigned i = 0; i < 3; ++i) {
        uint32_t n = 0;
        while (!(REG32(SR) & 6u) && ++n < 1000000u) { }
        id |= (uint32_t)DR8 << (8u * i);
    }
    if (!wait_clear(1u << 5)) return 0;
    if ((id & 0xffu) != 0xefu || ((id >> 16) & 0xffu) != 0x15u) return 0;
    REG32(FCR) = 0x1fu;
    /* Memory-mapped: FMODE 11, DMODE 1-line, 8 dummy, 24-bit address 1-line,
       instruction 1-line, 0B. */
    REG32(CCR) = (3u << 26) | (1u << 24) | (8u << 18) | (2u << 12) | (1u << 10) | (1u << 8) | 0x0bu;
    __asm volatile ("dsb sy\n\tisb sy" ::: "memory");
    return id;
}

/* ---- writing (window-guarded) ---- */

#define DR32 (*(volatile uint32_t *)(uintptr_t)(QSPI + 0x20u))
#define MAPPED_CCR ((3u << 26) | (1u << 24) | (8u << 18) | (2u << 12) | (1u << 10) | (1u << 8) | 0x0bu)

static void leave_mapped(void)
{
    REG32(CR) |= 1u << 1;                          /* ABORT */
    for (uint32_t n = 0; n < 1000000u && (REG32(CR) & (1u << 1)); ++n) { }
    wait_clear(1u << 5);
    REG32(FCR) = 0x1fu;
}

static void enter_mapped(void)
{
    wait_clear(1u << 5);
    REG32(FCR) = 0x1fu;
    REG32(CCR) = MAPPED_CCR;
    __asm volatile ("dsb sy\n\tisb sy" ::: "memory");
}

static void command(uint8_t op)                    /* instruction only */
{
    REG32(CCR) = (1u << 8) | op;
    wait_clear(1u << 5);
    REG32(FCR) = 0x1fu;
}

static uint8_t read_reg(uint8_t op)
{
    REG32(DLR) = 0;
    REG32(CCR) = (1u << 26) | (1u << 24) | (1u << 8) | op;   /* indirect read, 1 byte */
    for (uint32_t n = 0; n < 1000000u && !(REG32(SR) & 6u); ++n) { }
    uint8_t v = DR8;
    wait_clear(1u << 5);
    REG32(FCR) = 0x1fu;
    return v;
}

static int wait_ready(uint32_t max_cycles)
{
    uint32_t start = victor_cycles();
    while (read_reg(0x05) & 1u)                    /* BUSY */
        if (victor_cycles() - start > max_cycles) return 0;
    return 1;
}

static int write_enable(void)
{
    command(0x06);
    return (read_reg(0x05) & 2u) != 0;             /* WEL */
}

static int protected_(void)
{
    /* SR1 BP0-BP2/TB/SEC (bits 2-6) or SR2 CMP: any block protection means
       we do not know which region is locked; refuse rather than change it. */
    return (read_reg(0x05) & 0x7cu) || (read_reg(0x35) & 0x40u);
}

static void invalidate(uint32_t offset, uint32_t len)
{
    uint32_t a = (QSPI_MAPPED + offset) & ~31u, end = QSPI_MAPPED + offset + len;
    __asm volatile ("dsb sy" ::: "memory");
    for (; a < end; a += 32u) REG32(0xe000ef5cu) = a;   /* DCIMVAC */
    __asm volatile ("dsb sy\n\tisb sy" ::: "memory");
}

/* Lower write limit: QSPI_WRITE_MIN, unless a restore tool (and only
   examples/qspirestore) has unlocked the stock records with the key. */
static uint32_t write_min = QSPI_WRITE_MIN;

int qspi_unlock_stock_region(uint32_t key)
{
    if (key != QSPI_STOCK_UNLOCK_KEY) return 0;
    write_min = 0;
    return 1;
}

uint32_t qspi_status(void)
{
    leave_mapped();
    uint32_t v = read_reg(0x05) | ((uint32_t)read_reg(0x35) << 8) | ((uint32_t)read_reg(0x15) << 16);
    enter_mapped();
    return v;
}

int qspi_erase_sector(uint32_t offset)
{
    if (offset < write_min || offset >= QSPI_WRITE_END || (offset & (QSPI_SECTOR - 1u))) return 2;
    leave_mapped();
    int result = 0;
    if (protected_()) result = 2;
    else if (!write_enable()) result = 3;
    else {
        REG32(CCR) = (2u << 12) | (1u << 10) | (1u << 8) | 0x20u;   /* 24-bit address, no data */
        REG32(QSPI + 0x18u) = offset;                               /* AR starts the command */
        wait_clear(1u << 5);
        REG32(FCR) = 0x1fu;
        if (!wait_ready(400000000u)) result = 1;                    /* 1 s */
    }
    enter_mapped();
    invalidate(offset, QSPI_SECTOR);
    return result;
}

int qspi_program(uint32_t offset, const uint8_t *data, uint32_t len)
{
    if (offset < write_min || len > QSPI_WRITE_END - offset || offset + len > QSPI_WRITE_END) return 2;
    leave_mapped();
    int result = protected_() ? 2 : 0;
    uint32_t done = 0;
    while (!result && done < len) {
        uint32_t addr = offset + done, n = 256u - (addr & 255u);   /* stay within a page */
        if (n > len - done) n = len - done;
        if (!write_enable()) { result = 3; break; }
        REG32(DLR) = n - 1u;
        REG32(CCR) = (1u << 24) | (2u << 12) | (1u << 10) | (1u << 8) | 0x02u;  /* indirect write */
        REG32(QSPI + 0x18u) = addr;
        uint32_t t0 = victor_cycles();
        for (uint32_t i = 0; i < n && !result; ++i) {
            while (!(REG32(SR) & 4u))                               /* FTF: FIFO has room */
                if (victor_cycles() - t0 > 4000000u) { result = 1; break; }   /* 10 ms */
            DR8 = data[done + i];
        }
        if (result) { REG32(CR) |= 1u << 1; break; }               /* abort the transfer */
        wait_clear(1u << 5);
        REG32(FCR) = 0x1fu;
        if (!wait_ready(8000000u)) result = 1;                      /* 20 ms */
        done += n;
    }
    enter_mapped();
    invalidate(offset, len);
    return result;
}
