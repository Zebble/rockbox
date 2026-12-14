/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 bring-up image: run from SRAM (arb yp4 load / arb yp4 run). Shows the
 * logo, the version and a running tick, logs to the dev ring, and returns to
 * ROM USB after the run's time (dev-yp4.c). Not a boot loader yet. */
#include "system.h"
#include "kernel.h"
#include "kernel/kernel-internal.h"
#include "lcd.h"
#include "backlight.h"
#include "button.h"
#include "power.h"
#include "font.h"
#include "common.h"
#include "rbversion.h"
#include "devlog.h"
#include "dev-yp4.h"

void show_logo(void);

void main(void) NORETURN_ATTR;
void main(void)
{
    system_init();
    kernel_init();
    yp4_dev_init();
    power_init();
    button_init();
    enable_irq();

    uint32_t t0 = dev_usec();
    lcd_init();
    dev_log("lcd_init: %lu us", (unsigned long)(dev_usec() - t0));
    font_init();
    backlight_init();
    backlight_on();

    show_logo();
    sleep(HZ);

    reset_screen();
    printf("Rockbox on the YP4");
    printf("Version %s", RBVERSION);
    printf("%s", MODEL_NAME);
    printf("LCD %dx%d", LCD_WIDTH, LCD_HEIGHT);
    dev_log("version %s", RBVERSION);

    long next_log = current_tick;
    while (!yp4_dev_return_due()) {
        lcd_putsf(0, 6, "tick %ld  (%ld s)", current_tick, current_tick / HZ);
        t0 = dev_usec();
        lcd_update();
        if (TIME_AFTER(current_tick, next_log)) {
            dev_log("tick %ld, lcd_update %lu us", current_tick,
                    (unsigned long)(dev_usec() - t0));
            next_log = current_tick + 5 * HZ;
        }
        sleep(HZ / 2);
    }
    lcd_putsf(0, 7, "returning to ROM USB");
    lcd_update();
    yp4_dev_return_to_host();
}
