/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SL6806 watchdog, fed from the tick (wdt-sl6806.c) */
#ifndef WDT_SL6806_H
#define WDT_SL6806_H

/* After kernel_init(): arm it and feed it from the tick */
void sl6806_wdt_start(void);
/* Before anything that stops the tick on purpose or leaves Rockbox */
void sl6806_wdt_stop(void);

#endif
