/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SL6806 startup. Two ways in, both in thread mode on the MSP with
 * interrupts masked (PRIMASK): the host loads every section with data in it
 * through the ROM's USB download (arb yp4 run), or the stock bootloader
 * copies the SRAM part from the FIRM slot (arb yp4 install). Here: point VTOR at our table, zero .bss, fill the
 * stacks, MSP for handlers and PSP for threads, then main. */
#include "config.h"
#include "cpu.h"

    .syntax unified
    .text
    .section .init,"ax",%progbits

    .global reset_handler
    .type reset_handler, function
reset_handler:
    cpsid   i
    /* own stack first: the stock bootloader jumps here on its own stack,
     * which lies inside our .bss (xip-facts Q4) */
    ldr     r0, =irqstackend
    msr     msp, r0
#ifndef BOOTLOADER
    /* The main build's code is in flash: open the whole window and switch
     * it to quad reads before the first fetch from it, then turn on the
     * read cache in front of it (36x faster code, measured). This code and
     * both calls run from SRAM (app.lds: .init, .icode). */
    bl      sl6806_flash_fast
    movs    r0, #1
    bl      sl6806_flash_cache
#endif
    ldr     r0, =SL6806_SCB_VTOR
    ldr     r1, =__vectors_arm
    str     r1, [r0]
    dsb
    isb

    ldr     a1, =_bssbegin
    ldr     a2, =_bssend
    mov     a3, #0
    bl      area_fill

    ldr     a1, =stackbegin
    ldr     a2, =stackend
    ldr     a3, =0xdeadbeef
    bl      area_fill

    ldr     a1, =irqstackbegin
    ldr     a2, =irqstackend
    ldr     a3, =0xdeadbeef
    bl      area_fill

    ldr     r0, =irqstackend
    msr     msp, r0
    ldr     r0, =stackend
    msr     psp, r0
    mrs     r2, control
    orr     r2, #2
    msr     control, r2
    isb
    b       main

    .local area_fill
    .type area_fill, function
/* area_fill(uint32_t *dst, uint32_t *end, uint32_t value) */
area_fill:
    cmp     a2, a1
    strhi   a3, [a1], #4
    bhi     area_fill
    bx      lr
