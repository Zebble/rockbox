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

/* flash=id: the flash chip's ID and status, by controller commands */
static uint32_t sfc_buf[2];

/* One controller command; LEN data bytes (0: none) to or from sfc_buf */
static bool sfc_cmd(uint32_t cmd, unsigned len)
{
    int old = disable_irq_save();
    if (len)
        REG(0x30000014) = len - 1;
    REG(0x30000018) = 0;
    REG(0x3000001c) = (uint32_t)sfc_buf;
    REG(0x30000010) = cmd | 0x80000000u;
    uint32_t t0 = dev_usec();
    while (!(REG(0x3000000c) & 2u) && dev_usec() - t0 < 10000)
        ;
    bool done = REG(0x3000000c) & 2u;
    REG(0x3000000c) = 2u;
    restore_irq(old);
    return done;
}

static uint32_t sfc_read(uint32_t cmd, unsigned len)
{
    sfc_buf[0] = 0;
    return sfc_cmd(cmd, len) ? sfc_buf[0] : 0xffffffffu;
}

#define SFC_RDID  0x00e0859fu
#define SFC_RDSR1 0x00e08505u
#define SFC_RDSR2 0x00e08535u

static void flash_pads(void)
{
    REG(0x40081000) = (REG(0x40081000) & 0xff000000u) | 0x00222222u;
}

/* lcd=corners: 6 px strips along every edge, coloured in 4 px bands from
 * FROM px off each corner inward (red, orange, yellow, green, cyan, blue,
 * magenta, white: FROM to FROM + 31 px; lcdfrom=N, default 0), black
 * before, grey beyond; the first band visible at a corner gives
 * the corner's radius. A white tick marks the middle of each edge, to show
 * whether the panel's first column and row are visible. */
static void draw_corner_pattern(int from)
{
    static const unsigned bands[] = {
        LCD_RGBPACK(255, 0, 0), LCD_RGBPACK(255, 128, 0), LCD_RGBPACK(255, 255, 0),
        LCD_RGBPACK(0, 255, 0), LCD_RGBPACK(0, 255, 255), LCD_RGBPACK(0, 0, 255),
        LCD_RGBPACK(255, 0, 255), LCD_RGBPACK(255, 255, 255),
    };
    const int strip = 6, n = ARRAYLEN(bands) * 4;
    lcd_set_viewport(NULL);
    lcd_set_background(LCD_BLACK);
    lcd_clear_display();
    for (int i = 0; i < LCD_WIDTH; i++) {      /* along the top and bottom */
        int d = MIN(i, LCD_WIDTH - 1 - i) - from;
        lcd_set_foreground(d < 0 ? LCD_BLACK : d < n ? bands[d / 4] : LCD_RGBPACK(96, 96, 96));
        lcd_vline(i, 0, strip - 1);
        lcd_vline(i, LCD_HEIGHT - strip, LCD_HEIGHT - 1);
    }
    for (int j = strip; j < LCD_HEIGHT - strip; j++) {  /* left and right */
        int d = MIN(j, LCD_HEIGHT - 1 - j) - from;
        lcd_set_foreground(d < 0 ? LCD_BLACK : d < n ? bands[d / 4] : LCD_RGBPACK(96, 96, 96));
        lcd_hline(0, strip - 1, j);
        lcd_hline(LCD_WIDTH - strip, LCD_WIDTH - 1, j);
    }
    lcd_set_foreground(LCD_WHITE);
    lcd_fillrect(LCD_WIDTH / 2 - 1, 0, 2, 12);
    lcd_fillrect(LCD_WIDTH / 2 - 1, LCD_HEIGHT - 12, 2, 12);
    lcd_fillrect(0, LCD_HEIGHT / 2 - 1, 12, 2);
    lcd_fillrect(LCD_WIDTH - 12, LCD_HEIGHT / 2 - 1, 12, 2);
    lcd_putsxyf(40, 60, "corners: 4 px bands from");
    lcd_putsxyf(40, 72, "%d px off each corner:", from);
    lcd_putsxy(40, 84, "red orange");
    lcd_putsxy(40, 96, "yellow green cyan blue");
    lcd_putsxy(40, 108, "magenta white, then grey");
    lcd_update();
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
    /* text clear of the rounded corners (LCD_UI_INSET_*, config/yp4.h) */
    static struct viewport text_vp = {
        .x = LCD_UI_INSET_X, .y = LCD_UI_INSET_Y,
        .width = LCD_WIDTH - 2 * LCD_UI_INSET_X,
        .height = LCD_HEIGHT - 2 * LCD_UI_INSET_Y,
        .font = FONT_SYSFIXED, .drawmode = DRMODE_SOLID,
    };
    lcd_set_viewport(&text_vp);
    lcd_set_foreground(LCD_WHITE);
    lcd_set_background(LCD_BLACK);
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
     * the first words of the flashed image. */
    if (dev_config("flash", v, sizeof v) && !strcmp(v, "read")) {
        dev_log("flash: window reg %08lx clk %08lx",
                (unsigned long)REG(0x30000020), (unsigned long)REG(0x400800a0));
        const volatile uint32_t *w = (const volatile uint32_t *)0x00c20000;
        dev_log("flash: c20000 %08lx %08lx %08lx %08lx", (unsigned long)w[0],
                (unsigned long)w[1], (unsigned long)w[2], (unsigned long)w[3]);
    }
    /* flash=id: the chip's ID and status registers (reads only), after
     * routing pads 0.0-0.5 to the flash controller */
    if (dev_config("flash", v, sizeof v) && !strcmp(v, "id")) {
        flash_pads();
        dev_log("id: %06lx sr1 %02lx sr2 %02lx",
                (unsigned long)sfc_read(SFC_RDID, 3),
                (unsigned long)sfc_read(SFC_RDSR1, 1),
                (unsigned long)sfc_read(SFC_RDSR2, 1));
    }


    /* crash=fault: an undefined instruction, to test the fault handler's
     * log and return to the host (system-sl6806.c) */
    if (dev_config("crash", v, sizeof v) && !strcmp(v, "fault")) {
        dev_log("crash: undefined instruction");
        __asm__ volatile ("udf #0");
    }

    if (dev_config("lcd", v, sizeof v) && !strcmp(v, "corners")) {
        char f[8];
        draw_corner_pattern(dev_config("lcdfrom", f, sizeof f) ? atoi(f) : 0);
        while (!yp4_dev_return_due())
            sleep(HZ / 10);
        yp4_dev_return_to_host();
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
