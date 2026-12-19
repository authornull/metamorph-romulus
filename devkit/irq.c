/* Peripheral interrupt vectors (STM32H750: 150 lines), placed right after
 * the core vectors in dev_start.S. Unused lines record a crash and request DFU.
 * IRQ numbers: STM32H750 CMSIS header. */
#include "victor_dev.h"

void irq_default(void) { victor_crash(0, 2); }

#define HANDLER(name) void name(void) __attribute__((weak, alias("irq_default")))
HANDLER(DMA1_Stream0_IRQHandler);
HANDLER(DMA1_Stream1_IRQHandler);
HANDLER(OTG_FS_IRQHandler);

__attribute__((section(".vectors_irq"), used))
void (*const irq_vectors[150])(void) = {
    [0 ... 149] = irq_default,
    [11] = DMA1_Stream0_IRQHandler,
    [12] = DMA1_Stream1_IRQHandler,
    [101] = OTG_FS_IRQHandler,   /* USB2 OTG full-speed core */
};
