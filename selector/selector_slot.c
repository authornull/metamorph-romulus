/* Stock-loader second-stage custom-slot validation and copy. */
#include <stdint.h>
#include "qspi.h"
#define REG32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define RCC 0x58024400u
#define IMAGE (QSPI_MAPPED + 0x180000u)
#define LOAD 0x24040000u
#define MAX_APP 0x30000u

static void release_qspi(void)
{
    REG32(0x52005000u) |= 1u << 1;
    for (int i = 0; i < 100000 && (REG32(0x52005000u) & 2u); ++i) { }
    REG32(RCC + 0x7cu) |= 1u << 14;
    REG32(RCC + 0x7cu) &= ~(1u << 14);
    REG32(RCC + 0xd4u) &= ~(1u << 14);
}

int selector_load(void)
{
    int valid = 0;
    if (!qspi_init_mapped()) { release_qspi(); return 0; }
    /* The original loader may have left cached external-flash lines. */
    for (uint32_t a = IMAGE; a < IMAGE + MAX_APP + 32u; a += 32u) REG32(0xe000ef5cu) = a;
    __asm volatile ("dsb sy\n\tisb sy" ::: "memory");
    const volatile uint32_t *h = (const volatile uint32_t *)IMAGE;
    uint32_t len = h[2];
    if (h[0] == 0x57464d56u && h[1] == 1u && h[4] == LOAD && len >= 8u && len <= MAX_APP) {
        const volatile uint8_t *src = (const volatile uint8_t *)(IMAGE + 32u);
        volatile uint8_t *dst = (volatile uint8_t *)LOAD;
        uint32_t crc = 0xffffffffu;
        for (uint32_t i = 0; i < len; ++i) {
            uint8_t b = src[i];
            dst[i] = b;
            crc ^= b;
            for (unsigned k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
        }
        uint32_t sp = *(volatile uint32_t *)LOAD, reset = *(volatile uint32_t *)(LOAD + 4u);
        valid = ~crc == h[3] && sp == LOAD && (reset & 1u) &&
                (reset & ~1u) >= LOAD && (reset & ~1u) < LOAD + len;
        if (valid) {
            for (uint32_t a = LOAD; a < LOAD + len; a += 32u) REG32(0xe000ef68u) = a;
            __asm volatile ("dsb sy" ::: "memory");
            REG32(0xe000ef50u) = 0;
            __asm volatile ("dsb sy\n\tisb sy" ::: "memory");
        }
    }
    release_qspi();
    return valid;
}
