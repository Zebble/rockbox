/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 bring-up image: run from SRAM (arb yp4 load). Shows the logo, the
 * version and a running tick count, to prove the start-up code, the tick,
 * the LCD driver and the font path. Not a boot loader yet. */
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

void show_logo(void);

#define RETURN_SECONDS 10

void main(void) NORETURN_ATTR;
void main(void)
{
    system_init();
    kernel_init();
    power_init();
    button_init();
    enable_irq();

    lcd_init();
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

    /* Then back to ROM USB, so the host can load the next image. */
    long end = current_tick + RETURN_SECONDS * HZ;
    while (TIME_BEFORE(current_tick, end)) {
        lcd_putsf(0, 6, "tick %ld  (%ld s)", current_tick,
                  current_tick / HZ);
        lcd_putsf(0, 7, "ROM USB in %ld s  ",
                  (end - current_tick + HZ - 1) / HZ);
        lcd_update();
        sleep(HZ / 2);
    }
    lcd_putsf(0, 7, "returning to ROM USB");
    lcd_update();
    sl6806_return_to_rom();
}
