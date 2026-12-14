/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SL6806 interrupt vectors after the 16 Cortex-M exceptions. The ROM's
 * own table is 0x240 bytes (16 + 128 entries); no driver takes an IRQ yet,
 * so all 128 go to UIE. */
#include "config.h"

    .syntax unified
    .text
    .section .vectors.platform,"ax",%progbits
    .global __vectors_platform
__vectors_platform:
    .rept 128
    .word   UIE
    .endr
