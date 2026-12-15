/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 (SL6806) side of the shared Bluetooth driver (sl6801/yp3/bt-*.c):
 * the clock-gate helpers bt-rf uses and the interrupt trampolines. The
 * radio, its calibration and the settings store are the shared bt-rf. */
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

/* ---- Clock gates for bt-rf: as sl6801_clock_gate_enable() on the
 * SL6801. Stock sets the request word, then the second word (0x74, then
 * 0x64 for gate 0x22) and does not poll; this polls as the YP3 does. ---- */
#define GATE_POLLS      100000u

bool sl6801_clock_gate_enable(unsigned id)
{
    const uint32_t req = CLK_GATE_REQ(id), ack = CLK_GATE_ACK(id);
    const uint32_t bit = CLK_GATE_BIT(id);
    int old = disable_irq_save();
    bool ready = (REG(req) & bit) && (REG(ack) & bit);
    if (!ready) {
        REG(req) = REG(req) | bit;
        REG(ack) = REG(ack) | bit;
        __asm__ volatile("dsb" ::: "memory");
    }
    restore_irq(old);
    for (unsigned polls = 0; !ready && polls < GATE_POLLS; ++polls)
        ready = REG(ack) & bit;
    if (!ready)
        dev_log("clock gate %u: no ack", id);
    return ready;
}

void sl6801_clock_gate_disable(unsigned id)
{
    const uint32_t bit = CLK_GATE_BIT(id);
    int old = disable_irq_save();
    REG(CLK_GATE_ACK(id)) = REG(CLK_GATE_ACK(id)) & ~bit;
    REG(CLK_GATE_REQ(id)) = REG(CLK_GATE_REQ(id)) & ~bit;
    restore_irq(old);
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
    static const uint8_t bdaddr_done[] = { 0x04, 0x0e, 0x0a, 0x01, 0x09, 0x10 };
    if (len == 13 && !memcmp(p, bdaddr_done, sizeof bdaddr_done)) {
        bool zero = true;               /* the address itself stays out */
        for (int i = 7; i < 13; i++)
            zero &= !p[i];
        dev_log("bt rx Read_BD_ADDR: status %u, address %s", p[6],
                zero ? "zero" : "set");
        events++;
        return;
    }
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
    /* the settings store: format only, no values */
    const volatile uint8_t *ps = (const volatile uint8_t *)BT_PSMP_BASE;
    unsigned recs = 0, off = 0;
    while (off + 12 <= 0x4000 && ps[off] == 0x55 && ps[off + 1] == 0xaa) {
        off += 12 + ps[off + 11] + (ps[off + 7] | ps[off + 8] << 8);
        recs++;
    }
    uint8_t tmp[8];
    dev_log("bt psmp: head %02x %02x, %u records walked, bt_addr %d, "
            "freq_drift %d", ps[0], ps[1], recs,
            bt_yp3_psmp_read("bt_addr", tmp, 6),
            bt_yp3_psmp_read("freq_drift", tmp, 4));
    uint32_t t = sl6806_usec();
    if (!bt_drv_open(log_packet)) {
        dev_log("bt: open failed");
        return;
    }
    dev_log("bt: open in %lu us", (unsigned long)(sl6806_usec() - t));
    dev_log("bt: ahb %08lx, rf ctrl %08lx, rf 280 %08lx",
            (unsigned long)REG(0x40080048), (unsigned long)REG(RF_BASE),
            (unsigned long)REG(RF_BASE + 0x280));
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
