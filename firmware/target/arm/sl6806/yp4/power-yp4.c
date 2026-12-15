/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 power: reboot through the stock bootloader; power-off through the
 * PMU (system-facts Q4). */
#include "config.h"
#include "power.h"
#include "system.h"
#include "powermgmt.h"
#include "pmu-yp4.h"
#include "button.h"
#include "kernel.h"
#ifdef YP4_DEV
#include "dev-yp4.h"
#include "devlog.h"
#include "lcd.h"
#include "font.h"
#include "backlight-target.h"
#endif

/* No battery reading yet (CONFIG_BATTERY_MEASURE 0): placeholder curve for
 * a 1-cell Li-ion, GUESS, until the battery ADC is measured. */
unsigned short battery_level_disksafe = 3400;
unsigned short battery_level_shutoff = 3300;
unsigned short percent_to_volt_discharge[11] =
{
    3300, 3550, 3650, 3720, 3770, 3810, 3860, 3920, 3990, 4080, 4180
};

/* PMU power-on reasons 0x27/0x28 and power-off reasons 0x29/0x2d (stock
 * prints them at boot and writes 0x29 back, LIKELY write-1-to-clear; bit
 * meanings unknown): logged as read, nothing cleared */
static void log_power_reasons(void)
{
#ifdef YP4_DEV
    static const uint8_t regs[] = { 0x27, 0x28, 0x29, 0x2d };
    uint8_t v[4] = { 0 };
    if (!yp4_pmu_try_lock())
        return;
    for (unsigned i = 0; i < sizeof regs; i++)
        yp4_pmu_read(regs[i], &v[i]);
    yp4_pmu_unlock();
    dev_log("pmu: power-on reason %02x %02x, power-off reason %02x %02x",
            v[0], v[1], v[2], v[3]);
#endif
}

void power_init(void)
{
    log_power_reasons();
#if defined(YP4_DEV) && !defined(BOOTLOADER)
    /* the first target hook after kernel_init() that may start a thread */
    yp4_dev_start_watch();
#endif
}

/* Boot reason 0 (PMU 0x13 bits 1:0 and 0x14 bit 0: the stock bootloader
 * starts the FIRM slot, us), then the PMU reset (0x20 bit 7): the same
 * sequence as the host payload's reset, measured (hardware.md) */
static void pmu_update(uint8_t index, uint8_t clear, uint8_t set)
{
    /* any context, interrupts off: retry while the key scan's transfer
     * may still hold the bridge */
    for (int i = 0; i < 10; i++) {
        uint8_t v;
        if (yp4_pmu_read(index, &v) && yp4_pmu_write(index, (v & ~clear) | set))
            return;
        udelay(1000);
    }
}

void yp4_reboot(void)
{
    pmu_update(0x14, 1u, 0);
    pmu_update(0x13, 3u, 0);
    pmu_update(0x20, 0, 0x80u);
    for (;;)
        ;
}

/* Power-off (system-facts Q4): the power key's hold to come back on to
 * 1000 ms (PMU 0x24 bits 1:0 = 0, as stock does before its soft
 * power-off), then PMU 0x21 |= 3 (the value stock's power-off hands to
 * the always-on sequencer). Dev builds first put a notice on the lit
 * screen and stop there if power stays: a dark screen is then a real
 * power-off, not the backlight timing out or a reboot. Release builds
 * reboot if still on a second later. */
void power_off(void)
{
#ifdef YP4_DEV
    dev_poweroff_check();
    lcd_setfont(FONT_SYSFIXED);
    lcd_clear_display();
    lcd_putsxy(4, 4, "POWER-OFF TEST");
    lcd_putsxy(4, 24, "PMU 0x21 |= 3 written.");
    lcd_putsxy(4, 44, "If you can read this,");
    lcd_putsxy(4, 64, "STILL ON: power stayed.");
    lcd_update();
    backlight_hw_on();
#endif
    /* The power key still held when power goes counts as a power-on press
     * (MEASURED: held through the power-off, the player booted again on
     * release), so wait for its release, as stock does; give up after
     * 10 s. button_status() is the tick's last scan, so interrupts stay
     * on until then. */
    for (int i = 0; i < 10 * HZ / 20 && (button_status() & BUTTON_SELECT); i++)
        sleep(HZ / 20);
    sleep(HZ / 10);
    disable_irq();
    pmu_update(0x24, 3u, 0);
    pmu_update(0x21, 0, 3u);
    udelay(1000000);
#ifdef YP4_DEV
    dev_log("power off: still on 1 s after PMU 0x21 |= 3");
    for (;;)
        ;
#else
    system_reboot();
#endif
}
