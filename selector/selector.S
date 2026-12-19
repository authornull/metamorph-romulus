/* Boot selector: the program record the Behringer loader starts.
 *
 * It is Behringer's V1.06 application with its first two vectors replaced and
 * this code appended. The V1.06 bytes are not part of this repository: they
 * are left as a placeholder here, and the flasher fills them in from the
 * user's own copy of Behringer's update file (see build.py).
 *
 * At power-on: X/MOD held = STM32 ROM DFU, SAVE held = the stock app,
 * neither = the custom app from QSPI 0x180000 if its header, CRC and vectors
 * check out (else the stock app). Interrupts stay masked across the custom
 * handoff; the custom startup enables them.
 *
 * Built with NO_STOCK, the placeholder stays empty (0xFF) and SAVE or a
 * missing app go to ROM DFU instead: a record with no Behringer code, for
 * firmware that needs no stock data (Romulus). Holding X/MOD + SAVE at
 * power-on is handled by the Behringer bootloader itself (its updater). */
.syntax unified
.cpu cortex-m7
.thumb
.section .vectors,"a",%progbits
.word 0x2407e000
.word selector_reset
.fill 0x12c48 - 8, 1, 0xff   /* V1.06 application bytes 8..0x12c47 */
.balign 4
.word 0x32534d56          /* VMS2 at app offset 0x12c48 / QSPI 0x12c58 */
.word 1
.section .text,"ax",%progbits
.global selector_reset
.thumb_func
selector_reset:
    cpsid i
    ldr r0, =0x580244e0
    ldr r8, [r0]
    orr r1, r8, #8
    str r1, [r0]
    ldr r0, =0x58020c00
    ldr r9, [r0]
    ldr r10, [r0, #12]
    ldr r1, =0x003c0000
    bic r2, r9, r1
    str r2, [r0]
    bic r2, r10, r1
    ldr r1, =0x00140000
    orrs r2, r1
    str r2, [r0, #12]
    movs r6, #0
    ldr r7, =4096
1:  ldr r1, [r0, #16]
    orrs r6, r1
    subs r7, #1
    bne 1b
    str r9, [r0]
    str r10, [r0, #12]
    ldr r0, =0x580244e0
    str r8, [r0]
    tst r6, #0x200
    beq enter_rom
    tst r6, #0x400
    beq boot_stock
    bl selector_load
    cbz r0, boot_stock
    ldr r6, =0x24040000
    b custom_jump_masked
boot_stock:
#ifdef NO_STOCK
    b enter_rom               /* no stock app in this record */
#else
    /* Restore the two pinned V1.06 vectors in RAM and hand off. */
    ldr r6, =0x24000000
    ldr r0, =0x24068bc0
    ldr r1, =0x24000391
    str r0, [r6]
    str r1, [r6, #4]
    ldr r0, =0xe000ef68
    str r6, [r0]
    dsb sy
    b jump_vectors
#endif
enter_rom:
    ldr r6, =0x1ff09800
jump_vectors:
    ldr r0, =0xe000ed08
    str r6, [r0]
    dsb sy
    isb sy
    ldr r0, [r6]
    ldr r1, [r6, #4]
    msr msp, r0
    cpsie i
    bx r1
custom_jump_masked:
    ldr r0, =0xe000ed08
    str r6, [r0]
    dsb sy
    isb sy
    ldr r0, [r6]
    ldr r1, [r6, #4]
    msr msp, r0
    bx r1
.ltorg
