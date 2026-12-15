/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SL6806 flash window: quad reads at 48 MHz, set up at reset before the
 * first fetch from flash (crt0). Runs from SRAM and calls nothing outside
 * it. Facts and measurements: docs/yp4/hardware.md, Flash window.
 *
 * Starting state: single-line 0x03 reads on the 24 MHz crystal with the
 * window on, as the boot ROM's USB `init` (divider 2) or the stock
 * bootloader (divider 4) leaves it. PLL1 runs at 192 or 384 MHz. */
#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "cpu.h"
#include "system.h"
#include "flash-sl6806.h"

#define REG(a) (*(volatile uint32_t *)(a))

/* Controller command words (indirect commands, data through a RAM buffer) */
#define CMD_RDSR1 0x00e08505u   /* read status 1, 1 byte */
#define CMD_RDSR2 0x00e08535u   /* read status 2, 1 byte */
#define CMD_WREN  0x00a08106u   /* write enable */
#define CMD_WRSR  0x00a08501u   /* write status 1 and 2, 2 bytes */
#define CMD_GO    0x80000000u

#define SR1_WEL   (1u << 1)
#define SR2_QE    (1u << 1)     /* volatile on this chip: set every boot */

static inline __attribute__((always_inline)) uint32_t usec(void)
{
    return REG(SL6806_COUNTER_LO);
}

/* One command with LEN (0..4) data bytes through BUF; false on timeout */
static inline __attribute__((always_inline))
bool sfc_cmd(uint32_t cmd, unsigned len, uint32_t *buf)
{
    if (len)
        REG(SL6806_SFC_LEN) = len - 1;
    REG(SL6806_SFC_ADDR) = 0;
    REG(SL6806_SFC_BUF) = (uint32_t)buf;
    REG(SL6806_SFC_CMD) = cmd | CMD_GO;
    uint32_t t0 = usec();
    while (!(REG(SL6806_SFC_STATUS) & SL6806_SFC_DONE))
        if (usec() - t0 > 10000)
            return false;
    REG(SL6806_SFC_STATUS) = SL6806_SFC_DONE;
    return true;
}

static inline __attribute__((always_inline))
uint32_t sfc_status(uint32_t cmd)
{
    uint32_t buf = 0;
    return sfc_cmd(cmd, 1, &buf) ? (buf & 0xff) : 0xffffffffu;
}

/* Quad mode needs the chip's QE bit (else IO2/IO3 are write protect and
 * hold); false if it will not set */
static inline __attribute__((always_inline)) bool set_qe(void)
{
    uint32_t sr1 = sfc_status(CMD_RDSR1), sr2 = sfc_status(CMD_RDSR2);
    if (sr1 > 0xff || sr2 > 0xff)
        return false;
    if (sr2 & SR2_QE)
        return true;
    uint32_t buf = 0;
    sfc_cmd(CMD_WREN, 0, &buf);
    uint32_t t0 = usec();
    while (!(sfc_status(CMD_RDSR1) & SR1_WEL))
        if (usec() - t0 > 10000)
            return false;
    buf = sr1 | (SR2_QE << 8);
    if (!sfc_cmd(CMD_WRSR, 2, &buf))
        return false;
    t0 = usec();
    while (!(sfc_status(CMD_RDSR2) & SR2_QE))
        if (usec() - t0 > 100000)
            return false;
    return true;
}

/* .icode is linked into SRAM (app.lds); ICODE_ATTR is empty here */
__attribute__((section(".icode.flash_fast")))
void sl6806_flash_fast(void)
{
    /* the window's size: 128 KiB << [6:4] (ROM 0: 128 KiB, the stock
     * bootloader's 0x30: 1 MiB, stock firmware's 0x50: all 4 MiB) */
    REG(SL6806_SFC_TIMING) = SL6806_SFC_WINDOW_4M;
    /* pads 0.0-0.5 to the controller: IO2/IO3 are on 0.4/0.5 */
    REG(SL6806_GPIO_MUX(SL6806_GPIO_BANK0, 0)) =
        (REG(SL6806_GPIO_MUX(SL6806_GPIO_BANK0, 0)) & 0xff000000u) | 0x00222222u;

    REG(SL6806_SFC_WINDOW) &= ~SL6806_SFC_WINDOW_ON;
    if (!set_qe()) {
        REG(SL6806_SFC_WINDOW) |= SL6806_SFC_WINDOW_ON;     /* stay single-line */
        return;
    }
    /* divider for SL6806_SFC_HZ from PLL1's rate: 192 MHz in ROM USB, 384
     * after the stock bootloader */
    uint32_t pll = REG(SL6806_PLL1), n = pll & 0xf, m = (pll >> 8) & 0xff;
    uint32_t div = n ? (48u * m / n + SL6806_SFC_HZ / 1000000 - 1) /
                       (SL6806_SFC_HZ / 1000000) : 0;
    if (div < 2 || div > 16) {
        REG(SL6806_SFC_WINDOW) |= SL6806_SFC_WINDOW_ON;     /* stay single-line */
        return;
    }
    /* divider first on the crystal, then the source with the clock left on */
    uint32_t clk = REG(SL6806_CLK_SFC) & ~(SL6806_CLK_SFC_SRC | SL6806_CLK_SFC_DIV |
                                           SL6806_CLK_SFC_ON);
    REG(SL6806_CLK_SFC) &= ~SL6806_CLK_SFC_ON;
    REG(SL6806_CLK_SFC) = clk | ((div - 1) << 8);
    REG(SL6806_CLK_SFC) |= SL6806_CLK_SFC_ON;
    REG(SL6806_CLK_SFC) = (REG(SL6806_CLK_SFC) & ~SL6806_CLK_SFC_SRC) |
                          SL6806_CLK_SFC_SRC_PLL1;
    if (sfc_status(CMD_RDSR2) > 0xff) {
        /* no answer at the new clock: back to the crystal, single-line */
        REG(SL6806_CLK_SFC) &= ~SL6806_CLK_SFC_SRC;
        REG(SL6806_SFC_WINDOW) |= SL6806_SFC_WINDOW_ON;
        return;
    }
    REG(SL6806_SFC_WINDOW) = SL6806_SFC_READ_QUAD;
    REG(SL6806_SFC_WINDOW) = SL6806_SFC_READ_QUAD | SL6806_SFC_WINDOW_ON;
    __asm__ volatile ("dsb\n isb" ::: "memory");
}

/* Back to the state the ROM's `init` gives (single-line 0x03 reads on the
 * crystal / 2), before returning to ROM USB: the ROM's flash commands
 * rewrite only the divider, so a PLL source left here would run them at
 * PLL / 2 = 96 MHz (measured: every sector then fails verify) */
__attribute__((section(".icode.flash_rom")))
void sl6806_flash_rom_state(void)
{
    int old = disable_irq_save();
    REG(SL6806_XCACHE_CFG) &= ~SL6806_XCACHE_ON;
    REG(SL6806_SFC_WINDOW) &= ~SL6806_SFC_WINDOW_ON;
    /* the source back with the clock on, then the divider */
    REG(SL6806_CLK_SFC) &= ~SL6806_CLK_SFC_SRC;
    REG(SL6806_CLK_SFC) &= ~SL6806_CLK_SFC_ON;
    REG(SL6806_CLK_SFC) = (REG(SL6806_CLK_SFC) & ~SL6806_CLK_SFC_DIV) |
                          ((SL6806_SFC_ROM_DIV - 1) << 8);
    REG(SL6806_CLK_SFC) |= SL6806_CLK_SFC_ON;
    REG(SL6806_SFC_WINDOW) = SL6806_SFC_READ_SINGLE;
    REG(SL6806_SFC_WINDOW) = SL6806_SFC_READ_SINGLE | SL6806_SFC_WINDOW_ON;
    __asm__ volatile ("dsb\n isb" ::: "memory");
    restore_irq(old);
}

/* The block in front of the window, on in stock's order (bits 2 and 3 of
 * the config clear, size 4 KiB, control = 1, then bit 1 clear and bit 0
 * set) or off; stock writes it from SRAM, with no waits */
__attribute__((section(".icode.flash_cache")))
void sl6806_flash_cache(bool on)
{
    int old = disable_irq_save();
    if (on) {
        REG(SL6806_XCACHE_CFG) &= ~(1u << 2);
        REG(SL6806_XCACHE_CFG) &= ~0x1ff00000u;
        REG(SL6806_XCACHE_CFG) |= SL6806_XCACHE_SIZE;
        REG(SL6806_XCACHE_CFG) &= ~(1u << 3);
        REG(SL6806_XCACHE_CTRL) &= ~(1u << 1);
        REG(SL6806_XCACHE_CTRL) = 1;
        REG(SL6806_XCACHE_CFG) &= ~(1u << 1);
        REG(SL6806_XCACHE_CFG) |= SL6806_XCACHE_ON;
    } else {
        REG(SL6806_XCACHE_CFG) &= ~SL6806_XCACHE_ON;
    }
    __asm__ volatile ("dsb\n isb" ::: "memory");
    restore_irq(old);
}
