/* RAM-run development image. The ROM DFU bootloader occupies low AXI SRAM
 * (its MSP is 0x240044b0), so the downloaded image lives in the upper
 * 256 KiB; the upper 64 KiB is reserved for overlays and the crash record.
 * Once the image runs, the ROM is gone: .bss and the stack use the
 * lower 256 KiB, cleared by dev_start.S. */
ENTRY(dev_reset)
MEMORY {
    IMAGE (rwx) : ORIGIN = 0x24040000, LENGTH = 192K  /* 0x24070000..0x2407fbff reserved for model overlays */
    LOW (rw)    : ORIGIN = 0x24000000, LENGTH = 256K
    DMARAM (rw) : ORIGIN = 0x30000000, LENGTH = 128K   /* SRAM1, MPU non-cacheable */
    SRAM2 (rw)  : ORIGIN = 0x30020000, LENGTH = 128K   /* cacheable, CPU buffers, not cleared */
    DTCM (rw)   : ORIGIN = 0x20000000, LENGTH = 128K   /* CPU-only (no DMA), not cleared */
    SRAM4 (rw)  : ORIGIN = 0x38000000, LENGTH = 64K    /* D3 SRAM4, cacheable, not cleared */
}
SECTIONS {
    .vectors : { KEEP(*(.vectors)) KEEP(*(.vectors_irq)) } > IMAGE
    .text : { *(.text*) *(.rodata*) . = ALIGN(4); } > IMAGE
    .data : { *(.data*) . = ALIGN(4); } > IMAGE
    .bss (NOLOAD) : { __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; } > LOW
    .dma (NOLOAD) : { *(.dma*) } > DMARAM
    .sram2 (NOLOAD) : { *(.sram2*) } > SRAM2
    .dtcm (NOLOAD) : { *(.dtcm*) } > DTCM
    .sram4 (NOLOAD) : { *(.sram4*) } > SRAM4
    __stack_top = ORIGIN(LOW) + LENGTH(LOW);
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.attributes) *(.comment) }
}
