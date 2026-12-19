/* I2C1 on PB6 SCL / PB7 SDA (AF4, open drain, external pull-ups), TIMINGR
 * 0x009034B6 as stock (~400 kHz from 100 MHz PCLK1). Random reads: address
 * write (2 bytes, no data, no STOP) then repeated-START read with AUTOEND. */
#include "eeprom.h"
#include "victor_dev.h"

#define RCC 0x58024400u
#define GPIOB 0x58020400u
#define I2C1 0x40005400u
#define CR1 (I2C1 + 0x00u)
#define CR2 (I2C1 + 0x04u)
#define TIMINGR (I2C1 + 0x10u)
#define ISR (I2C1 + 0x18u)
#define ICR (I2C1 + 0x1cu)
#define RXDR (I2C1 + 0x24u)
#define TXDR (I2C1 + 0x28u)
#define DEVICE 0xa0u

void eeprom_init(void)
{
    REG32(RCC + 0xe0u) |= 1u << 1;                    /* GPIOB */
    REG32(RCC + 0xe8u) |= 1u << 21;                   /* I2C1 */
    (void)REG32(RCC + 0xe8u);
    for (unsigned pin = 6; pin <= 7; ++pin) {
        REG32(GPIOB + 0x20u) = (REG32(GPIOB + 0x20u) & ~(15u << (pin * 4u))) | (4u << (pin * 4u));
        REG32(GPIOB + 0x04u) |= 1u << pin;            /* open drain */
        REG32(GPIOB + 0x0cu) &= ~(3u << (2u * pin));
        REG32(GPIOB) = (REG32(GPIOB) & ~(3u << (2u * pin))) | (2u << (2u * pin));
    }
    REG32(CR1) = 0;
    REG32(TIMINGR) = 0x009034b6u;
    REG32(CR1) = 1u;                                  /* PE */
}

static int wait_flag(uint32_t mask)
{
    for (uint32_t n = 0; n < 2000000u; ++n) {
        uint32_t isr = REG32(ISR);
        if (isr & (1u << 4)) {                        /* NACKF */
            REG32(ICR) = (1u << 4) | (1u << 5);
            for (uint32_t m = 0; m < 2000000u && !(REG32(ISR) & (1u << 5)); ++m) { }
            REG32(ICR) = 1u << 5;
            return 2;
        }
        if (isr & mask) return 0;
    }
    return 1;
}

int eeprom_read(uint16_t addr, uint8_t *dst, unsigned len)
{
    while (len) {
        unsigned n = len > 255u ? 255u : len;
        REG32(CR2) = DEVICE | (2u << 16) | (1u << 13); /* write 2 address bytes, START */
        int err;
        if ((err = wait_flag(1u << 1))) return err;  /* TXIS */
        REG32(TXDR) = addr >> 8;
        if ((err = wait_flag(1u << 1))) return err;
        REG32(TXDR) = addr & 0xffu;
        if ((err = wait_flag(1u << 6))) return err;  /* TC */
        REG32(CR2) = DEVICE | (n << 16) | (1u << 10) | (1u << 25) | (1u << 13); /* read, AUTOEND, START */
        for (unsigned i = 0; i < n; ++i) {
            if ((err = wait_flag(1u << 2))) return err; /* RXNE */
            dst[i] = (uint8_t)REG32(RXDR);
        }
        if ((err = wait_flag(1u << 5))) return err;  /* STOPF */
        REG32(ICR) = 1u << 5;
        addr = (uint16_t)(addr + n);
        dst += n;
        len -= n;
    }
    return 0;
}

/* Wait for the internal write cycle: the chip NACKs its address until done. */
static int ack_poll(void)
{
    for (unsigned tries = 0; tries < 200; ++tries) {
        REG32(CR2) = DEVICE | (1u << 25) | (1u << 13);   /* 0 bytes, AUTOEND, START */
        int err = wait_flag(1u << 5);                    /* STOPF (or NACK -> 2) */
        if (err == 0) { REG32(ICR) = 1u << 5; return 0; }
        if (err != 2) return err;
        for (volatile uint32_t d = 0; d < 20000u; ++d) { }  /* ~50 us */
    }
    return 1;
}

static int write_pages(uint16_t addr, const uint8_t *src, unsigned len)
{
    while (len) {
        unsigned n = 64u - (addr & 63u);              /* stay within one page */
        if (n > len) n = len;
        REG32(ISR) = 1u;                              /* flush TXDR (a NACKed byte can linger) */
        REG32(CR2) = DEVICE | ((n + 2u) << 16) | (1u << 25) | (1u << 13); /* write, AUTOEND */
        int err;
        if ((err = wait_flag(1u << 1))) return err;
        REG32(TXDR) = addr >> 8;
        if ((err = wait_flag(1u << 1))) return err;
        REG32(TXDR) = addr & 0xffu;
        for (unsigned i = 0; i < n; ++i) {
            if ((err = wait_flag(1u << 1))) return err;
            REG32(TXDR) = src[i];
        }
        if ((err = wait_flag(1u << 5))) return err;   /* STOPF: write cycle begins */
        REG32(ICR) = 1u << 5;
        if ((err = ack_poll())) return err;
        addr = (uint16_t)(addr + n);
        src += n;
        len -= n;
    }
    return 0;
}

int eeprom_write(uint16_t addr, const uint8_t *src, unsigned len)
{
    if (addr < EEPROM_WRITE_MIN || (uint32_t)addr + len > EEPROM_WRITE_END) return 3;
    return write_pages(addr, src, len);
}

/* The Behringer bootloader reads this byte at power-on: 0xAA enters its
   USB updater (and the bootloader clears it). The stock app's "update"
   SysEx sets it the same way before resetting. */
#define UPDATER_FLAG 0x7fc0u

int eeprom_request_updater(void)
{
    const uint8_t aa = 0xaau;
    uint8_t check = 0;
    int err = write_pages(UPDATER_FLAG, &aa, 1);
    if (!err) err = eeprom_read(UPDATER_FLAG, &check, 1);
    return err ? err : check == aa ? 0 : 4;
}
