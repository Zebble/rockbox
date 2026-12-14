/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 display: GC9307, 240 x 296, on the SL6806 LCD controller, written
 * from docs/yp4/hardware.md ("Panel", "LCD DMA"). Commands go by programmed
 * I/O; pixels by DMA from the framebuffer in whole rows, with the
 * controller in 2-byte pixel mode (it then sends a pixel's high byte first,
 * as the panel wants; PIO sends a word's low byte first). */
#include "config.h"
#include "system.h"
#include "lcd.h"
#include "kernel.h"
#include "devlog.h"
#include "cpu.h"


static void rmw(uint32_t a, uint32_t clear, uint32_t set)
{
    REG(a) = (REG(a) & ~clear) | set;
}

/* Controller registers */
#define LCD_CFG0    (SL6806_LCDC + 0x00)
#define LCD_CFG1    (SL6806_LCDC + 0x04)
#define LCD_IF      (SL6806_LCDC + 0x08)
#define LCD_IRQ_EN  (SL6806_LCDC + 0x10)    /* IRQ 74 enables; bit 19 = FIFO from DMA */
#define LCD_IRQ_EN_FIELD   (0x1ffu << 8)
#define LCD_IRQ_EN_DMA     ((1u << 31) | (1u << 19) | (1u << 8))
#define LCD_STATUS  (SL6806_LCDC + 0x14)
#define LCD_CTRL    (SL6806_LCDC + 0x20)
#define LCD_CMD     (SL6806_LCDC + 0x24)
#define LCD_COUNT   (SL6806_LCDC + 0x28)    /* data bytes - 1 */
#define LCD_FIFO    (SL6806_LCDC + 0x30)    /* a word goes out low byte first */
#define LCD_PINSEL0 (SL6806_LCDC + 0x40)
#define LCD_PINSEL1 (SL6806_LCDC + 0x44)

#define STATUS_BUSY   0x60000000u
#define STATUS_DONE   0x80000000u   /* write 1 to clear */
#define CTRL_START    (1u << 0)
#define CTRL_WRITE    (1u << 1)
#define CTRL_NO_DATA  (1u << 2)
#define CTRL_NO_CMD   (1u << 3)
#define CTRL_KIND     (7u << 1)
#define CTRL_CMDBYTES (3u << 8)
#define CTRL_CHAIN    (1u << 18)    /* set for each DMA chunk (GUESS: CS held) */
#define CTRL_PIXEL    (3u << 20)    /* pixel size: 1 = 2 bytes (DMA), 0 = PIO */
#define CTRL_PIXEL_16 (1u << 20)

/* Pads: bank 4 pins 0, 8, 10, 11 = the bus (mux 7, drive 3); pin 15 =
 * panel reset, low active. */
#define LCD_BANK      SL6806_GPIO_BANK4
#define MUX_LCD       7u
#define RESET_PIN     15u

/* Panel commands */
#define DCS_SLEEP_OUT   0x11
#define DCS_DISPLAY_OFF 0x28
#define DCS_DISPLAY_ON  0x29
#define DCS_CASET       0x2a
#define DCS_RASET       0x2b
#define DCS_RAMWR       0x2c
#define DCS_MADCTL      0x36
#define MADCTL_VALUE    0x48    /* upright, (0,0) top left (measured) */

/* The pixel DMA channel (sl6806.h) */
#define DMA_CH        SL6806_DMA_LCD_CHANNEL
#define DMA_CONTROL   SL6806_DMA_CONTROL(DMA_CH)
#define DMA_SOURCE    SL6806_DMA_SOURCE(DMA_CH)
#define DMA_DEST      SL6806_DMA_DEST(DMA_CH)
#define DMA_COUNT     SL6806_DMA_COUNT(DMA_CH)
#define DMA_INTMASK   SL6806_DMA_INTMASK(DMA_CH)
#define DMA_STATUS    SL6806_DMA_STATUS(DMA_CH)
#define DMA_CHUNK     SL6806_DMA_LCD_CHUNK

static bool lcd_on;
static bool lcd_failed;
static bool dma_ready;

static void dma_init(void);

static bool wait_status(uint32_t mask, uint32_t want)
{
    for (unsigned i = 0; i < 1000000; ++i)
        if ((REG(LCD_STATUS) & mask) == want)
            return true;
    lcd_failed = true;
    dev_log("lcd: status %08lx timed out (want %08lx of %08lx): off",
            (unsigned long)REG(LCD_STATUS), (unsigned long)want, (unsigned long)mask);
    return false;
}

static bool can_yield(void)
{
    return current_tick > 0 && irq_enabled() && get_interrupt_number() == 0;
}

/* The controller is one thread's at a time: a frame's DMA yields (below),
 * and another thread (the scroll thread, the backlight's lcd_enable) must
 * not reprogram it meanwhile; doing so locked up the screen in the file
 * browser. Threads are not preempted, so test-and-set needs no atomics. */
static bool lcd_busy;

static void lcd_lock(void)
{
    if (can_yield())
        while (lcd_busy)
            yield();
    lcd_busy = true;
}

static void lcd_unlock(void)
{
    lcd_busy = false;
}

/* A frame's DMA: ~8 ms a 64 KiB chunk, which needs no CPU. From a thread
 * with the scheduler running, let other threads run meanwhile (busy, Now
 * Playing's redraws starved the codec: a 192 kHz FLAC underran with the
 * UI thread at 67% of the CPU); else (boot, IRQs off, a panic) poll. */
static bool wait_dma_done(void)
{
    bool yield_ok = can_yield();
    uint32_t t0 = sl6806_usec();
    while (!(REG(LCD_STATUS) & STATUS_DONE)) {
        if (sl6806_usec() - t0 > 200000) {
            lcd_failed = true;
            dev_log("lcd: frame DMA timed out (status %08lx): off",
                    (unsigned long)REG(LCD_STATUS));
            return false;
        }
        if (yield_ok)
            yield();
    }
    return true;
}

static void transfer(uint32_t kind)
{
    if (!wait_status(STATUS_BUSY, 0))
        return;
    REG(LCD_CTRL) = (REG(LCD_CTRL) & ~(CTRL_KIND | CTRL_CMDBYTES))
                    | kind | CTRL_START;
    if (wait_status(STATUS_DONE, STATUS_DONE))
        REG(LCD_STATUS) = STATUS_DONE;
}

static void lcd_cmd(uint8_t c)
{
    REG(LCD_CMD) = c;
    transfer(CTRL_WRITE | CTRL_NO_DATA);
}

/* 1..4 bytes, the first in the low byte */
static void lcd_data(uint32_t word, unsigned bytes)
{
    REG(LCD_FIFO) = word;
    REG(LCD_COUNT) = bytes - 1;
    transfer(CTRL_WRITE | CTRL_NO_CMD);
}

/* The panel's init table: command, data count, data. */
static const uint8_t panel_init[] = {
    0xfe, 0, 0xef, 0,
    0x36, 1, 0x48,  0x3a, 1, 0x05,  0x84, 1, 0x40,  0x86, 1, 0x98,
    0x89, 1, 0x13,  0x8b, 1, 0x80,  0x8d, 1, 0x33,  0x8e, 1, 0x0f,
    0xb6, 3, 0x00, 0x00, 0x24,  0xe8, 2, 0x13, 0x00,  0xec, 3, 0x33, 0x00, 0xf0,
    0xff, 1, 0x62,  0x99, 1, 0x3e,  0x9d, 1, 0x4b,  0x98, 1, 0x3e,  0x9c, 1, 0x4b,
    0xc3, 1, 0x2a,  0xc4, 1, 0x14,  0xc9, 1, 0x34,
    0xf0, 6, 0x1d, 0x21, 0x0c, 0x0b, 0x06, 0x43,
    0xf1, 6, 0x56, 0x78, 0x94, 0x2c, 0x2d, 0xaf,
    0xf2, 6, 0x1d, 0x21, 0x0c, 0x0b, 0x06, 0x43,
    0xf3, 6, 0x56, 0x78, 0x94, 0x2c, 0x2d, 0xaf,
    0x44, 2, 0x00, 0x0a,
};

static void pad_setup(unsigned pin, uint32_t mux, uint32_t drive, uint32_t pull)
{
    uint32_t s4 = (pin & 7) * 4, s2 = (pin & 15) * 2;
    rmw(SL6806_GPIO_MUX(LCD_BANK, pin), 0xfu << s4, mux << s4);
    rmw(SL6806_GPIO_DRIVE(LCD_BANK, pin), 3u << s2, drive << s2);
    rmw(SL6806_GPIO_PULLA(LCD_BANK, pin), 3u << s2, pull << s2);
    rmw(SL6806_GPIO_PULLB(LCD_BANK, pin), 3u << s2, pull << s2);
}

static void controller_init(void)
{
    static const uint8_t bus[] = { 0, 8, 10, 11 };
    for (unsigned i = 0; i < sizeof bus; ++i) {
        REG(SL6806_GPIO_CLR(LCD_BANK)) = 1u << bus[i];
        pad_setup(bus[i], MUX_LCD, 3, 0);
    }
    REG(SL6806_GPIO_SET(LCD_BANK)) = 1u << RESET_PIN;
    pad_setup(RESET_PIN, SL6806_MUX_GPIO_OUT, 0, 2);   /* pull-up */

    /* Clock: bit 15 low in both registers twice, 100 us apart, then up
     * (B first); the LCD clock = source 8 / 3, on. */
    for (int i = 0; i < 2; ++i) {
        rmw(SL6806_CLK_LCD_A, SL6806_CLK_LCD_BIT, 0);
        rmw(SL6806_CLK_LCD_B, SL6806_CLK_LCD_BIT, 0);
        udelay(100);
    }
    rmw(SL6806_CLK_LCD_B, 0, SL6806_CLK_LCD_BIT);
    rmw(SL6806_CLK_LCD_A, 0, SL6806_CLK_LCD_BIT);
    rmw(SL6806_CLK_SEL_3F, 0xf10u, 0x210u);
    rmw(SL6806_CLK_SEL_3F, 0, 1u);

    rmw(LCD_IF, (1u << 3) | 1u, 1u);
    REG(LCD_CFG0) = 0;
    rmw(LCD_CFG1, (1u << 1) | (1u << 2) | (1u << 5) | (1u << 6), 1u << 3);
    rmw(LCD_CTRL, (3u << 20) | (0xfu << 12) | (3u << 10) | (1u << 4) | (3u << 16),
        3u << 10);
    REG(LCD_PINSEL0) = 0xbbbbbbbdu;
    REG(LCD_PINSEL1) = 0xbbbbc1b0u;
}

static void panel_reset_and_init(void)
{
    REG(SL6806_GPIO_SET(LCD_BANK)) = 1u << RESET_PIN;
    mdelay(10);
    REG(SL6806_GPIO_CLR(LCD_BANK)) = 1u << RESET_PIN;
    mdelay(10);
    REG(SL6806_GPIO_SET(LCD_BANK)) = 1u << RESET_PIN;
    mdelay(120);

    for (unsigned i = 0; i < sizeof panel_init; ) {
        unsigned n = panel_init[i + 1];
        lcd_cmd(panel_init[i]);
        i += 2;
        for (unsigned j = 0; j < n; ++j, ++i)
            lcd_data(panel_init[i], 1);
    }
    lcd_cmd(DCS_SLEEP_OUT);
    mdelay(120);
    lcd_cmd(DCS_DISPLAY_ON);
    lcd_cmd(DCS_MADCTL);
    lcd_data(MADCTL_VALUE, 1);
}

void lcd_init_device(void)
{
    controller_init();
    dma_init();
    panel_reset_and_init();
    lcd_on = true;
}

bool lcd_active(void)
{
    return lcd_on;
}

void lcd_enable(bool enable)
{
    if (enable == lcd_on)
        return;
    if (enable) {
        lcd_lock();
        lcd_cmd(DCS_SLEEP_OUT);
        mdelay(120);
        lcd_cmd(DCS_DISPLAY_ON);
        mdelay(10);
        lcd_unlock();
        lcd_on = true;
        send_event(LCD_EVENT_ACTIVATION, NULL);
        lcd_update();
    } else {
        lcd_lock();
        lcd_cmd(DCS_DISPLAY_OFF);
        mdelay(10);
        lcd_cmd(0x10);  /* sleep in */
        mdelay(120);
        lcd_unlock();
        lcd_on = false;
    }
}

static void set_window(int x, int y, int w, int h)
{
    uint32_t x1 = x + w - 1, y1 = y + h - 1;
    lcd_cmd(DCS_CASET);
    lcd_data((x >> 8) | (x & 0xff) << 8 | (x1 >> 8) << 16 | (x1 & 0xff) << 24, 4);
    lcd_cmd(DCS_RASET);
    lcd_data((y >> 8) | (y & 0xff) << 8 | (y1 >> 8) << 16 | (y1 & 0xff) << 24, 4);
    lcd_cmd(DCS_RAMWR);
}

/* The DMA clock and the channel's fixed set-up: memory to the LCD
 * FIFO's request; each push then sets the addresses and the length. */
static void dma_init(void)
{
    REG(SL6806_CLK_DMA_A) |= SL6806_CLK_DMA_BIT;
    REG(SL6806_CLK_DMA_B) |= SL6806_CLK_DMA_BIT;
    for (unsigned i = 0; i < 100000; ++i)
        if (REG(SL6806_CLK_DMA_B) & SL6806_CLK_DMA_BIT) {
            REG(DMA_CONTROL) &= ~SL6806_DMA_CONTROL_ENABLE;
            REG(DMA_STATUS) = REG(DMA_STATUS);
            REG(DMA_CONTROL) = (REG(DMA_CONTROL) & ~SL6806_DMA_CONFIG_MASK) |
                               SL6806_DMA_LCD_CONFIG;
            REG(DMA_COUNT) = (REG(DMA_COUNT) & ~SL6806_DMA_COUNT_TOP_MASK) |
                             SL6806_DMA_LCD_COUNT_TOP;
            REG(DMA_INTMASK) = SL6806_DMA_LCD_INTMASK;
            dma_ready = true;
            return;
        }
}

/* BYTES (a multiple of 8, at most DMA_CHUNK) from SRC as one data
 * transfer; the controller is in 2-byte pixel mode */
static void push_dma(const void *src, uint32_t bytes)
{
    REG(LCD_COUNT) = bytes / 2 - 1;                     /* pixels - 1 */
    REG(LCD_CTRL) = (REG(LCD_CTRL) & ~(CTRL_KIND | CTRL_CMDBYTES))
                    | CTRL_WRITE | CTRL_NO_CMD;
    if (!wait_status(STATUS_BUSY, 0))
        return;
    REG(LCD_IRQ_EN) = (REG(LCD_IRQ_EN) & ~LCD_IRQ_EN_FIELD) | LCD_IRQ_EN_DMA;
    REG(DMA_STATUS) = REG(DMA_STATUS);
    REG(DMA_SOURCE) = (uint32_t)src;
    REG(DMA_DEST) = LCD_FIFO;
    REG(DMA_COUNT) = (REG(DMA_COUNT) & ~SL6806_DMA_COUNT_BYTES_MASK) | bytes;
    REG(DMA_CONTROL) = (REG(DMA_CONTROL) & ~SL6806_DMA_CONTROL_HOLD) |
                       SL6806_DMA_CONTROL_ENABLE;
    REG(LCD_CTRL) |= CTRL_CHAIN;
    REG(LCD_CTRL) |= CTRL_START;
    if (wait_dma_done())
        REG(LCD_STATUS) = STATUS_DONE;
    REG(DMA_STATUS) = REG(DMA_STATUS);
}

/* Whole rows: they lie one after another in the framebuffer */
void lcd_update_rect(int x, int y, int w, int h)
{
    (void)x; (void)w;
    if (!lcd_on || lcd_failed || !dma_ready)
        return;
    if (y < 0) { h += y; y = 0; }
    if (y + h > LCD_HEIGHT) h = LCD_HEIGHT - y;
    if (h <= 0)
        return;
    lcd_lock();
    if (!lcd_on || lcd_failed) {    /* turned off while this waited */
        lcd_unlock();
        return;
    }
    set_window(0, y, LCD_WIDTH, h);
    REG(LCD_CTRL) = (REG(LCD_CTRL) & ~CTRL_PIXEL) | CTRL_PIXEL_16;
    const uint8_t *p = (const uint8_t *)FBADDR(0, y);
    uint32_t left = (uint32_t)h * LCD_WIDTH * sizeof(fb_data);
    while (left && !lcd_failed) {
        uint32_t n = MIN(left, DMA_CHUNK);
        push_dma(p, n);
        p += n;
        left -= n;
    }
    /* Back to byte transfers for commands */
    REG(LCD_CTRL) &= ~(CTRL_PIXEL | CTRL_CHAIN);
    lcd_unlock();
}

void lcd_update(void)
{
    lcd_update_rect(0, 0, LCD_WIDTH, LCD_HEIGHT);
}
