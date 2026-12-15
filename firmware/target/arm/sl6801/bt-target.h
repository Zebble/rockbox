/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SL6801_BT_TARGET_H
#define SL6801_BT_TARGET_H
/* What the Bluetooth driver (yp3/bt-*.c, shared with the SL6806) takes from
 * the chip: registers, the microsecond counter, interrupt lines and their
 * NVIC helpers, dev hooks. Each target's copy is found on its include path
 * (not in yp3/, which the shared files search first). */
#include "sl6801.h"
#include "irq-yp3.h"
#include "mmio-sl6801.h"
#include "dev-yp3.h"

#define BT_PSMP_BASE    0x00dfc000      /* stock settings store, XIP view */
#define BT_PMU_XTAL     (PMU_BASE + 0x90)   /* [11:4] freq_drift */
#define BT_RF_280       0x0eede000u     /* RF 0x280 in the digital set-up */
/* Link TX power index: at set-up, highest, lowest (power control) */
#define BT_TX_POWER_SETUP   0x12
#define BT_TX_POWER_MAX     0x13
#define BT_TX_POWER_FLOOR   2
#endif
