/* SPDX-License-Identifier: GPL-2.0-or-later */
/* An SL6806 image run from SRAM: everything from SL6806_LOAD_BASE; the
 * host loads the sections with data in them and starts reset_handler. */
#include "cpu.h"
#define YP4_DEV_LAYOUT_ONLY  /* the addresses, not the C declarations */
#include "dev-yp4.h"

ENTRY(reset_handler)
OUTPUT_FORMAT(elf32-littlearm)
OUTPUT_ARCH(arm)
STARTUP(target/arm/sl6806/crt0-sl6806.o)

MEMORY
{
    /* up to the dev block (dev-yp4.h), which the image never links into */
    SRAM (rwx) : ORIGIN = SL6806_LOAD_BASE,
                 LENGTH = YP4_DEV_BLOCK - SL6806_LOAD_BASE
}

SECTIONS
{
    /* VTOR needs the table aligned to a power of two >= its size (0x240) */
    .text : ALIGN(1024)
    {
        KEEP(*(.vectors.arm));
        KEEP(*(.vectors.platform));
        __text_start = .;
        *(.init*);
        *(.text*);
        *(.icode*);
        __text_end = .;
    } > SRAM

    .rodata :
    {
        *(.rodata*);
        *(.irodata*);
    } > SRAM

    .data :
    {
        *(.data*);
        *(.idata*);
    } > SRAM

    .bss (NOLOAD) :
    {
        _bssbegin = .;
        *(.bss*);
        *(.ibss*);
        *(COMMON);
        . = ALIGN(4);
        _bssend = .;
    } > SRAM

    .stack (NOLOAD) : ALIGN(8)
    {
        irqstackbegin = .;
        . += 0x800;
        irqstackend = .;
        stackbegin = .;
        . += 0x2000;
        stackend = .;
    } > SRAM

    .framebuffer (NOLOAD) : ALIGN(4)
    {
        *(.framebuffer);
    } > SRAM
}

EXTERN(__vectors_arm);
EXTERN(__vectors_platform);
