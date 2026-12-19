/* Startup for RAM-run development images (see dev.ld). Entered from ROM DFU,
 * so undo what the ROM may have left running before calling main(); then
 * enable the I-cache (the D-cache stays off, so DMA buffers need no cache
 * maintenance). Any
 * fault, or main() returning, requests DFU through the development loader. */
.syntax unified
.cpu cortex-m7
.thumb

.section .vectors,"a",%progbits
.word __stack_top
.word dev_reset
.rept 14
.word dev_fault
.endr

.section .text,"ax",%progbits
.global dev_reset
.thumb_func
dev_reset:
    cpsid i
    ldr r0, =__stack_top
    msr msp, r0
    /* The ROM DFU bootloader jumps here with the D-cache enabled and dirty
       lines of its own; cleaning them raised an imprecise bus fault, and
       our writes were lost at reset. Disable it and
       invalidate without cleaning. The original CCR is kept in r7. */
    ldr r0, =0xe000ed14          /* CCR */
    ldr r7, [r0]
    bic r1, r7, #(1 << 16)       /* DC off */
    dsb sy
    str r1, [r0]
    dsb sy
    isb sy
    ldr r0, =0xe000ed84          /* CSSELR = L1 D-cache */
    movs r1, #0
    str r1, [r0]
    dsb sy
    ldr r0, =0xe000ed80          /* CCSIDR */
    ldr r1, [r0]
    ubfx r2, r1, #13, #15        /* sets - 1 */
    ubfx r3, r1, #3, #10         /* ways - 1 */
    ldr r0, =0xe000ef60          /* DCISW: invalidate by set/way */
5:  mov r4, r3                   /* way */
6:  lsl r5, r4, #30
    orr r5, r5, r2, lsl #5
    str r5, [r0]
    subs r4, r4, #1
    bpl 6b
    subs r2, r2, #1
    bpl 5b
    dsb sy
    isb sy
    ldr r0, =0xe000e010          /* SysTick off */
    movs r1, #0
    str r1, [r0]
    /* A preceding loader can leave system exceptions pending. Disabling
       SysTick and clearing the NVIC does not clear pending SysTick/PendSV;
       they would otherwise run as soon as interrupts are enabled below. */
    ldr r0, =0xe000ed04          /* ICSR */
    ldr r1, =0x0a000000          /* PENDSVCLR | PENDSTCLR */
    str r1, [r0]
    dsb sy
    isb sy
    ldr r0, =0xe000e180          /* NVIC: disable and unpend all */
    ldr r2, =0xe000e280
    mvn r1, #0
    movs r3, #8
1:  str r1, [r0], #4
    str r1, [r2], #4
    subs r3, r3, #1
    bne 1b
    ldr r0, =0xe000ed08          /* VTOR */
    ldr r1, =0x24040000
    str r1, [r0]
    ldr r0, =0xe000ef50          /* ICIALLU: invalidate I-cache, then enable it */
    movs r1, #0
    str r1, [r0]
    dsb sy
    isb sy
    ldr r0, =0xe000ed14          /* CCR.IC */
    ldr r1, [r0]
    orr r1, r1, #(1 << 17)
    str r1, [r0]
    ldr r0, =0xe000ed88          /* CPACR: full access to CP10/CP11 (FPU) */
    ldr r1, [r0]
    orr r1, r1, #(0xf << 20)
    str r1, [r0]
    dsb sy
    isb sy
    ldr r0, =__bss_start
    ldr r1, =__bss_end
    movs r2, #0
2:  cmp r0, r1
    bhs 3f
    str r2, [r0], #4
    b 2b
3:  ldr r0, =victor_rom_ccr
    str r7, [r0]
    bl victor_memory_init
    cpsie i
    bl main
    bl victor_request_dfu
4:  b 4b

.thumb_func
dev_fault:
    tst lr, #4                   /* which stack holds the exception frame */
    ite eq
    mrseq r0, msp
    mrsne r0, psp
    movs r1, #1
    b victor_crash
