/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 (SL6806) side of the shared Bluetooth driver (sl6801/yp3/bt-*.c):
 * the BT clocks, the interrupt trampolines, and for now stand-ins for the
 * radio (no RF set-up or calibration yet: the controller answers HCI
 * without it, it cannot transmit) and the settings store (no BD_ADDR read:
 * the controller keeps its default). */
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "bt_drv.h"
#include "../../sl6801/yp3/bt-yp3.h"
#include "bt-target.h"

/* ---- Clocks (re-yp4 bt-facts "Clocks"): clock 0x29 (a PLL1 divider
 * gate), gate 0x22 (set in 0x74, then 0x64), selector 0x1d. Stock leaves
 * them on after boot. ---- */
#define CLK_PLL_DIV     0x40080030
#define CLK_PLL_DIV_29  0x10u
#define CLK_GATE_74     0x40080074
#define CLK_GATE_64     0x40080064
#define CLK_GATE_22     (1u << 2)
#define CLK_SEL_1D      0x400800e8
#define CLK_SEL_ENABLE  1u

bool bt_yp3_clocks_on(void)
{
    REG(CLK_PLL_DIV) |= CLK_PLL_DIV_29;
    REG(CLK_GATE_74) |= CLK_GATE_22;
    REG(CLK_GATE_64) |= CLK_GATE_22;
    REG(CLK_SEL_1D) |= CLK_SEL_ENABLE;
    return true;
}

/* Stand-ins until the radio is ported: clocks only */
bool bt_rf_yp3_init(void)
{
    dev_log("bt rf: clocks only (no RF set-up yet)");
    return bt_yp3_clocks_on();
}

void bt_rf_yp3_off(void)
{
    /* stock never gates the BT clocks; nor does this yet */
}

int bt_yp3_psmp_read(const char *name, void *buf, size_t size)
{
    (void)name; (void)buf; (void)size;
    return -1;
}

void bt_drv_cal_attach(void *buf, size_t size, size_t len)
{
    (void)buf; (void)size; (void)len;
}

size_t bt_drv_cal_fresh(void)
{
    return 0;
}

/* ---- Interrupt trampolines (vectors-sl6806.S: IRQ 26 and 56) ---- */
static void (*bt_irq_handler)(void);
static void (*bt_sched_handler)(void);

void yp4_bt_irq_install(unsigned irq, void (*handler)(void))
{
    if (irq == BT_IRQ)
        bt_irq_handler = handler;
    else if (irq == BT_SCHED_IRQ)
        bt_sched_handler = handler;
}

void sl6806_bt_irq(void)
{
    if (bt_irq_handler)
        bt_irq_handler();
}

void sl6806_bt_sched_irq(void)
{
    if (bt_sched_handler)
        bt_sched_handler();
}

#ifdef YP4_DEV
/* bt=version: open the controller, send HCI commands, log the events */
static volatile unsigned events;

static void log_packet(const void *pkt, size_t len)
{
    const uint8_t *p = pkt;
    char hex[3 * 24 + 1];
    size_t n = len < 24 ? len : 24;
    for (size_t i = 0; i < n; i++)
        snprintf(hex + 3 * i, 4, "%02x ", p[i]);
    hex[3 * n] = '\0';
    dev_log("bt rx %u bytes: %s%s", (unsigned)len, hex, len > n ? "..." : "");
    events++;
}

static void send_cmd(const char *what, const uint8_t *pkt, size_t len)
{
    unsigned before = events;
    bool ok = bt_drv_send(pkt, len);
    for (int i = 0; i < HZ && events == before; i++)
        sleep(1);
    dev_log("bt tx %s: %s, %s", what, ok ? "sent" : "refused",
            events != before ? "answered" : "no answer in 1 s");
}

void yp4_bt_dev_version(void)
{
    uint32_t ispr = REG(BT_NVIC_WORD(BT_NVIC_ISPR0, BT_SCHED_IRQ));
    dev_log("bt: line %u pending before start: %s", BT_SCHED_IRQ,
            ispr & BT_NVIC_BIT(BT_SCHED_IRQ) ? "YES (not spare?)" : "no");
    uint32_t t = sl6806_usec();
    if (!bt_drv_open(log_packet)) {
        dev_log("bt: open failed");
        return;
    }
    dev_log("bt: open in %lu us", (unsigned long)(sl6806_usec() - t));
    static const uint8_t reset[] = { 0x01, 0x03, 0x0c, 0x00 };
    static const uint8_t version[] = { 0x01, 0x01, 0x10, 0x00 };
    static const uint8_t bdaddr[] = { 0x01, 0x09, 0x10, 0x00 };
    static const uint8_t bufsize[] = { 0x01, 0x05, 0x10, 0x00 };
    send_cmd("HCI_Reset", reset, sizeof reset);
    send_cmd("Read_Local_Version", version, sizeof version);
    send_cmd("Read_BD_ADDR", bdaddr, sizeof bdaddr);
    send_cmd("Read_Buffer_Size", bufsize, sizeof bufsize);
    bt_drv_close();
    dev_log("bt: closed, %u events", events);
}
#endif
