/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 bring-up image: run from SRAM (arb yp4 load / arb yp4 run). Shows the
 * logo, the version and a running tick, logs to the dev ring, and returns to
 * ROM USB after the run's time (dev-yp4.c). Not a boot loader yet. */
#include "system.h"
#include "kernel.h"
#include "kernel/kernel-internal.h"
#include "lcd.h"
#include "backlight.h"
#include "button.h"
#include "power.h"
#include "font.h"
#include "common.h"
#include "rbversion.h"
#include "devlog.h"
#include "dev-yp4.h"
#include "adc.h"
#include "sd.h"
#include "sdmmc.h"
#include "crc32.h"
#include <string.h>
#include <stdlib.h>

void show_logo(void);

/* SD check: init, the MBR's signature, then 1 MiB read and timed. Reads only. */
static uint8_t sd_buf[32 * 1024] __attribute__((aligned(4)));

static void sd_check(void)
{
    uint32_t t0 = dev_usec();
    int rc = sd_init();
    dev_log("sd_init: rc %d in %lu us", rc, (unsigned long)(dev_usec() - t0));
    if (rc) {
        printf("SD: init failed (%d)", rc);
        return;
    }
    tCardInfo *ci = card_get_info(0);
    rc = sd_read_sectors(0, 1, sd_buf);
    dev_log("sector 0: rc %d, signature %02x %02x, partition 1 type %02x at %lu",
            rc, sd_buf[510], sd_buf[511], sd_buf[450],
            (unsigned long)(sd_buf[454] | sd_buf[455] << 8 |
                            sd_buf[456] << 16 | (uint32_t)sd_buf[457] << 24));
    uint32_t part = sd_buf[454] | sd_buf[455] << 8 | sd_buf[456] << 16 |
                    (uint32_t)sd_buf[457] << 24;
    if (rc == 0 && part && sd_read_sectors(part, 1, sd_buf) == 0)
        dev_log("partition 1 boot sector: \"%.8s\" \"%.8s\", signature %02x %02x",
                (const char *)sd_buf + 3, (const char *)sd_buf + 82,
                sd_buf[510], sd_buf[511]);
    t0 = dev_usec();
    for (int i = 0; i < 32 && rc == 0; i++)
        rc = sd_read_sectors(64 + i * 64, 64, sd_buf);
    uint32_t us = dev_usec() - t0;
    dev_log("read 1 MiB: rc %d in %lu us (%lu KiB/s)", rc, (unsigned long)us,
            us ? (unsigned long)(1024ull * 1000000 / us) : 0);
    printf("SD: %lu MiB, %lu KiB/s", (unsigned long)(ci->numblocks / 2048),
           us ? (unsigned long)(1024ull * 1000000 / us) : 0);
}

/* SD write check (run setting sdtest=write): in the gap before the first
 * partition, and only over sectors that read as zeros (or as this test's
 * own data), which it leaves as zeros.
 * A single-block write, a multi-block write, a read-back compare. */
#define WT_SECTOR 16384u
#define WT_COUNT  64u           /* 32 KiB, sd_buf's size */

static bool all_zero(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (p[i])
            return false;
    return true;
}

static uint8_t pattern(size_t i)
{
    return (uint8_t)(i * 7 + (i >> 9));
}

/* Every sector zero or this test's own pattern (left by an interrupted run) */
static bool ours(const uint8_t *p, size_t n)
{
    for (size_t sec = 0; sec < n; sec += 512) {
        if (all_zero(p + sec, 512))
            continue;
        for (size_t i = sec; i < sec + 512; i++)
            if (p[i] != pattern(i))
                return false;
    }
    return true;
}

static void sd_write_check(void)
{
    const size_t bytes = WT_COUNT * 512;
    if (sd_read_sectors(0, 1, sd_buf) || sd_buf[510] != 0x55 || sd_buf[511] != 0xaa) {
        dev_log("sd write check: no MBR, not writing");
        return;
    }
    uint32_t first = sd_buf[454] | sd_buf[455] << 8 | sd_buf[456] << 16 |
                     (uint32_t)sd_buf[457] << 24;
    if (sd_buf[450] == 0xee || first < WT_SECTOR + WT_COUNT) {
        dev_log("sd write check: GPT or partition at %lu, not writing",
                (unsigned long)first);
        return;
    }
    if (sd_read_sectors(WT_SECTOR, WT_COUNT, sd_buf) || !ours(sd_buf, bytes)) {
        dev_log("sd write check: %u+%u not zeros or this test's data, not writing",
                WT_SECTOR, WT_COUNT);
        return;
    }
    for (size_t i = 0; i < bytes; i++)
        sd_buf[i] = pattern(i);
    uint32_t t0 = dev_usec();
    int rc = sd_write_sectors(WT_SECTOR, 1, sd_buf);
    uint32_t single_us = dev_usec() - t0;
    t0 = dev_usec();
    if (rc == 0)
        rc = sd_write_sectors(WT_SECTOR + 1, WT_COUNT - 1, sd_buf + 512);
    uint32_t multi_us = dev_usec() - t0;
    static uint8_t back[WT_COUNT * 512] __attribute__((aligned(4)));
    int rrc = rc ? rc : sd_read_sectors(WT_SECTOR, WT_COUNT, back);
    size_t bad = 0;
    for (size_t i = 0; rrc == 0 && i < bytes; i++)
        bad += back[i] != sd_buf[i];
    dev_log("sd write: rc %d (1 block %lu us, %u blocks %lu us), read back rc %d, "
            "%lu bytes differ", rc, (unsigned long)single_us, WT_COUNT - 1,
            (unsigned long)multi_us, rrc, (unsigned long)bad);
    memset(sd_buf, 0, bytes);
    rc = sd_write_sectors(WT_SECTOR, WT_COUNT, sd_buf);
    rrc = rc ? rc : sd_read_sectors(WT_SECTOR, WT_COUNT, back);
    dev_log("sd restore zeros: rc %d, read back rc %d, %s", rc, rrc,
            rrc == 0 && all_zero(back, bytes) ? "all zero" : "NOT ZERO");
    printf("SD write: %s", bad == 0 && rrc == 0 ? "ok" : "FAILED");
}

void main(void) NORETURN_ATTR;
void main(void)
{
    system_init();
    kernel_init();
    power_init();
    button_init();
    enable_irq();

    uint32_t t0 = dev_usec();
    lcd_init();
    dev_log("lcd_init: %lu us", (unsigned long)(dev_usec() - t0));
    font_init();
    backlight_init();
    backlight_on();

    show_logo();
    sleep(HZ);

    reset_screen();
    printf("Rockbox on the YP4");
    printf("Version %s", RBVERSION);
    printf("%s", MODEL_NAME);
    printf("LCD %dx%d", LCD_WIDTH, LCD_HEIGHT);
    dev_log("version %s", RBVERSION);
    sd_check();
    char v[8];
    if (dev_config("sdtest", v, sizeof v) && !strcmp(v, "write"))
        sd_write_check();

    /* flash=read: the window as the host's `init` left it: its register and
     * the first words of the flashed image. flashcall=ADDR (hex): call the
     * function there (one that only returns), to test running from flash. */
    if (dev_config("flash", v, sizeof v) && !strcmp(v, "read")) {
        dev_log("flash: window reg %08lx clk %08lx",
                (unsigned long)REG(0x30000020), (unsigned long)REG(0x400800a0));
        const volatile uint32_t *w = (const volatile uint32_t *)0x00c20000;
        dev_log("flash: c20000 %08lx %08lx %08lx %08lx", (unsigned long)w[0],
                (unsigned long)w[1], (unsigned long)w[2], (unsigned long)w[3]);
    }
    /* flash=widen: the two writes stock makes before its first fetch above
     * flash 0x20000 (xip-facts.md Q7), one at a time, reading 0xc20000 after
     * each */
    if (dev_config("flash", v, sizeof v) && !strcmp(v, "widen")) {
        const volatile uint32_t *w = (const volatile uint32_t *)0x00c20000;
        dev_log("widen: 40000024 %08lx gates %08lx/%08lx, c20000 %08lx",
                (unsigned long)REG(0x40000024), (unsigned long)REG(0x40080074),
                (unsigned long)REG(0x40080064), (unsigned long)w[0]);
        REG(0x40080074) |= 1u << 2;
        REG(0x40080064) |= 1u << 2;
        uint32_t t0 = dev_usec();
        while (!(REG(0x40080064) & (1u << 2)) && dev_usec() - t0 < 100000)
            ;
        dev_log("widen: gate 0x22 on (%08lx), c20000 %08lx",
                (unsigned long)REG(0x40080064), (unsigned long)w[0]);
        REG(0x40000024) &= ~(1u << 1);
        dev_log("widen: 40000024 bit 1 clear (%08lx), c20000 %08lx %08lx",
                (unsigned long)REG(0x40000024), (unsigned long)w[0], (unsigned long)w[1]);
    }
    /* flash=sweep: the controller's clock divider and SFC+0x24 (a sampling
     * delay?) against window reads of 0xc00000 (header) and 0xc20000 */
    if (dev_config("flash", v, sizeof v) && !strcmp(v, "sweep")) {
        static const uint8_t divs[] = { 2, 4, 8, 16 };
        static const uint32_t timings[] = { 0, 0x30 };
        const volatile uint32_t *lo = (const volatile uint32_t *)0x00c00000;
        const volatile uint32_t *hi = (const volatile uint32_t *)0x00c20000;
        for (unsigned d = 0; d < ARRAYLEN(divs); d++)
            for (unsigned t = 0; t < ARRAYLEN(timings); t++) {
                int old = disable_irq_save();
                REG(0x400800a0) &= ~1u;
                REG(0x400800a0) = (REG(0x400800a0) & ~(0xfu << 8)) |
                                  ((uint32_t)(divs[d] - 1) << 8);
                REG(0x400800a0) |= 1u;
                REG(0x30000024) = timings[t];
                __asm__ volatile ("dsb\n isb" ::: "memory");
                uint32_t l = lo[0], h0 = hi[0], h1 = hi[1];
                restore_irq(old);
                dev_log("sweep div %u timing %02lx: c00000 %08lx c20000 %08lx %08lx",
                        divs[d], (unsigned long)timings[t], (unsigned long)l,
                        (unsigned long)h0, (unsigned long)h1);
            }
    }
    char a[12];
    if (dev_config("flashcall", a, sizeof a)) {
        uint32_t addr = strtoul(a, NULL, 16) | 1;
        dev_log("flashcall %08lx", (unsigned long)addr);
        ((void (*)(void))addr)();
        dev_log("flashcall: returned");
    }

    /* crash=fault: an undefined instruction, to test the fault handler's
     * log and return to the host (system-sl6806.c) */
    if (dev_config("crash", v, sizeof v) && !strcmp(v, "fault")) {
        dev_log("crash: undefined instruction");
        __asm__ volatile ("udf #0");
    }

    yp4_dev_start_keys();

    long next_log = current_tick, next_draw = current_tick;
    int shown = -1;
    while (!yp4_dev_return_due()) {
        int buttons = button_status();
        if (buttons != shown) {
            dev_log("buttons %x (adc %03x %03x)", buttons,
                    adc_read(ADC_KEYS_A), adc_read(ADC_KEYS_B));
            lcd_putsf(0, 8, "buttons %02x %s%s%s%s%s%s%s   ", buttons,
                      buttons & BUTTON_UP ? "U" : "", buttons & BUTTON_DOWN ? "D" : "",
                      buttons & BUTTON_LEFT ? "L" : "", buttons & BUTTON_RIGHT ? "R" : "",
                      buttons & BUTTON_SELECT ? "S" : "", buttons & BUTTON_BACK ? "B" : "",
                      buttons & BUTTON_MENU ? "M" : "");
            shown = buttons;
            next_draw = current_tick;
        }
        if (!TIME_BEFORE(current_tick, next_draw)) {
            lcd_putsf(0, 6, "tick %ld  (%ld s)", current_tick, current_tick / HZ);
            t0 = dev_usec();
            lcd_update();
            next_draw = current_tick + HZ / 2;
            if (TIME_AFTER(current_tick, next_log)) {
                dev_log("tick %ld, lcd_update %lu us", current_tick,
                        (unsigned long)(dev_usec() - t0));
                next_log = current_tick + 5 * HZ;
            }
        }
        sleep(HZ / 50);
    }
    lcd_putsf(0, 7, "returning to ROM USB");
    lcd_update();
    yp4_dev_return_to_host();
}
