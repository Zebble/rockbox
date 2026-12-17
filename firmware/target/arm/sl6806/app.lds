/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The main build: code and constants run from the flash window at
 * YP4_CODE_FLASH_BASE (config/yp4.h); data, hot code (ICODE_ATTR), stacks,
 * the audio buffer and the shared codec/plugin arena in SRAM from
 * SL6806_LOAD_BASE up to YP4_MODULE_END. The host writes the flash part and
 * loads the SRAM sections with data in them, then starts reset_handler with
 * the window on. */
#include "cpu.h"
#define YP4_DEV_LAYOUT_ONLY  /* the addresses, not the C declarations */
#include "dev-yp4.h"

#ifdef HAVE_EXACT_MODULE_API
#include "module_build_id.lds"
#endif

ENTRY(reset_handler)
OUTPUT_FORMAT(elf32-littlearm)
OUTPUT_ARCH(arm)
STARTUP(target/arm/sl6806/crt0-sl6806.o)

#define ARENA_BASE YP4_MODULE_BASE

MEMORY
{
    FLASH (rx) : ORIGIN = YP4_CODE_FLASH_BASE,
                 LENGTH = YP4_CODE_FLASH_END - YP4_CODE_FLASH_BASE
    SRAM (rwx) : ORIGIN = SL6806_LOAD_BASE, LENGTH = ARENA_BASE - SL6806_LOAD_BASE
}

/* One segment per area, none holding the ELF headers */
PHDRS
{
    flash PT_LOAD;
    sram PT_LOAD;
}

SECTIONS
{
    /* VTOR needs the table aligned to a power of two >= its size (0x240) */
    .text : ALIGN(1024)
    {
        loadaddress = .;
        KEEP(*(.vectors.arm));
        KEEP(*(.vectors.platform));
        __text_start = .;
        *(.text*);
        __text_end = .;
    } > FLASH :flash

    .rodata :
    {
        *(.rodata*);
    } > FLASH :flash

    /* SRAM, loaded by the host as it is linked */
    .data : ALIGN(4)
    {
        __sram_code_start = .;
        *(.init*);      /* reset_handler: opens the window first (crt0) */
        *(.icode*);
        __sram_code_end = .;
        *(.irodata*);
        *(.data*);
        *(.idata*);
    } > SRAM :sram

    .bss (NOLOAD) :
    {
        _bssbegin = .;
        *(.bss*);
        *(.ibss*);
        *(COMMON);
        . = ALIGN(4);
        _bssend = .;
    } > SRAM :sram

    .stack (NOLOAD) : ALIGN(8)
    {
        irqstackbegin = .;
        . += 0x800;
        irqstackend = .;
        stackbegin = .;
        . += 0x2000;
        stackend = .;
    } > SRAM :sram

    .framebuffer (NOLOAD) : ALIGN(4)
    {
        *(.framebuffer);
    } > SRAM :sram

    audiobuffer = ALIGN(., 4);
    audiobufend = ARENA_BASE;
    codecbuf = ARENA_BASE;
    pluginbuf = ARENA_BASE;
}

ASSERT(audiobuffer <= audiobufend, "core exceeds SRAM budget");
#ifdef YP4_DEV
ASSERT(YP4_MODULE_BASE + CODEC_SIZE == YP4_DEV_BLOCK, "arena must end at the dev block");
#endif

EXTERN(__vectors_arm);
EXTERN(__vectors_platform);
