/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef YP4_USB_TARGET_H
#define YP4_USB_TARGET_H
/* What the shared USB driver (sl6801/yp3/usb-drv-yp3.c) takes from this
 * target; the board side is usb-yp4.c. */
#include "system-target.h"
#include "sl6806.h"
#include "../../sl6801/yp3/usb-board-yp3.h"

/* The driver keeps it set while the pull-up is on */
extern volatile uint8_t yp3_usb_softconn;
void yp3_usb_drop_softconn(void);

/* Before the return to ROM USB: put back what our set-up changed under the
 * boot ROM (nothing if USB never ran). Any context, interrupts off. */
void yp4_usb_rom_state(void);
#endif
