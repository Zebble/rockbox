/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 power: reboot through the stock bootloader; no power-off yet. */
#include "config.h"
#include "power.h"
#include "system.h"
#include "powermgmt.h"
#include "pmu-yp4.h"
#ifdef YP4_DEV
#include "dev-yp4.h"
#endif

/* No battery reading yet (CONFIG_BATTERY_MEASURE 0): placeholder curve for
 * a 1-cell Li-ion, GUESS, until the battery ADC is measured. */
unsigned short battery_level_disksafe = 3400;
unsigned short battery_level_shutoff = 3300;
unsigned short percent_to_volt_discharge[11] =
{
    3300, 3550, 3650, 3720, 3770, 3810, 3860, 3920, 3990, 4080, 4180
};

void power_init(void)
{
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

/* No power-off yet (which PMU write it is is not known): reboot */
void power_off(void)
{
    system_reboot();
}
