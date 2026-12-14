/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SL6806_SYSTEM_TARGET_H
#define SL6806_SYSTEM_TARGET_H
#include "system-arm.h"
#include "cpucache-arm.h"
#include <stdint.h>

/* Busy wait on the 1 MHz counter */
void udelay(uint32_t us);

static inline void mdelay(unsigned ms)
{
    udelay(ms * 1000u);
}

/* The 1 MHz counter's low word */
static inline uint32_t sl6806_usec(void)
{
    return *(volatile uint32_t *)SL6806_COUNTER_LO;
}
#endif
