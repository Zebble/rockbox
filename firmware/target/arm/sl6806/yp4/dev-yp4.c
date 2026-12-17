/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 dev build: the dev block (dev-yp4.h) holds the run config and the
 * log ring; the return to the host is sl6806_return_to_rom(). */
#include "config.h"
#ifdef HAVE_BLUETOOTH
#include "bluetooth.h"
#include "pcm_mixer.h"
#include "pcm_sink.h"
#endif
#include "system.h"
#include "kernel.h"
#include "thread.h"
#include "../kernel/thread-internal.h"
#include "panic.h"
#include "devlog.h"
#include "dev-yp4.h"
#include "pmu-yp4.h"
#include "pcm.h"
#include "pcm-internal.h"
#include "flash-sl6806.h"
#include "core_alloc.h"
#include "lcd.h"
#include "file.h"
#include <stdlib.h>
#include <string.h>

struct log_header {
    uint32_t magic;
    uint32_t head;          /* bytes ever written; data[head % size] next */
    uint32_t size;
    uint32_t boots;
};

#define CFG_MAGIC_WORD (*(volatile uint32_t *)YP4_DEV_CFG)
#define CFG_TEXT       ((const char *)(YP4_DEV_CFG + 4))
#define LOG_HEADER     ((struct log_header *)YP4_DEV_LOG)
#define LOG_RING       ((char *)(YP4_DEV_LOG + YP4_DEV_LOG_HEADER))

static char config[YP4_DEV_CFG_BYTES];      /* this boot's copy */
static bool have_config;
static long return_tick;
static volatile bool return_asked;

bool dev_config(const char *key, char *buf, size_t size)
{
    return have_config &&
           devlog_config_find(config, sizeof config, key, buf, size);
}

void yp4_dev_init(void)
{
    struct log_header *h = LOG_HEADER;

    /* The config is taken once: a later boot without the host ignores it. */
    if (CFG_MAGIC_WORD == YP4_DEV_CFG_MAGIC) {
        memcpy(config, CFG_TEXT, sizeof config - 1);
        config[sizeof config - 1] = '\0';
        CFG_MAGIC_WORD = YP4_DEV_CFG_RUNNING;
        have_config = true;
    } else if (CFG_MAGIC_WORD == YP4_DEV_CFG_RUNNING) {
        /* A reset in the middle of the host's run (the watchdog): go back
         * to the host with the log, once the main build starts its watch */
        CFG_MAGIC_WORD = 0;
        return_asked = true;
    }
    /* A new header from the host (or none): a fresh ring. */
    if (h->magic != YP4_DEV_LOG_MAGIC || h->size != YP4_DEV_RING_BYTES) {
        h->magic = YP4_DEV_LOG_MAGIC;
        h->head = 0;
        h->size = YP4_DEV_RING_BYTES;
        h->boots = 0;
    }
    h->boots++;
    devlog_init(&h->head, LOG_RING, YP4_DEV_RING_BYTES);

    /* Started by the stock bootloader (no host): never return to ROM USB */
    char v[12];
    unsigned seconds = have_config ? YP4_DEV_DEFAULT_RETURN_S : 0;
    if (dev_config("return", v, sizeof v))
        seconds = atoi(v);
    return_tick = seconds ? current_tick + (long)seconds * HZ : 0;
    dev_log("--- boot %lu --- %s, run config %s, return %s%u s",
            (unsigned long)h->boots, MODEL_NAME,
            have_config ? "from the host" : "none",
            seconds ? "after " : "never (0) ", seconds);
    if (return_asked)
        dev_log("the host's run ended in a reset");
}

bool yp4_dev_from_host(void)
{
    return have_config;
}

bool yp4_dev_return_due(void)
{
    return return_asked ||
           (return_tick && TIME_AFTER(current_tick, return_tick));
}

void yp4_dev_return_to_host(void)
{
    dev_log("%s %ld", YP4_DEV_RETURN_LINE, current_tick);
    sl6806_return_to_rom();
}

/* The run config's key script, played in a thread of its own so the UI
 * sees the buttons it holds */
static char keys_script[256];
static long keys_stack[DEFAULT_STACK_SIZE / sizeof(long)];

static void keys_thread(void)
{
    sleep(HZ);                          /* after the screen is up */
    dev_log("keys: %s", keys_script);
    dev_keys(keys_script);
    dev_log("keys: done");
    for (;;)
        sleep(HZ);
}

void yp4_dev_start_keys(void)
{
    if (dev_config("keys", keys_script, sizeof keys_script))
        create_thread(keys_thread, keys_stack, sizeof keys_stack, 0,
                      "keys" IF_PRIO(, PRIORITY_USER_INTERFACE) IF_COP(, CPU));
}

#ifndef BOOTLOADER
/* The main build: back to the host when the run's time is up or the log
 * asked for it (the bring-up image checks in its own loop) */
static long watch_stack[DEFAULT_STACK_SIZE / sizeof(long)];

/* CPU time per thread: switch_thread() charges the time since its last
 * call to the thread it leaves (slot MAXTHREADS: the scheduler and idle);
 * interrupts count for the thread they interrupted */
unsigned long yp4_idle_us;
static unsigned long thread_us[MAXTHREADS + 1], account_t0;
/* each thread's longest run without yielding, and when (ms since boot) */
static unsigned long slice_max[MAXTHREADS + 1], slice_at[MAXTHREADS + 1];
static unsigned long thread_runs[MAXTHREADS + 1];

void thread_cpu_account(int slot)
{
    unsigned long now = sl6806_usec(), d = now - account_t0;
    int i = slot < 0 ? MAXTHREADS : slot;
    thread_us[i] += d;
    thread_runs[i]++;
    if (slot >= 0 && d > slice_max[i]) {
        slice_max[i] = d;
        slice_at[i] = now / 1000;
    }
    account_t0 = now;
}

/* Each thread's share of the next SECS seconds (0.5% or more) */
static void load_log(int secs)
{
    static unsigned long before[MAXTHREADS + 1];
    unsigned long i0 = yp4_idle_us, t0 = sl6806_usec();
    static unsigned long runs0[MAXTHREADS + 1];
    memcpy(before, thread_us, sizeof before);
    memcpy(runs0, thread_runs, sizeof runs0);
    memset(slice_max, 0, sizeof slice_max);
    sleep(secs * HZ);
    unsigned long all = sl6806_usec() - t0, idle = yp4_idle_us - i0;
    dev_log("load %lu ms: idle %lu.%lu%%", all / 1000, idle * 100 / all,
            idle * 1000 / all % 10);
    for (int i = 0; i <= MAXTHREADS; i++) {
        unsigned long us = thread_us[i] - before[i];
        if (i == MAXTHREADS)
            us -= idle;
        unsigned long runs = thread_runs[i] - runs0[i];
        if (us * 200 < all && runs == 0)
            continue;
        const char *name = i == MAXTHREADS ? "(scheduler)" : __thread_slot_entry(i)->name;
        dev_log("  %-12s %2lu.%lu%%, %lu runs, longest %lu us at %lu ms", name ? name : "?",
                us * 100 / all, us * 1000 / all % 10, runs, slice_max[i], slice_at[i]);
    }
}

/* xmem=probe: how much Bluetooth exchange memory exists (bt-rom-facts:
 * the ROM controller's layout needs 0x40030000..0x4003640c; stock FIRM
 * uses up to 0x40034430). BT clocks on first, as bt-facts "Clocks". */
#define XMEM_BASE 0x40030000u
#define XMEM_TEST 0x8000u

static void xmem_probe(void)
{
    REG(0x40080030) |= 0x10;            /* clock 0x29 */
    REG(0x40080074) |= 1u << 2;         /* gate 0x22 */
    REG(0x40080064) |= 1u << 2;
    REG(0x400800e8) |= 1u;              /* selector 0x1d */
    udelay(10);
    for (uint32_t o = 0; o < XMEM_TEST; o += 4) {
        if (!(o & 0x3ff))
            dev_log("xmem: writing %08lx", (unsigned long)(XMEM_BASE + o));
        REG(XMEM_BASE + o) = 0x5a000000u ^ (XMEM_BASE + o);
    }
    uint32_t bad = 0, first_bad = 0, last_good = 0;
    for (uint32_t o = 0; o < XMEM_TEST; o += 4) {
        uint32_t got = REG(XMEM_BASE + o);
        if (got == (0x5a000000u ^ (XMEM_BASE + o))) {
            last_good = XMEM_BASE + o;
        } else {
            if (!bad++) {
                first_bad = XMEM_BASE + o;
                dev_log("xmem: %08lx reads %08lx", (unsigned long)first_bad,
                        (unsigned long)got);
            }
        }
    }
    /* a second pattern, inverted, to catch stuck bits */
    uint32_t bad2 = 0;
    for (uint32_t o = 0; o < XMEM_TEST; o += 4)
        REG(XMEM_BASE + o) = ~(XMEM_BASE + o);
    for (uint32_t o = 0; o < XMEM_TEST; o += 4)
        if (REG(XMEM_BASE + o) != ~(XMEM_BASE + o) && XMEM_BASE + o < (first_bad ? first_bad : ~0u))
            bad2++;
    dev_log("xmem: %lu of %lu words bad, first bad %08lx, last good %08lx, "
            "inverted-pattern errors below first bad: %lu",
            (unsigned long)bad, (unsigned long)(XMEM_TEST / 4), (unsigned long)first_bad,
            (unsigned long)last_good, (unsigned long)bad2);
}

static long race_end;
static unsigned long race_strips;
static long race_stack[DEFAULT_STACK_SIZE / sizeof(long)];

static void lcd_race_thread(void)
{
    while (TIME_BEFORE(current_tick, race_end)) {
        lcd_update_rect(0, 100, LCD_WIDTH, 16);
        race_strips++;
        sleep(1);
    }
    thread_exit();
}

static void heap_log(void)
{
    char line[64];
    int n = core_get_num_blocks();
    dev_log("heap: %d blocks, %lu free, %lu allocatable", n,
            (unsigned long)core_available(), (unsigned long)core_allocatable());
    for (int i = 0; i < n; i++)
        if (core_print_block_at(i, line, sizeof line))
            dev_log("  %s", line);
}

/* A loop that runs from flash: sums and peaks over a RAM array */
static int16_t bench_buf[2048];

static int __attribute__((noinline)) bench_loop(void)
{
    int peak = 0, sum = 0;
    for (unsigned i = 0; i < ARRAYLEN(bench_buf); i++) {
        int x = bench_buf[i] < 0 ? -bench_buf[i] : bench_buf[i];
        sum += x;
        if (x > peak)
            peak = x;
    }
    return peak + sum;
}

static volatile int bench_sink;

static unsigned long bench_us(void)
{
    uint32_t t = sl6806_usec();
    for (int i = 0; i < 10; i++)
        bench_sink = bench_loop();
    return sl6806_usec() - t;
}

static void xip_bench(void)
{
    for (unsigned i = 0; i < ARRAYLEN(bench_buf); i++)
        bench_buf[i] = (int16_t)(i * 37);
    sl6806_flash_cache(false);
    unsigned long off = bench_us();
    sl6806_flash_cache(true);
    unsigned long on = bench_us();
    dev_log("xip: 10 x %u samples from flash: %lu us with the block off, %lu us on"
            " (cfg %08lx ctrl %08lx)", (unsigned)ARRAYLEN(bench_buf), off, on,
            (unsigned long)*(volatile uint32_t *)SL6806_XCACHE_CFG,
            (unsigned long)*(volatile uint32_t *)SL6806_XCACHE_CTRL);
}

/* 441 frames = 10 cycles of 1 kHz at 44.1 kHz, -20 dBFS, both channels */
static int16_t tone_buf[441 * 2];

static void tone_more(const void **start, size_t *size)
{
    *start = tone_buf;
    *size = sizeof tone_buf;
}

static void tone_play(int seconds)
{
    /* sin by a recurrence: no libm */
    float c = 0.98986747f, s1 = 0.0f, s2 = -0.14199432f;   /* cos(w), sin(0), sin(-w) */
    for (int i = 0; i < 441; i++) {
        float s0 = 2.0f * c * s1 - s2;
        s2 = s1;
        s1 = s0;
        int16_t x = (int16_t)(s2 * 3277.0f);
        tone_buf[2 * i] = tone_buf[2 * i + 1] = x;
    }
    /* the time to scan the buffer with the codec idle: code speed */
    uint32_t t = sl6806_usec();
    int peak = 0;
    for (unsigned i = 0; i < ARRAYLEN(tone_buf); i++) {
        int x = tone_buf[i] < 0 ? -tone_buf[i] : tone_buf[i];
        if (x > peak)
            peak = x;
    }
    dev_log("tone: peak %d; scanning %u samples took %lu us", peak,
            (unsigned)ARRAYLEN(tone_buf), (unsigned long)(sl6806_usec() - t));
    dev_log("tone: 1 kHz, -20 dBFS, %d s", seconds);
    pcm_play_data(tone_more, NULL, tone_buf, sizeof tone_buf);
    for (int i = 0; i < seconds; i++) {
        sleep(HZ);
        if (i >= 3 && (i + 1) % 30)
            continue;                   /* long runs: every 30 s */
        const struct yp4_pcm_stats *st = yp4_pcm_stats();
        dev_log("tone: codec %s, status %08lx, %u irqs (%u without done), %u chunks,"
                " %lu bytes, handler up to %lu us (mean %lu), PCM callback up to"
                " %lu us, start up to %lu us",
                st->ready ? "up" : "FAILED", (unsigned long)st->status, st->irqs,
                st->no_done, st->chunks, st->bytes, st->handler_max,
                st->irqs ? st->handler_total / st->irqs : 0, st->callback_max,
                st->start_max);
    }
    pcm_play_stop();
    dev_log("tone: stopped");
}

#ifdef HAVE_BLUETOOTH
/* Wait up to `seconds` for the stack's status to reach `want` */
static bool bt_wait_status(enum bt_status want, int seconds)
{
    for (int i = 0; i < seconds * 10; i++) {
        if (bt_status() >= want)
            return true;
        sleep(HZ / 10);
    }
    return false;
}

/* bt=a2dp with btpeer=ADDR (a sink, e.g. arb bt-peer pcsink): stack on,
 * connect, the Bluetooth sink, the test tone for btsecs= s (default 20),
 * then back to the built-in output and off. btsrc=play: no tone, whatever
 * play= is playing moves to Bluetooth for those seconds instead.
 * btforget=1: pair afresh (forget the peer's key first). Logs
 * states, no addresses. */
static void bt_a2dp_test(void)
{
    char peer[BT_ADDR_STR], secs[8];
    bt_addr_t addr;
    if (!dev_config("btpeer", peer, sizeof peer) || !bt_addr_parse(peer, &addr)) {
        dev_log("bt a2dp: btpeer=ADDR missing or bad");
        return;
    }
    int seconds = dev_config("btsecs", secs, sizeof secs) ? atoi(secs) : 20;
    long t = current_tick;
    dev_log("bt a2dp: power on: %d", bt_power(true));
    if (!bt_wait_status(BT_STATUS_ON, 20)) {
        dev_log("bt a2dp: not on after 20 s (status %d)", bt_status());
        return;
    }
    dev_log("bt a2dp: on after %ld ms", (current_tick - t) * 1000 / HZ);
    char fg[4];
    if (dev_config("btforget", fg, sizeof fg) && fg[0] == '1')
        dev_log("bt a2dp: forget the peer's key first: %d", bt_forget(&addr));
    t = current_tick;
    dev_log("bt a2dp: connect: %d", bt_connect(&addr));
    if (!bt_wait_status(BT_STATUS_CONNECTED, 40)) {
        dev_log("bt a2dp: not connected after 40 s (status %d)", bt_status());
    } else {
        dev_log("bt a2dp: connected after %ld ms", (current_tick - t) * 1000 / HZ);
        dev_log("bt a2dp: sink bt: %d", mixer_switch_sink(PCM_SINK_BT));
        char src[8];
        if (dev_config("btsrc", src, sizeof src) && !strcmp(src, "play")) {
            for (int i = 0; i < seconds; i += 10) {
                sleep(10 * HZ);
                dev_log("bt a2dp: %d s, status %d", i + 10, bt_status());
            }
        } else {
            tone_play(seconds);
        }
        dev_log("bt a2dp: status %d at the end", bt_status());
        dev_log("bt a2dp: sink builtin: %d", mixer_switch_sink(PCM_SINK_BUILTIN));
        bt_disconnect();
    }
    sleep(HZ);
    bt_power(false);
    dev_log("bt a2dp: off");
}
#endif

static void watch_thread(void)
{
    char v[16];
    /* crash=panic: test that a panic gets back to the host */
    if (dev_config("crash", v, sizeof v) && !strcmp(v, "panic")) {
        sleep(2 * HZ);
        panicf("crash=panic test");
    }
    /* crash=reboot: the reboot a run without the host takes (through the
     * stock bootloader into the FIRM slot) */
    if (dev_config("crash", v, sizeof v) && !strcmp(v, "reboot")) {
        sleep(2 * HZ);
        dev_log("crash=reboot: rebooting through the bootloader");
        disable_irq();
        yp4_reboot();
    }
    /* hang=irqoff: interrupts off and spin, for the watchdog's reset */
    if (dev_config("hang", v, sizeof v) && !strcmp(v, "irqoff")) {
        sleep(2 * HZ);
        dev_log("hang=irqoff: interrupts off, spinning");
        disable_irq();
        for (;;)
            ;
    }
    /* wdt=measureN[f|a]: arm the watchdog IRQ-only (its IRQ masked, so it
     * only pends), unfed, and time it to the pending bit for codes 0..N,
     * at most 2 s each; each step logged first. Between codes the expiry
     * is cleared with the feed key (f), a 1 to +0x04 (a), the enable bit
     * off and on (e), or the feed key right after arming (r), or not */
    if (dev_config("wdt", v, sizeof v) && !strncmp(v, "measure", 7)) {
        unsigned last = v[7] ? (unsigned)atoi(v + 7) : 3;
        char clear = v[7] && v[8] ? v[8] : 0;
        sleep(HZ);
        uint32_t cal = (REG(SL6806_AON_84) << 8 & 0x1ffff00u) |
                       (REG(SL6806_AON_88) & 0xffu);
        dev_log("wdt: AON+0x84 %08lx +0x88 %08lx cal %08lx, before: "
                "enable %08lx config %08lx run %08lx",
                (unsigned long)REG(SL6806_AON_84),
                (unsigned long)REG(SL6806_AON_88), (unsigned long)cal,
                (unsigned long)REG(SL6806_WDT_ENABLE),
                (unsigned long)REG(SL6806_WDT_CONFIG),
                (unsigned long)REG(SL6806_WDT_RUN));
        REG(SL6806_NVIC_ICER0) = 1u << SL6806_WDT_IRQ;
        for (unsigned code = 0; code <= last; code++) {
            dev_log("wdt: code %u: stop, clear pending", code);
            REG(SL6806_WDT_RUN) = 0;
            if (clear == 'f') {
                dev_log("wdt: code %u: feed", code);
                REG(SL6806_WDT_FEED) = SL6806_WDT_FEED_KEY;
            } else if (clear == 'a') {
                dev_log("wdt: code %u: 1 to +0x04", code);
                REG(SL6806_WDT_ACK) = 1;
            } else if (clear == 'e') {
                dev_log("wdt: code %u: enable off", code);
                REG(SL6806_WDT_ENABLE) &= ~1u;
            }
            REG(SL6806_NVIC_ICPR0) = 1u << SL6806_WDT_IRQ;
            int pend = !!(REG(SL6806_NVIC_ISPR0) & 1u << SL6806_WDT_IRQ);
            dev_log("wdt: code %u: pending after the clear: %d; arming", code, pend);
            int old = disable_irq_save();
            REG(SL6806_WDT_ENABLE) |= 1;
            REG(SL6806_WDT_CONFIG) = SL6806_WDT_IRQ_ONLY;
            REG(SL6806_WDT_RUN) = code << 4 | 1;
            if (cal)
                REG(SL6806_WDT_CAL) = cal;
            if (clear == 'r') {
                REG(SL6806_WDT_FEED) = SL6806_WDT_FEED_KEY;
                REG(SL6806_NVIC_ICPR0) = 1u << SL6806_WDT_IRQ;
            }
            uint32_t t0 = sl6806_usec(), t = 0;
            while (!(REG(SL6806_NVIC_ISPR0) & 1u << SL6806_WDT_IRQ) &&
                   (t = sl6806_usec() - t0) < 2000000u)
                ;
            REG(SL6806_WDT_RUN) = 0;
            restore_irq(old);
            dev_log("wdt: code %u: %s after %lu us", code,
                    t < 2000000u ? "pending" : "nothing", (unsigned long)t);
            sleep(HZ / 10);
        }
        dev_log("wdt: done");
    }
    /* wdt=timeA-B: time codes A..B with interrupts on (polling between
     * sleeps, at most 30 s each), config 0x2004 with its IRQ masked so it
     * only pends. Before each: stop, a 1 to +0x04, 10 ms for the slow
     * clock, clear the NVIC pending bit, check it stays clear */
    if (dev_config("wdt", v, sizeof v) && !strncmp(v, "time", 4)) {
        unsigned first = atoi(v + 4), last = first;
        char *dash = strchr(v + 4, '-');
        if (dash)
            last = atoi(dash + 1);
        uint32_t cal = (REG(SL6806_AON_84) << 8 & 0x1ffff00u) |
                       (REG(SL6806_AON_88) & 0xffu);
        sleep(HZ);
        REG(SL6806_NVIC_ICER0) = 1u << SL6806_WDT_IRQ;
        for (unsigned code = first; code <= last; code++) {
            REG(SL6806_WDT_RUN) = 0;
            REG(SL6806_WDT_ACK) = 1;
            sleep(HZ / 100 + 1);
            REG(SL6806_NVIC_ICPR0) = 1u << SL6806_WDT_IRQ;
            sleep(HZ / 100 + 1);
            int pend = !!(REG(SL6806_NVIC_ISPR0) & 1u << SL6806_WDT_IRQ);
            REG(SL6806_WDT_ENABLE) |= 1;
            REG(SL6806_WDT_CONFIG) = SL6806_WDT_IRQ_ONLY;
            REG(SL6806_WDT_RUN) = code << 4 | 1;
            if (cal)
                REG(SL6806_WDT_CAL) = cal;
            uint32_t t0 = sl6806_usec(), t = 0;
            bool fired = false;
            while ((t = sl6806_usec() - t0) < 30000000u) {
                if (REG(SL6806_NVIC_ISPR0) & 1u << SL6806_WDT_IRQ) {
                    fired = true;
                    break;
                }
                sleep(1);
            }
            REG(SL6806_WDT_RUN) = 0;
            dev_log("wdt: code %u: pending before %d, %s after %lu ms", code,
                    pend, fired ? "pending" : "nothing", (unsigned long)t / 1000);
        }
        REG(SL6806_WDT_ACK) = 1;
        REG(SL6806_NVIC_ICPR0) = 1u << SL6806_WDT_IRQ;
        dev_log("wdt: done");
    }

    /* wdt=feed: code 2 (0.66 s), IRQ-only and masked: fed every 10 ms
     * for 3 s (it must not pend), then unfed (time to pending), then left
     * expired 15 s with interrupts on (a second stage would reset) */
    if (dev_config("wdt", v, sizeof v) && !strcmp(v, "feed")) {
        uint32_t cal = (REG(SL6806_AON_84) << 8 & 0x1ffff00u) |
                       (REG(SL6806_AON_88) & 0xffu);
        sleep(HZ);
        REG(SL6806_NVIC_ICER0) = 1u << SL6806_WDT_IRQ;
        REG(SL6806_WDT_RUN) = 0;
        REG(SL6806_WDT_ACK) = 1;
        sleep(HZ / 100 + 1);
        REG(SL6806_NVIC_ICPR0) = 1u << SL6806_WDT_IRQ;
        REG(SL6806_WDT_ENABLE) |= 1;
        REG(SL6806_WDT_CONFIG) = SL6806_WDT_IRQ_ONLY;
        REG(SL6806_WDT_RUN) = 2u << 4 | 1;
        if (cal)
            REG(SL6806_WDT_CAL) = cal;
        uint32_t t0 = sl6806_usec();
        int pended = 0;
        while (sl6806_usec() - t0 < 3000000u) {
            REG(SL6806_WDT_FEED) = SL6806_WDT_FEED_KEY;
            if (REG(SL6806_NVIC_ISPR0) & 1u << SL6806_WDT_IRQ)
                pended++;
            sleep(1);
        }
        dev_log("wdt: fed 3 s every tick: pending seen %d times", pended);
        t0 = sl6806_usec();
        uint32_t t = 0;
        while (!(REG(SL6806_NVIC_ISPR0) & 1u << SL6806_WDT_IRQ) &&
               (t = sl6806_usec() - t0) < 5000000u)
            sleep(1);
        dev_log("wdt: unfed: pending after %lu ms; now 15 s expired, "
                "interrupts on", (unsigned long)t / 1000);
        sleep(15 * HZ);
        dev_log("wdt: no reset after 15 s expired");
        REG(SL6806_WDT_RUN) = 0;
        REG(SL6806_WDT_ACK) = 1;
        sleep(HZ / 100 + 1);
        REG(SL6806_NVIC_ICPR0) = 1u << SL6806_WDT_IRQ;
        dev_log("wdt: done");
    }

    /* pcm=SECONDS: the PCM driver's counters every 2 s for that long */
    if (dev_config("pcm", v, sizeof v))
        for (int t = 0; t < atoi(v); t += 2) {
            sleep(2 * HZ);
            const struct yp4_pcm_stats *st = yp4_pcm_stats();
            dev_log("pcm: %u starts, %u dry, %u irqs, %lu bytes, handler up to %lu us,"
                    " %u gaps, latest start %ld us late", st->starts, st->dry, st->irqs,
                    st->bytes, st->handler_max, st->gaps, st->late_max);
        }

    /* load=SECONDS: CPU share per thread over that long, after 8 s */
    if (dev_config("load", v, sizeof v)) {
        sleep(8 * HZ);
        load_log(atoi(v));
    }

    /* heap=SECONDS: the heap's blocks after that long */
    if (dev_config("heap", v, sizeof v)) {
        sleep(atoi(v) * HZ);
        heap_log();
    }

    /* xip=bench: code from flash, with the block in front of the window
     * off and then on */
    if (dev_config("xip", v, sizeof v) && !strcmp(v, "bench"))
        xip_bench();

#ifdef HAVE_BLUETOOTH
    /* bt=version: the ROM controller answers HCI (bt-yp4.c) */
    if (dev_config("bt", v, sizeof v) && !strcmp(v, "version")) {
        extern void yp4_bt_dev_version(void);
        sleep(2 * HZ);
        yp4_bt_dev_version();
    }
    if (dev_config("bt", v, sizeof v) && !strcmp(v, "a2dp")) {
        sleep(3 * HZ);
        bt_a2dp_test();
    }
    if (dev_config("bt", v, sizeof v) && !strcmp(v, "scan")) {
        extern void yp4_bt_dev_scan(unsigned seconds);
        sleep(2 * HZ);
        yp4_bt_dev_scan(60);
    }
#endif

    /* xmem=probe: the Bluetooth exchange memory's size */
    if (dev_config("xmem", v, sizeof v) && !strcmp(v, "probe")) {
        sleep(2 * HZ);
        xmem_probe();
    }

    /* lcd=race: two threads updating the screen at once for 10 s (a frame's
     * DMA yields; the driver's lock keeps them apart) */
    if (dev_config("lcd", v, sizeof v) && !strcmp(v, "race")) {
        sleep(3 * HZ);
        race_end = current_tick + 10 * HZ;
        create_thread(lcd_race_thread, race_stack, sizeof race_stack, 0,
                      "lcdrace" IF_PRIO(, PRIORITY_USER_INTERFACE) IF_COP(, CPU));
        unsigned long n = 0;
        while (TIME_BEFORE(current_tick, race_end)) {
            lcd_update();
            n++;
            sleep(1);
        }
        sleep(HZ / 5);
        dev_log("lcd race: %lu full updates, %lu strips", n, race_strips);
    }

    /* pmu=keyprobe: read PMU 0x00..0x7f (not the event registers 0x30,
     * 0x31, 0x4a) every 20 ms for 30 s, log each byte that changes: find
     * a power-key level bit */
    if (dev_config("pmu", v, sizeof v) && !strcmp(v, "keyprobe")) {
        static uint8_t last[0x80];
        static bool seen[0x80];
        sleep(2 * HZ);
        dev_log("keyprobe: start");
        long end = current_tick + 30 * HZ;
        while (TIME_BEFORE(current_tick, end)) {
            if (yp4_pmu_try_lock()) {
                for (unsigned r = 0; r < 0x80; r++) {
                    uint8_t b;
                    if (r == 0x30 || r == 0x31 || r == 0x4a ||
                        !yp4_pmu_read(r, &b))
                        continue;
                    if (seen[r] && b != last[r])
                        dev_log("keyprobe: %02x %02x -> %02x at %ld", r,
                                last[r], b, current_tick);
                    last[r] = b;
                    seen[r] = true;
                }
                yp4_pmu_unlock();
            }
            sleep(HZ / 50);
        }
        dev_log("keyprobe: end");
    }

    /* lcd=bench: time full-screen updates */
    if (dev_config("lcd", v, sizeof v) && !strcmp(v, "bench")) {
        sleep(3 * HZ);
        uint32_t t = sl6806_usec();
        for (int i = 0; i < 10; i++)
            lcd_update();
        dev_log("lcd: full update %lu us", (unsigned long)(sl6806_usec() - t) / 10);
    }

    /* audio=tone: 1 kHz at -20 dBFS through the PCM path for 5 s */
    if (dev_config("audio", v, sizeof v) && !strcmp(v, "tone")) {
        sleep(2 * HZ);
        tone_play(5);
    }
    while (!yp4_dev_return_due())
        sleep(HZ / 5);
    yp4_dev_return_to_host();
}

/* From the tick: no thread has taken the run back. Threads run on the
 * process stack; what it holds says where the running one is. */
static void hang_tick(void)
{
    if (!return_tick || TIME_BEFORE(current_tick, return_tick + YP4_DEV_HANG_S * HZ))
        return;
    const uint32_t *psp;
    asm volatile ("mrs %0, psp" : "=r"(psp));
    dev_log("HUNG: thread %s, pc %08lx lr %08lx", __running_self_entry()->name,
            (unsigned long)psp[6], (unsigned long)psp[5]);
    yp4_dev_return_to_host();
}

void yp4_dev_start_watch(void)
{
    tick_add_task(hang_tick);
    create_thread(watch_thread, watch_stack, sizeof watch_stack, 0,
                  "dev return" IF_PRIO(, PRIORITY_REALTIME) IF_COP(, CPU));
    /* No key script here: the full build's dev shell starts it
     * (apps/dev_shell.c), the bootloader calls yp4_dev_start_keys() */
}
#endif

void dev_feed(void)
{
}

void dev_return(void)
{
    return_asked = true;
}

void dev_return_now(void)
{
    yp4_dev_return_to_host();
}

bool dev_code_address(uint32_t addr)
{
    extern char __text_start[], __text_end[];
    return addr >= (uint32_t)__text_start && addr < (uint32_t)__text_end;
}

unsigned dev_trace_copy(uint32_t *out, unsigned n)
{
    (void)out; (void)n;
    return 0;
}

uint32_t dev_usec(void)
{
    return sl6806_usec();
}

void dev_target_boot(void)
{
#ifdef HAVE_BATTLOG
    /* battlog=arm: create an empty /battlog.csv (if none), which arms the
     * battery log (apps/battlog.c) from this boot on; battlog=status: its size */
    char v[16];
    if (dev_config("battlog", v, sizeof v)) {
        int fd = open("/battlog.csv", O_RDONLY);
        if (fd < 0 && !strcmp(v, "arm")) {
            fd = open("/battlog.csv", O_WRONLY | O_CREAT, 0666);
            dev_log("battlog: /battlog.csv %s", fd >= 0 ? "created" : "not created");
        } else if (fd >= 0)
            dev_log("battlog: /battlog.csv exists, %ld bytes", (long)lseek(fd, 0, SEEK_END));
        else
            dev_log("battlog: no /battlog.csv");
        if (fd >= 0)
            close(fd);
    }
#endif
}

const struct dev_cmd *dev_target_cmd(size_t i)
{
    (void)i;
    return NULL;
}
