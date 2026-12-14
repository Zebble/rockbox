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
#include "adc.h"

void show_logo(void);

/* The run config's key script, played in a thread of its own so the main
 * loop sees the buttons it holds */
static char keys_script[256];
static long keys_stack[DEFAULT_STACK_SIZE / sizeof(long)];

static void keys_thread(void)
{
    sleep(HZ);                          /* after the screen is up */
    dev_log("keys: %s", keys_script);
    dev_keys(keys_script);
    dev_log("keys: done");
    for (;;)
        sleep(HZ);
}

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

    if (dev_config("keys", keys_script, sizeof keys_script))
        create_thread(keys_thread, keys_stack, sizeof keys_stack, 0,
                      "keys" IF_PRIO(, PRIORITY_USER_INTERFACE) IF_COP(, CPU));

    long next_log = current_tick, next_draw = current_tick;
    int shown = -1;
    while (!yp4_dev_return_due()) {
        int buttons = button_status();
        if (buttons != shown) {
            dev_log("buttons %x (adc %03x %03x)", buttons,
                    adc_read(ADC_KEYS_A), adc_read(ADC_KEYS_B));
            lcd_putsf(0, 8, "buttons %02x %s%s%s%s%s%s%s   ", buttons,
                      buttons & BUTTON_UP ? "U" : "", buttons & BUTTON_DOWN ? "D" : "",
                      buttons & BUTTON_LEFT ? "L" : "", buttons & BUTTON_RIGHT ? "R" : "",
                      buttons & BUTTON_SELECT ? "S" : "", buttons & BUTTON_BACK ? "B" : "",
                      buttons & BUTTON_MENU ? "M" : "");
            shown = buttons;
            next_draw = current_tick;
        }
        if (!TIME_BEFORE(current_tick, next_draw)) {
            lcd_putsf(0, 6, "tick %ld  (%ld s)", current_tick, current_tick / HZ);
            t0 = dev_usec();
            lcd_update();
            next_draw = current_tick + HZ / 2;
            if (TIME_AFTER(current_tick, next_log)) {
                dev_log("tick %ld, lcd_update %lu us", current_tick,
                        (unsigned long)(dev_usec() - t0));
                next_log = current_tick + 5 * HZ;
            }
        }
        sleep(HZ / 50);
    }
    lcd_putsf(0, 7, "returning to ROM USB");
    lcd_update();
    yp4_dev_return_to_host();
}
