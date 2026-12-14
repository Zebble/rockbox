/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 USB: no USB driver yet. The cable is never reported, so Rockbox never
 * enters USB mode; the dev loop's return to the boot ROM is how the host
 * gets the player back (dev-yp4.c). */
#include "config.h"
#include "usb.h"

void usb_init_device(void) {}
int usb_detect(void) { return USB_EXTRACTED; }
void usb_enable(bool on) { (void)on; }
