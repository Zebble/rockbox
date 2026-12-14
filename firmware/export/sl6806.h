/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SmartLink SL6806: addresses and fields the YP4 port uses. Each is in
 * docs/yp4/hardware.md with its evidence; GUESS marks what is inferred. */
#ifndef SL6806_H
#define SL6806_H

/* No data cache: word alignment is enough for DMA buffers. */
#define CACHEALIGN_BITS 2
#define CACHEALIGN_SIZE 4

/* SRAM: 1 MiB. The boot ROM's USB download mode uses up to 0x806000 and
 * the host payload up to 0x808040; a build loads at 0x810000. */
#define SL6806_SRAM_BASE   0x00800000
#define SL6806_SRAM_SIZE   0x00100000
#define SL6806_LOAD_BASE   0x00810000

/* 1 MHz free-running counter (measured in ROM USB), low and high words */
#define SL6806_COUNTER_LO  0x40082104
#define SL6806_COUNTER_HI  0x40082108

/* Pads: six banks; 4 bits of mux per pad, 2 bits each of drive and pulls. */
#define SL6806_GPIO_BANK0  0x40081000
#define SL6806_GPIO_BANK1  0x40081040
#define SL6806_GPIO_BANK2  0x400f6080
#define SL6806_GPIO_BANK3  0x400810c0
#define SL6806_GPIO_BANK4  0x40081100
#define SL6806_GPIO_BANK5  0x400f6000
#define SL6806_GPIO_MUX(b, pin)   ((b) + 0x00 + ((pin) >> 3) * 4)
#define SL6806_GPIO_INPUT(b)      ((b) + 0x10)
#define SL6806_GPIO_DRIVE(b, pin) ((b) + 0x14 + ((pin) >> 4) * 4)
#define SL6806_GPIO_PULLA(b, pin) ((b) + 0x24 + ((pin) >> 4) * 4)
#define SL6806_GPIO_PULLB(b, pin) ((b) + 0x2c + ((pin) >> 4) * 4)
#define SL6806_GPIO_SET(b)        ((b) + 0x34)
#define SL6806_GPIO_CLR(b)        ((b) + 0x38)
#define SL6806_MUX_GPIO_IN  0
#define SL6806_MUX_GPIO_OUT 1
#define SL6806_MUX_ANALOG   0xf

/* Clock control */
#define SL6806_CLK_LCD_A   0x40080064   /* bit 15: LCDC (GUESS: gate) */
#define SL6806_CLK_LCD_B   0x40080074   /* bit 15: LCDC (GUESS: reset) */
#define SL6806_CLK_LCD_BIT (1u << 15)
#define SL6806_CLK_SEL_3F  0x4008010c   /* LCDC clock: bit 0 on, bit 4 source 8,
                                           [11:8] divider - 1 */

/* LCD controller (the SL6801's register layout) */
#define SL6806_LCDC        0x400d9000

/* Cortex-M system registers */
#define SL6806_NVIC_ICER0  0xe000e180
#define SL6806_NVIC_ICPR0  0xe000e280
#define SL6806_SCB_VTOR    0xe000ed08
#define SL6806_SYST_CSR    0xe000e010
#define SL6806_SYST_RVR    0xe000e014
#define SL6806_SYST_CVR    0xe000e018

#endif
