/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 power: reboot through the stock bootloader; power-off through the
 * PMU (system-facts Q4). */
#include "config.h"
#include "power.h"
#include "system.h"
#include "wdt-sl6806.h"
#include "powermgmt.h"
#include "pmu-yp4.h"
#include "button.h"
#include "kernel.h"
#ifdef YP4_DEV
#include "dev-yp4.h"
#include "devlog.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "lcd.h"
#include "font.h"
#include "backlight-target.h"
#endif

/* Battery levels. Discharge MEASURED 2026-12-15 (battlog, playback, no
 * Bluetooth, backlight 15 s): 3.5 h from full to 3300 mV, the PMU cut out
 * 6 min later at ~2980 mV (falling ~70 mV/min by then). Each 10% is 10% of
 * that runtime, so 0% is our shutoff. Charge MEASURED 2026-12-15 (wall
 * charger, 0x16 = 0x9d): 86 min from flat to the PMU's full event at
 * ~4200 mV; each 10% is 10% of that time. */
unsigned short battery_level_disksafe = 3400;
unsigned short battery_level_shutoff = 3300;
unsigned short percent_to_volt_discharge[11] =
{
    3300, 3500, 3635, 3715, 3760, 3790, 3830, 3895, 3945, 3995, 4170
};
unsigned short percent_to_volt_charge[11] =
{
    3150, 3425, 3725, 3855, 3940, 3985, 4035, 4110, 4155, 4195, 4200
};

/* PMU power registers (hardware.md, Power; MEASURED where marked) */
#define PMU_CHARGE_CFG      0x14    /* bits 6:1 stock 0x34; bit 0 boot reason */
#define PMU_CHARGE_CFG_MASK 0x7eu
#define PMU_CHARGE_CFG_STOCK 0x34u  /* r_vil 4250 mV (LIKELY input DPM), 3300 mV */
#define PMU_TERM_CURRENT    0x15    /* stock 0x84 (LIKELY 10 mA) */
#define PMU_CHARGE_CURRENT  0x16    /* stock 0x9d = 150 mA */
#define PMU_CHARGER         0x17
#define PMU_CHARGER_ON      0x04u   /* MEASURED */
#define PMU_EVENTS          0x30    /* write back to clear */
#define PMU_EV_SAMPLE_DONE  0x01u   /* MEASURED */
#define PMU_EV_FULL         0x02u   /* battery full */
#define PMU_VBUS_PRESENT    0x04u   /* PMU_STATUS (0x2a) bit 2, MEASURED */
#define PMU_BATTERY         0x2e    /* bits 6:0 */
#define PMU_BATTERY_MASK    0x7fu
#define PMU_SAMPLE          0x47
#define PMU_SAMPLE_START    0x01u
#define PMU_SAMPLE_READ     0x10u

/* mV = 2800 + 14.173 * raw (not checked against a meter) */
#define BATTERY_MV_BASE     2800
#define BATTERY_UV_PER_STEP 14173
#define BATTERY_MV_INITIAL  3800    /* until the first reading */
#define SAMPLE_POLLS        50      /* 1 ms apart (MEASURED: done at once) */

/* Charging: on while USB power is present (0x2a bit 2, read at each
 * battery sample; stock acts on the vbus in/out events instead, and
 * ignores "vbus mid"), off at the full event, and a voltage net as on the
 * YP3. On a wall charger: steady (MEASURED). A PC port that Linux powers
 * down once the player leaves USB fades to "out". */
#define CHARGE_STOP_MV      4250
#define CHARGE_RESUME_MV    4152    /* stock: recharge at <= 4151 mV */

static bool power_present, charge_enabled;

unsigned int power_input_status(void)
{
    return power_present ? POWER_INPUT_USB_CHARGER : POWER_INPUT_NONE;
}

bool charging_state(void)
{
    return power_present && charge_enabled;
}

static bool pmu_lock_wait(void)
{
    for (int i = 0; i < 50; i++) {
        if (yp4_pmu_try_lock())
            return true;
        /* The key scan holds it every other tick and sleep(1) is two ticks:
         * at a fixed step every try can meet the scan (MEASURED: seconds) */
        sleep(i & 1);
    }
    return false;
}

/* Stock's charger settings at its PMU init, written again here: after a
 * power-off nothing else sets them. 0x14 keeps bit 0 (boot reason). */
static void charger_init(void)
{
    uint8_t v;
    if (!pmu_lock_wait())
        return;
#ifdef YP4_DEV
    static const uint8_t regs[] = { 0x03, 0x13, 0x14, 0x15, 0x16, 0x17, 0x1c, 0x2a, 0x30, 0x4a };
    char line[80];
    int n = 0;
    for (unsigned i = 0; i < sizeof regs; i++) {
        uint8_t r = 0xee;
        yp4_pmu_read(regs[i], &r);
        n += snprintf(line + n, sizeof line - n, " %02x=%02x", regs[i], r);
    }
    dev_log("pmu at boot:%s", line);
#endif
    /* Stock's first PMU write at boot (power-facts Q3): 0x03 bits 4:3 = 1,
     * on a 4150/4400/4750/4900 mV scale (4400; meaning a GUESS; MEASURED
     * 0x14 before, and no change to VBUS detection) */
    if (yp4_pmu_read(0x03, &v))
        yp4_pmu_write(0x03, (v & ~0x18u) | 0x08u);
    if (yp4_pmu_read(PMU_CHARGE_CFG, &v))
        yp4_pmu_write(PMU_CHARGE_CFG,
                      (v & ~PMU_CHARGE_CFG_MASK) | PMU_CHARGE_CFG_STOCK);
    yp4_pmu_write(PMU_TERM_CURRENT, 0x84u);
    uint8_t ichg = 0x9du;
#ifdef YP4_DEV
    /* ichg=<hex>: another PMU 0x16 (bit 7: 5 mA steps, else 2 mA) */
    char cfg[8];
    if (dev_config("ichg", cfg, sizeof cfg))
        ichg = (uint8_t)strtoul(cfg, NULL, 16);
    dev_log("charge current 0x16 = %02x", ichg);
#endif
    yp4_pmu_write(PMU_CHARGE_CURRENT, ichg);

    if (yp4_pmu_read(PMU_STATUS, &v))
        power_present = v & PMU_VBUS_PRESENT;
    yp4_pmu_unlock();
}

/* The lock held */
static void charge_guard(int mv, bool full, uint8_t events)
{
    static bool stopped;            /* full: wait for RESUME_MV */
    static int logged = -1;
    uint8_t v = 0;
    bool ok = yp4_pmu_read(PMU_STATUS, &v);
    if (ok)
        power_present = v & PMU_VBUS_PRESENT;
#ifdef YP4_DEV
    /* vbus=off: report no USB power (a power-off with the cable in) */
    static int vbus_off = -1;
    if (vbus_off < 0) {
        char cfg[8];
        vbus_off = dev_config("vbus", cfg, sizeof cfg) && !strcmp(cfg, "off");
    }
    if (vbus_off)
        power_present = false;
    if (logged != power_present || events) {
        uint8_t c = 0, e = 0;
        yp4_pmu_read(PMU_CHARGER, &c);
        yp4_pmu_read(PMU_EVENTS, &e);
        dev_log("battery %d mV, USB power %s (0x2a %02x%s, 0x17 %02x, 0x30 %02x, events %02x)",
                mv, power_present ? "in" : "out", v, ok ? "" : " read failed", c, e,
                events);
        logged = power_present;
    }
#else
    (void)logged;
    (void)events;
#endif
    if (!yp4_pmu_read(PMU_CHARGER, &v))
        return;
    if (full || mv >= CHARGE_STOP_MV)
        stopped = true;
    else if (!power_present || mv < CHARGE_RESUME_MV)
        stopped = false;
    bool want = power_present && !stopped;
    if (want != (bool)(v & PMU_CHARGER_ON)) {
        v = want ? (v | PMU_CHARGER_ON) : (v & ~PMU_CHARGER_ON);
        if (!yp4_pmu_write(PMU_CHARGER, v))
            return;
#ifdef YP4_DEV
        dev_log("charging %s at %d mV%s", want ? "on" : "off", mv,
                full ? " (full event)" : "");
#endif
    }
    charge_enabled = want;
}

/* Stock's one-shot (MEASURED): 0x47 = 1, wait for 0x30 bit 0, 0x47 = 0x11,
 * read 0x2e, 0x47 = 0, write the events back to clear them. */
int _battery_voltage(void)
{
    static int last_mv = BATTERY_MV_INITIAL;
    static bool have_reading;
    uint8_t ev = 0, raw;
    bool done = false;

    /* The first reading seeds the average, which then takes minutes to
     * leave a wrong value: wait longer for that one (the PMU bus is busy
     * during boot) */
    for (int tries = have_reading ? 1 : 10; !pmu_lock_wait(); )
        if (--tries == 0)
            return last_mv;
    if (yp4_pmu_write(PMU_SAMPLE, PMU_SAMPLE_START)) {
        for (int i = 0; i < SAMPLE_POLLS && !done; i++) {
            if (yp4_pmu_read(PMU_EVENTS, &ev) && (ev & PMU_EV_SAMPLE_DONE))
                done = true;
            else
                udelay(1000);
        }
        if (done && yp4_pmu_write(PMU_SAMPLE, PMU_SAMPLE_START | PMU_SAMPLE_READ)
            && yp4_pmu_read(PMU_BATTERY, &raw)) {
            last_mv = BATTERY_MV_BASE +
                      (raw & PMU_BATTERY_MASK) * BATTERY_UV_PER_STEP / 1000;
            have_reading = true;
        }
        yp4_pmu_write(PMU_SAMPLE, 0);
        if (ev)
            yp4_pmu_write(PMU_EVENTS, ev);
    }
    charge_guard(last_mv, ev & PMU_EV_FULL, ev & ~PMU_EV_SAMPLE_DONE);
    yp4_pmu_unlock();
    return last_mv;
}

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
    charger_init();
#ifndef BOOTLOADER
    sl6806_wdt_start();
#endif
#if defined(YP4_DEV) && !defined(BOOTLOADER)
    /* crashlog=1: a reset in this run ends in the bootloader's USB download
     * with the log in SRAM (arb yp4 crashlog) */
    char v[4];
    if (dev_config("crashlog", v, sizeof v)) {
        yp4_boot_reason(true);
        if (v[0] != '2')    /* crashlog=2: without the trap */
            sl6806_trap_rom();
        dev_log("crashlog: a reset goes to the bootloader's USB download");
    }
#endif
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

/* Boot reason 7 (both fields set, 0x14 first; cleared the other way
 * round: 6, the bootloader's SD update, never shows in between): after a
 * watchdog reset the stock bootloader then stays in USB download, and SRAM
 * above it, with the dev log, is as the reset left it. 0 boots FIRM. */
void yp4_boot_reason(bool download)
{
    if (download) {
        pmu_update(0x14, 0, 1u);
        pmu_update(0x13, 0, 3u);
    } else {
        pmu_update(0x13, 3u, 0);
        pmu_update(0x14, 1u, 0);
    }
}

void yp4_reboot(void)
{
    yp4_boot_reason(false);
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
    bool thread = is_thread_context();
#ifdef YP4_DEV
    dev_log("power_off from %s", thread ? "a thread" : "an interrupt");
    dev_poweroff_check();
    if (thread) {   /* from the tick the interrupted code may own the LCD */
        lcd_setfont(FONT_SYSFIXED);
        lcd_clear_display();
        lcd_putsxy(4, 4, "POWER-OFF TEST");
        lcd_putsxy(4, 24, "PMU 0x21 |= 3 written.");
        lcd_putsxy(4, 44, "If you can read this,");
        lcd_putsxy(4, 64, "STILL ON: power stayed.");
        lcd_update();
    }
    backlight_hw_on();
#endif
    /* The power key still held when power goes counts as a power-on press
     * (MEASURED: held through the power-off, the player booted again on
     * release), so wait for its release, as stock does; give up after
     * 10 s. Its level is PMU 0x2a bit 1 (a long press sends no release
     * event). Rockbox's safety net (button.c) calls this from the tick:
     * there, no sleep. */
    for (int i = 0; i < 200; i++) {         /* 50 ms apart */
        uint8_t st = 0;
        bool got = thread ? pmu_lock_wait() : true;
        /* a failed read (the tick's own transfer) counts as down: retry */
        bool down = !got || !yp4_pmu_read(PMU_STATUS, &st) ||
                    (st & PMU_KEY_DOWN);
        if (thread && got)
            yp4_pmu_unlock();
        if (!down)
            break;
        if (thread)
            sleep(HZ / 20);
        else
            udelay(50000);
    }
    disable_irq();
    sl6806_wdt_stop();
#if defined(YP4_DEV) && !defined(BOOTLOADER)
    yp4_boot_reason(false);
#endif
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
