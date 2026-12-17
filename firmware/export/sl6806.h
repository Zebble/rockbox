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

/* Serial flash controller (SFC); the window maps flash offset X at
 * 0xc00000 + X while SFC_WINDOW_ON is set */
#define SL6806_SFC_STATUS  0x3000000c   /* bit 1: command done, write 1 to clear */
#define SL6806_SFC_DONE    (1u << 1)
#define SL6806_SFC_CMD     0x30000010   /* command word; bit 31 starts it */
#define SL6806_SFC_LEN     0x30000014   /* data bytes - 1 */
#define SL6806_SFC_ADDR    0x30000018   /* flash address */
#define SL6806_SFC_BUF     0x3000001c   /* SRAM data buffer */
#define SL6806_SFC_WINDOW  0x30000020   /* window read command word */
#define SL6806_SFC_WINDOW_ON (1u << 25)
#define SL6806_SFC_READ_QUAD 0x00a6bdebu /* 0xeb, 4 lines, 6 dummy cycles */
#define SL6806_SFC_READ_SINGLE 0x00a09503u /* 0x03, 1 line: the ROM init's */
#define SL6806_SFC_TIMING  0x30000024   /* [6:4]: window = 128 KiB << n */
#define SL6806_SFC_WINDOW_4M 0x50       /* stock firmware's; 0x30 = 1 MiB
                                           (measured) */
#define SL6806_CLK_SFC     0x400800a0   /* bit 0 on, [5:4] source, [11:8] divider - 1 */
#define SL6806_CLK_SFC_ON  (1u << 0)
#define SL6806_CLK_SFC_SRC (3u << 4)
#define SL6806_CLK_SFC_SRC_PLL1 (3u << 4) /* PLL1: 192 MHz in ROM USB, 384
                                           after the stock bootloader */
#define SL6806_CLK_SFC_DIV (0xfu << 8)
/* Block in front of the flash window, set up by stock late in its init;
 * LIKELY a 4 KiB read cache (docs/yp4/hardware.md, Flash cache) */
#define SL6806_XCACHE_CTRL 0x30000800   /* = 1: written last before enabling */
#define SL6806_XCACHE_CFG  0x30000804   /* bit 0 on, 28:20 size/8 - 1 */
#define SL6806_XCACHE_SIZE 0x1ff00000u  /* 4 KiB */
#define SL6806_XCACHE_ON   (1u << 0)
#define SL6806_SFC_HZ      48000000     /* 64 MHz misreads (measured) */
#define SL6806_SFC_ROM_DIV 2            /* the ROM init's: crystal / 2 = 12 MHz */

/* Clock control */
#define SL6806_PLL1        0x40080000   /* f = 48 MHz * M / N: [15:8] M, [3:0] N */
#define SL6806_CLK_PLL_DIV 0x40080030   /* [4:6] clock enables, bit 5 = clock 8
                                           (the LCDC's source); 0x70 in ROM USB */
#define SL6806_CLK_CORE    0x40080040   /* clock 3 (core root): [1:0] source
                                           (1 = PLL1), [5:2] divider - 1,
                                           [11:6] fraction, bit 31 busy;
                                           clock 4 (CPU0): [14:12] divider - 1,
                                           bit 30 busy */
#define SL6806_CLK_CORE_DIV (0x3ffu << 2) /* clock 3 divider and fraction */
#define SL6806_CLK_CORE_BUSY (1u << 31)
#define SL6806_MEM_TIMING  0x40000004   /* level 1 (192 MHz): bytes 0/2 = 0x83,
                                           bytes 1/3 [2:0] = 4 */
#define SL6806_MEM_TIMING2 0x40000008   /* level 1: [4:0] = 0x13 */
#define SL6806_CLK_ENA_70  0x40080070   /* clock gate pairs: 0x70/0x74/0x78 set */
#define SL6806_CLK_ENA_60  0x40080060   /* first, then 0x60/0x64/0x68 */
#define SL6806_CLK_LCD_A   0x40080064   /* bit 15: LCDC (GUESS: gate) */
#define SL6806_CLK_LCD_B   0x40080074   /* bit 15: LCDC (GUESS: reset) */
#define SL6806_CLK_LCD_BIT (1u << 15)
#define SL6806_CLK_SEL_3F  0x4008010c   /* LCDC clock: bit 0 on, bit 4 source 8,
                                           [11:8] divider - 1 */

#define SL6806_CLK_ADC_A   0x40080078   /* bit 20: ADC, set first */
#define SL6806_CLK_ADC_B   0x40080068   /* bit 20: ADC, set second, reads 1 when on */
#define SL6806_CLK_ADC_BIT (1u << 20)

/* ADC (hardware.md, Keys): 12-bit samples, converting continuously */
#define SL6806_ADC         0x40096000
#define SL6806_ADC_CTRL    (SL6806_ADC + 0x00)  /* bit 31 on, bit n channel n */
#define SL6806_ADC_CTRL_ON 0x80180000u
#define SL6806_ADC_RUN     (SL6806_ADC + 0x04)
#define SL6806_ADC_RUN_ON  0x0002a800u
#define SL6806_ADC_0C      (SL6806_ADC + 0x0c)  /* bit n per channel (meaning unknown) */
#define SL6806_ADC_MODE(ch) (SL6806_ADC + ((ch) < 8 ? 0x10 : 0x18))  /* 4 bits a channel */
#define SL6806_ADC_MODE_SHIFT(ch) (((ch) & 7) * 4)
#define SL6806_ADC_MODE_KEYS 0xeu
#define SL6806_ADC_CFG(ch)  (SL6806_ADC + 0x20 + (ch) * 0x10)
#define SL6806_ADC_CFG_KEYS 0x0fff33a0u
#define SL6806_ADC_DATA(ch) (SL6806_ADC + 0x24 + (ch) * 0x10)

/* PMU bridge (the SL6801's command protocol): write CMD (READ/WRITE | index
 * << 8), read it back, OR in START; START reads set while busy */
#define SL6806_PMU_CMD     0x400f7104
#define SL6806_PMU_WDATA   0x400f7108
#define SL6806_PMU_RDATA   0x400f710c
#define SL6806_PMU_STATUS  0x400f7110
#define SL6806_PMU_CMD_WRITE 0x40000060u
#define SL6806_PMU_CMD_READ  0x40000061u
#define SL6806_PMU_START   0x80000000u
#define SL6806_PMU_STATUS_ERROR 0xf000u

/* General DMA (hardware.md, LCD DMA): 8 channels of 0x40 bytes, channel n
 * raises IRQ 60 + n; clock gate id 0x21 */
#define SL6806_CLK_DMA_A   0x40080074   /* bit 1: set first */
#define SL6806_CLK_DMA_B   0x40080064   /* bit 1: set second, reads 1 when on */
#define SL6806_CLK_DMA_BIT (1u << 1)
#define SL6806_DMA(ch)          (0x40001000 + 0x40 * (ch))
#define SL6806_DMA_CONTROL(ch)  (SL6806_DMA(ch) + 0x00)
#define SL6806_DMA_SOURCE(ch)   (SL6806_DMA(ch) + 0x04)
#define SL6806_DMA_DEST(ch)     (SL6806_DMA(ch) + 0x08)
#define SL6806_DMA_COUNT(ch)    (SL6806_DMA(ch) + 0x0c)  /* [17:0] bytes, top byte bursts */
#define SL6806_DMA_INTMASK(ch)  (SL6806_DMA(ch) + 0x20)
#define SL6806_DMA_STATUS(ch)   (SL6806_DMA(ch) + 0x24)  /* write 1 to clear */
#define SL6806_DMA_CONTROL_ENABLE (1u << 30)
#define SL6806_DMA_CONTROL_HOLD   (1u << 29)              /* LIKELY pause */
#define SL6806_DMA_CONFIG_MASK    0x633bf3bfu
#define SL6806_DMA_COUNT_BYTES_MASK 0x3ffffu
#define SL6806_DMA_COUNT_TOP_MASK 0xff000000u
#define SL6806_DMA_STATUS_DONE    (1u << 1)
/* The LCD's channel: memory (16-bit, incrementing) to request 9 (32-bit,
 * fixed) */
#define SL6806_DMA_LCD_CHANNEL  0
#define SL6806_DMA_LCD_CONFIG   0x002091a0u
#define SL6806_DMA_LCD_COUNT_TOP 0x73000000u
#define SL6806_DMA_LCD_INTMASK  0x00080002u
#define SL6806_DMA_LCD_CHUNK    0x10000u     /* bytes; a multiple of 8 */

/* LCD controller (the SL6801's register layout) */
#define SL6806_LCDC        0x400d9000

/* USB (usb-facts): the SL6801's MUSB core at the same place. Byte
 * registers; the +0x3xx vendor words are the SL6806's own. */
#define USB_BASE           0x40040000
#define USB_REG_POWER      0x01
#define USB_POWER_HSEN     0x20u        /* high speed allowed */
#define USB_POWER_SOFTCONN 0x40u        /* the pull-up: the host sees us */
#define USB_DMA_CTRL0      0x204
#define USB_PHY_310        0x40040310   /* bit 0: device role (LIKELY) */
#define USB_PHY_314        0x40040314   /* bit 0: set at connect */
#define USB_PHY_324        0x40040324   /* bit 1: power-down (LIKELY) */
#define USB_PHY_334        0x40040334   /* bit 0: set at connect, first */
#define USB_PHY_344        0x40040344   /* bits 1:0: power-down (LIKELY) */
#define USB_FIFO_TAIL_READ32            /* 1-3 byte tails: one word read */
#define SL6806_USB_IRQ     41
#define SL6806_USB_DMA_IRQ 42
#define SL6806_CLK_USB_A   0x40080074   /* gate 0x23: set first */
#define SL6806_CLK_USB_B   0x40080064   /* set second, reads 1 when on */
#define SL6806_CLK_USB_BIT (1u << 3)
#define SL6806_CLK_USB_HS  0x4008001c   /* clock 0x47, from the crystal */
#define SL6806_CLK_USB_HS_ON (1u << 16)
#define SL6806_SYS_00      0x40000000
#define SL6806_SYS_00_USB  0x45u        /* bits 0, 2, 6: clear on this PHY
                                           branch */

/* Watchdog (system-facts Q1): start = RUN 0, ENABLE |= 1, CONFIG, RUN =
 * code << 4 | 1, CAL if non-zero; stop = RUN 0; feed = FEED_KEY to FEED.
 * Config 0x2001 resets the chip on expiry, 0x2004 pends IRQ 0 only
 * (MEASURED). CAL = (AON+0x84 << 8 & 0x1ffff00) | (AON+0x88 & 0xff) */
#define SL6806_WDT_ENABLE  0x40083000
#define SL6806_WDT_ACK     0x40083004   /* 1: clears the expiry, ~10 ms */
#define SL6806_WDT_FEED    0x40083010
#define SL6806_WDT_CONFIG  0x40083014
#define SL6806_WDT_RUN     0x40083018
#define SL6806_WDT_CAL     0x4008301c
#define SL6806_WDT_FEED_KEY 0x28000001u
#define SL6806_WDT_RESET    0x2001u
#define SL6806_WDT_IRQ_ONLY 0x2004u
#define SL6806_WDT_IRQ      0
#define SL6806_AON_84      0x400f7084
#define SL6806_AON_88      0x400f7088

/* Cortex-M system registers */
#define SL6806_NVIC_ISPR0  0xe000e200
#define SL6806_NVIC_ISER0  0xe000e100
#define SL6806_NVIC_ICER0  0xe000e180
#define SL6806_NVIC_ICPR0  0xe000e280
#define SL6806_NVIC_IPR(irq) (0xe000e400 + (irq))   /* bytes */
#define SL6806_SCB_ICSR    0xe000ed04   /* bit 25 PENDSTCLR, bit 27 PENDSVCLR */
#define SL6806_SCB_VTOR    0xe000ed08
#define SL6806_SCB_SHPR_SYSTICK 0xe000ed23 /* SysTick priority, a byte */
#define SL6806_SCB_CFSR    0xe000ed28   /* configurable fault status */
#define SL6806_SCB_HFSR    0xe000ed2c   /* hard fault status */
#define SL6806_SCB_MMFAR   0xe000ed34
#define SL6806_SCB_BFAR    0xe000ed38
#define SL6806_FPCCR       0xe000ef34   /* bit 0 LSPACT: lazy FP state pending */
#define SL6806_SYST_CSR    0xe000e010
#define SL6806_SYST_RVR    0xe000e014
#define SL6806_SYST_CVR    0xe000e018

#endif
