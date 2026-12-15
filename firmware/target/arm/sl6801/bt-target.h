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
#endif
