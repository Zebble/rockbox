/* SPDX-License-Identifier: GPL-2.0-or-later */
/* PMU registers through the bridge (sl6806.h): synchronous access for
 * threads, and an asynchronous one the key scan runs from the tick. */
#ifndef PMU_YP4_H
#define PMU_YP4_H
#include <stdbool.h>
#include <stdint.h>

#define PMU_KEY_EVENTS     0x31     /* events, write back to clear */
#define PMU_KEY_PRESS      0x40u    /* power key pressed (measured) */
#define PMU_KEY_RELEASE    0x10u    /* power key released (measured) */
#define PMU_KEY_ALL        0x70u    /* bits 6:4, the power key's */

/* One user at a time: the tick's scan skips its turn while a thread holds it */
bool yp4_pmu_try_lock(void);
void yp4_pmu_unlock(void);

/* Reboot through the stock bootloader into the FIRM slot (power-yp4.c);
 * any context, interrupts off */
void yp4_reboot(void) __attribute__((noreturn));

/* Thread context, the lock held */
bool yp4_pmu_read(uint8_t index, uint8_t *value);
bool yp4_pmu_write(uint8_t index, uint8_t value);

/* Start a transfer; then poll for it: 0 busy, 1 done (VALUE for a read),
 * -1 failed */
bool yp4_pmu_async_start(uint8_t index, bool write, uint8_t value);
int yp4_pmu_async_done(uint8_t *value);
#endif
