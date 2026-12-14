/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 power: nothing switched yet. */
#include "config.h"
#include "power.h"
#include "system.h"

void power_init(void)
{
}

void power_off(void)
{
    system_reboot();
}
