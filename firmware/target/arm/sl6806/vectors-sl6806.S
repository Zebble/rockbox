/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SL6806 interrupt vectors after the 16 Cortex-M exceptions. The ROM's
 * own table is 0x240 bytes (16 + 128 entries). A driver's handler is a
 * weak alias of UIE (system-arm-micro.c) until a driver defines it. */
#include "config.h"

    .syntax unified
    .text
    .section .vectors.platform,"ax",%progbits
    .global __vectors_platform
__vectors_platform:
    .rept 26
    .word   UIE
    .endr
    .word   sl6806_bt_irq           /* IRQ 26: Bluetooth core */
    .rept 3
    .word   UIE
    .endr
    .word   sl6806_codec_irq        /* IRQ 30: audio codec */
    .rept 10
    .word   UIE
    .endr
    .word   sl6806_usb_irq          /* IRQ 41: USB controller */
    .word   sl6806_usb_dma_irq      /* IRQ 42: its DMA */
    .rept 13
    .word   UIE
    .endr
    .word   sl6806_bt_sched_irq     /* IRQ 56: Bluetooth scheduler (software) */
    .rept 71
    .word   UIE
    .endr
