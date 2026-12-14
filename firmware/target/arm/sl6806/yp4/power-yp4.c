/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 power: nothing switched yet. */
#include "config.h"
#include "power.h"
#include "system.h"
#include "powermgmt.h"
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

void power_off(void)
{
    system_reboot();
}
