/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef YP4_BT_TARGET_H
#define YP4_BT_TARGET_H
/* What the shared Bluetooth driver (sl6801/yp3/bt-*.c) takes from the
 * chip, under the names it was written with (the SL6801's). The SL6806 has
 * the same BT core, exchange memory and RF block at the same addresses
 * (re-yp4 bt-facts, bt-addr-map). Its vector table is in flash: IRQ 26 and
 * the scheduler line go to trampolines that call what "install" set
 * (bt-yp4.c). */
#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "sl6806.h"
#include "system-target.h"
#include "devlog.h"

#define REG16(a) (*(volatile uint16_t *)(uintptr_t)(a))
#define REG8(a)  (*(volatile uint8_t *)(uintptr_t)(a))
#define SL6801_COUNTER_LO       SL6806_COUNTER_LO

/* ---- Bluetooth core, exchange memory, RF (bt-facts Q4; as SL6801) ---- */
#define RF_BASE                 0x40010000
#define BT_CORE_CTRL            0x40020000
#define BT_CORE_INTCNTL         0x4002000c
#define BT_CORE_STATUS          0x40020010
#define BT_CORE_ACK             0x40020018
#define BT_CORE_2C              0x4002002c
#define BT_CORE_RADIOPWRUPDN    0x40020080
#define BT_CORE_EM_WIN          0x400200c0
#define BT_CORE_118             0x40020118
#define BT_CORE_1B0             0x400201b0      /* not used by SL6806 stock */
#define BT_CORE_1E4             0x400201e4
#define BT_EM_BASE              0x40030000
#define BT_EM_END               0x40038000      /* measured: >= 32 KiB */
#define BT_EM_WIN_AREA          0x400313a8
#define BT_EM_CS_BASE           0x400302b0

/* ---- Interrupts ---- */
#define BT_IRQ                  26u
/* Software-pended scheduler line: the SL6801's spare line; that nothing
 * drives it on the SL6806 is checked at start (bt-yp4.c) */
#define BT_SCHED_IRQ            56u
#define BT_IRQ_PRIO             0x70u
#define BT_SCHED_PRIO           0xa0u

#define BT_NVIC_BIT(irq)        (1u << ((irq) & 31))
#define BT_NVIC_WORD(base, irq) ((base) + 4 * ((irq) >> 5))
#define BT_NVIC_IPR(irq)        (0xe000e400u + (irq))
#define BT_NVIC_ISPR0           0xe000e200u

void yp4_bt_irq_install(unsigned irq, void (*handler)(void));
static inline __attribute__((always_inline))
void yp3_irq_install(unsigned irq, void (*handler)(void))
{
    yp4_bt_irq_install(irq, handler);
}
static inline __attribute__((always_inline)) void yp3_irq_enable(unsigned irq)
{
    REG(BT_NVIC_WORD(SL6806_NVIC_ISER0, irq)) = BT_NVIC_BIT(irq);
}
static inline __attribute__((always_inline)) void yp3_irq_disable(unsigned irq)
{
    REG(BT_NVIC_WORD(SL6806_NVIC_ICER0, irq)) = BT_NVIC_BIT(irq);
}
static inline __attribute__((always_inline)) void yp3_irq_clear(unsigned irq)
{
    REG(BT_NVIC_WORD(SL6806_NVIC_ICPR0, irq)) = BT_NVIC_BIT(irq);
}
static inline __attribute__((always_inline)) void yp3_irq_pend(unsigned irq)
{
    REG(BT_NVIC_WORD(BT_NVIC_ISPR0, irq)) = BT_NVIC_BIT(irq);
}
static inline __attribute__((always_inline))
void yp3_irq_priority(unsigned irq, uint8_t prio)
{
    REG8(BT_NVIC_IPR(irq)) = prio;
}

#endif
