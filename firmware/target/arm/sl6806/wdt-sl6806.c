/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SL6806 watchdog (hardware.md, Watchdog), fed from the tick: if the tick
 * stops for 5.28 s (interrupts off, a stuck handler), the chip resets and
 * the stock bootloader starts the FIRM slot again (MEASURED). Its IRQ mode
 * is no use here: a hang with interrupts off never takes the IRQ. */
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "wdt-sl6806.h"
#if defined(YP4_DEV) && !defined(BOOTLOADER)
#include "devlog.h"
#endif

/* Timeout codes (MEASURED, 32.768 kHz slow clock): 0 under 0.1 s,
 * 1 0.33 s, 2 0.66 s, 3 1.32 s, 4 1.98 s, 5 2.64 s, 6 5.28 s, 7 10.5 s,
 * 8 21.1 s */
#define WDT_CODE 6u

static void wdt_feed(void)
{
    REG(SL6806_WDT_FEED) = SL6806_WDT_FEED_KEY;
}

void sl6806_wdt_stop(void)
{
    REG(SL6806_WDT_RUN) = 0;
}

void sl6806_wdt_start(void)
{
#if defined(YP4_DEV) && !defined(BOOTLOADER)
    char v[16];
    if (dev_config("wdt", v, sizeof v)) {   /* a watchdog test owns it */
        dev_log("watchdog: off for the wdt=%s test", v);
        return;
    }
#endif
    /* An IRQ-only expiry survives the reset pin (a wdt= test's); the
     * watchdog's own reset leaves none behind (MEASURED) */
    REG(SL6806_NVIC_ICER0) = 1u << SL6806_WDT_IRQ;
    uint32_t cal = (REG(SL6806_AON_84) << 8 & 0x1ffff00u) |
                   (REG(SL6806_AON_88) & 0xffu);
    /* A 1 to +0x04 clears the expiry, after a few slow-clock cycles */
    REG(SL6806_WDT_RUN) = 0;
    REG(SL6806_WDT_ACK) = 1;
    udelay(10000);
    REG(SL6806_NVIC_ICPR0) = 1u << SL6806_WDT_IRQ;
    REG(SL6806_WDT_ENABLE) |= 1;
    REG(SL6806_WDT_CONFIG) = SL6806_WDT_RESET;
    REG(SL6806_WDT_RUN) = WDT_CODE << 4 | 1;
    if (cal)
        REG(SL6806_WDT_CAL) = cal;
    wdt_feed();
    tick_add_task(wdt_feed);
#if defined(YP4_DEV) && !defined(BOOTLOADER)
    dev_log("watchdog: 5.28 s, reset");
#endif
}
