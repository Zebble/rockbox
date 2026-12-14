/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef FLASH_SL6806_H
#define FLASH_SL6806_H
#include <stdbool.h>

/* Quad reads at 48 MHz for the flash window (from PLL1 at its current
 * rate); from SRAM at reset */
void sl6806_flash_fast(void);
/* Back to the ROM's single-line, crystal-clocked state; from SRAM */
void sl6806_flash_rom_state(void);
/* The block in front of the window (LIKELY a read cache) on or off; from
 * SRAM */
void sl6806_flash_cache(bool on);

#endif
