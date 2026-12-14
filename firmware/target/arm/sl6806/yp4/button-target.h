/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 keys: M, Back and a d-pad with a centre key. No key driver yet. */
#ifndef BUTTON_TARGET_H
#define BUTTON_TARGET_H

#define BUTTON_UP       0x0001
#define BUTTON_DOWN     0x0002
#define BUTTON_LEFT     0x0004
#define BUTTON_RIGHT    0x0008
#define BUTTON_SELECT   0x0010
#define BUTTON_BACK     0x0020
#define BUTTON_MENU     0x0040  /* M */
#define BUTTON_MAIN     0x007f

#define POWEROFF_BUTTON BUTTON_MENU
#define POWEROFF_COUNT  30

void button_init_device(void);
int button_read_device(void);
#endif
