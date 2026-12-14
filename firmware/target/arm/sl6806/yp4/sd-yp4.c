/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 SD card: SL6806 SD host B (hardware.md, "SD host"), polled. The
 * card is brought up at ~375 kHz on one data line, then moved to 4 lines
 * and the transfer clock. Data moves by the host's descriptor DMA, up to
 * 8 blocks per command; unaligned buffers go through a bounce buffer. */
#include <errno.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "mutex.h"
#include "sd.h"
#include "sdmmc.h"
#include "storage.h"
#ifdef HAVE_DEVLOG
#include "devlog.h"
#endif

/* Host B registers */
#define SD          0x40004000
#define SD_CTRL     (SD + 0x00)
#define SD_CMD      (SD + 0x04)
#define SD_ARG      (SD + 0x08)
#define SD_BLKSIZE  (SD + 0x0c)
#define SD_BYTES    (SD + 0x10)
#define SD_TIMEOUT  (SD + 0x14)
#define SD_WIDTH    (SD + 0x18)
#define SD_INTMASK  (SD + 0x2c)
#define SD_EVENT    (SD + 0x34)     /* write 1 to clear */
#define SD_RESP(n)  (SD + 0x38 + 4 * (n))   /* RESP(3) most significant */
#define SD_STATUS   (SD + 0x48)
#define SD_FIFOTH   (SD + 0x4c)
#define SD_REG64    (SD + 0x64)
#define SD_DMA_CTRL (SD + 0x80)
#define SD_DMA_POLL (SD + 0x84)
#define SD_DMA_DESC (SD + 0x88)
#define SD_DMA_STAT (SD + 0x8c)     /* write back to clear */
#define SD_DMA_IEN  (SD + 0x90)
#define SD_REG100   (SD + 0x100)

#define CTRL_RESETS    7u           /* self-clearing */
#define CTRL_DMA_RESET (1u << 2)
#define CTRL_IRQ_EN    (1u << 4)
#define CTRL_USE_DMA   (1u << 25)
#define CTRL_MODE_MASK 0xc0000000u
#define CTRL_MODE_ID   0x40000000u
#define CTRL_MODE_XFER 0xc0000000u
#define CMD_START      0x80000000u
#define CMD_CLOCK_ONLY 0x80200000u
#define EV_CMD_DONE    (1u << 2)
#define EV_DATA_DONE   (1u << 3)
#define EV_RESP_CRC    (1u << 6)
#define EV_ERRORS      0xbfc2u
#define EV_ERRORS_R3   0xbf80u      /* R3 has no CRC */
#define EV_ACK_ALL     0xbfc6u
#define EV_AUTOSTOP    (1u << 14)
#define EV_BUSY_DONE   (1u << 13)   /* the card's busy time after a write ended */
#define DMA_RX_DONE    (1u << 1)
#define FIFOTH_ID      0x20070008u
#define FIFOTH_XFER    0x1003000cu
#define FIFOTH_MASK    0x7fff0fffu

/* Command words (START included) */
#define CMD0   0x8000a400u
#define CMD2   0x800025c2u
#define CMD3   0x80002543u
#define ACMD6  0x80002546u
#define CMD7   0x80002547u
#define CMD8   0x80002548u
#define CMD9   0x800025c9u
#define CMD13  0x8000254du
#define CMD16  0x80002550u
#define CMD17  0x80002351u
#define CMD18_AUTOSTOP 0x80003352u
#define CMD24  0x80002758u
#define CMD25_AUTOSTOP 0x80003759u
#define ACMD41 0x80002569u
#define CMD55  0x80002577u

/* Clocks: gate id 0x2b, card clock selector id 0x41 */
#define GATE_A      0x40080074
#define GATE_B      0x40080064
#define GATE_BIT    (1u << 11)
#define CLK_SEL     0x40080084
#define CLK_ON      (1u << 0)
#define CLK_SRC8    (1u << 4)       /* 0: the 24 MHz crystal */
#define CLK_DIV_MASK ((0xfu << 16) | (1u << 8))
#define CLK_DIV(d)  ((d) <= 16 ? ((d) - 1u) << 16 : (((d) / 8u - 1u) << 16) | (1u << 8))
#define DIV_ID      64u             /* 375 kHz */
#define DIV_XFER    2u              /* 12 MHz from the crystal */

/* Pads: bank 3, mux 0xb */
#define BANK        SL6806_GPIO_BANK3
#define MUX_SD      0xbu
static const struct { uint8_t pin, drive, pull_a, pull_b; } pads[] = {
    { 4, 3, 2, 0 }, { 5, 2, 2, 2 }, { 1, 3, 2, 2 }, { 2, 3, 2, 2 },
    { 3, 3, 2, 2 }, { 6, 3, 0, 0 },
};
/* Card detect: pad 1.6, low with a card in */
#define DETECT_BANK SL6806_GPIO_BANK1
#define DETECT_PIN  6u

/* Card side (SD physical layer spec) */
#define CMD8_ARG     0x1aau
#define ACMD41_HCS   0xc0100000u
#define ACMD41_SDSC  0x80100000u
#define OCR_READY    (1u << 31)
#define OCR_CCS      (1u << 30)
#define R1_ERRORS    0xfdffe008u
#define R1_READY     (1u << 8)
#define R1_STATE(r)  (((r) >> 9) & 15u)
#define R1_TRAN      4u

#define BLOCK        512u
#define MAX_BLOCKS   8u             /* a descriptor's first buffer: 4 KiB */
#define POLL_US      200000u        /* a command or a block group */
#define INIT_US      1000000u       /* ACMD41 until the card is ready */

struct desc { uint32_t flags, size, buf, next; };
#define DESC_OWN     0x80000000u
#define DESC_ONE     0x10u          /* one buffer, next = itself */

static struct desc desc __attribute__((aligned(16)));
static uint32_t bounce[MAX_BLOCKS * BLOCK / 4];
static struct mutex sd_mutex;
static tCardInfo card;
static bool ready, busy;
static uint32_t rca;
static bool sdhc;                   /* block addresses (else bytes) */
static long last_activity;
static uint32_t fail_event, fail_cmd;   /* the last refused command */

static void rmw(uint32_t a, uint32_t clear, uint32_t set)
{
    REG(a) = (REG(a) & ~clear) | set;
}

static bool wait_clear(uint32_t a, uint32_t bits, uint32_t us)
{
    uint32_t t0 = sl6806_usec();
    while (REG(a) & bits)
        if (sl6806_usec() - t0 > us)
            return false;
    return true;
}

/* Send a command; the short response in *RESP. ERRORS: the event bits
 * that fail it. */
static int command(uint32_t cmd, uint32_t arg, uint32_t errors, uint32_t *resp)
{
    if (!wait_clear(SD_CMD, CMD_START, POLL_US))
        return -1;
    REG(SD_EVENT) = EV_ACK_ALL;
    REG(SD_ARG) = arg;
    REG(SD_CMD) = cmd;
    uint32_t t0 = sl6806_usec(), ev;
    while (!((ev = REG(SD_EVENT)) & (EV_CMD_DONE | errors)))
        if (sl6806_usec() - t0 > POLL_US)
            return -2;
    REG(SD_EVENT) = ev & (EV_CMD_DONE | EV_ERRORS);
    if (ev & errors) {
        fail_event = ev;
        fail_cmd = cmd;
        return -3;
    }
    if (resp)
        *resp = REG(SD_RESP(0));
    return 0;
}

/* A command with an R1 reply, checked for errors */
static int command_r1(uint32_t cmd, uint32_t arg, uint32_t *resp)
{
    uint32_t r;
    int rc = command(cmd, arg, EV_ERRORS, &r);
    if (rc == 0 && (r & R1_ERRORS))
        rc = -4;
    if (resp)
        *resp = r;
    return rc;
}

static int app_command(uint32_t cmd, uint32_t arg, uint32_t errors, uint32_t *resp)
{
    int rc = command_r1(CMD55, rca << 16, NULL);
    return rc ? rc : command(cmd, arg, errors, resp);
}

static void card_clock(uint32_t div)
{
    rmw(CLK_SEL, CLK_ON, 0);
    rmw(CLK_SEL, CLK_SRC8 | CLK_DIV_MASK, CLK_DIV(div));
    udelay(10);
    rmw(CLK_SEL, 0, CLK_ON);
}

/* The controller's set-up, after a reset or a card clock change */
static bool controller_setup(uint32_t mode, uint32_t fifoth)
{
    REG(SD_CTRL) |= CTRL_RESETS;
    if (!wait_clear(SD_CTRL, CTRL_RESETS, POLL_US))
        return false;
    rmw(SD_CTRL, CTRL_MODE_MASK, mode);
    REG(SD_CMD) = CMD_CLOCK_ONLY;
    if (!wait_clear(SD_CMD, CMD_START, POLL_US))
        return false;
    REG(SD_EVENT) = EV_CMD_DONE;
    rmw(SD_FIFOTH, FIFOTH_MASK, fifoth);
    REG(SD_REG64) = 0xfff;
    REG(SD_REG100) |= 2;
    REG(SD_TIMEOUT) = 0xffffff40u;
    REG(SD_WIDTH) &= ~1u;
    REG(SD_CTRL) = mode;
    return true;
}

static void pads_and_clocks(void)
{
    for (unsigned i = 0; i < ARRAYLEN(pads); i++) {
        unsigned p = pads[i].pin, m = (p & 7) * 4, s = (p & 15) * 2;
        rmw(SL6806_GPIO_MUX(BANK, p), 0xfu << m, MUX_SD << m);
        rmw(SL6806_GPIO_DRIVE(BANK, p), 3u << s, (uint32_t)pads[i].drive << s);
        rmw(SL6806_GPIO_PULLA(BANK, p), 3u << s, (uint32_t)pads[i].pull_a << s);
        rmw(SL6806_GPIO_PULLB(BANK, p), 3u << s, (uint32_t)pads[i].pull_b << s);
    }
    /* card detect: GPIO input, pull-up */
    unsigned m = (DETECT_PIN & 7) * 4, s = DETECT_PIN * 2;
    rmw(SL6806_GPIO_MUX(DETECT_BANK, DETECT_PIN), 0xfu << m, SL6806_MUX_GPIO_IN << m);
    rmw(SL6806_GPIO_PULLA(DETECT_BANK, DETECT_PIN), 3u << s, 2u << s);
    rmw(SL6806_GPIO_PULLB(DETECT_BANK, DETECT_PIN), 3u << s, 2u << s);

    card_clock(DIV_ID);
    rmw(GATE_B, GATE_BIT, 0);
    rmw(GATE_A, GATE_BIT, 0);
    mdelay(5);
    rmw(GATE_A, 0, GATE_BIT);
    rmw(GATE_B, 0, GATE_BIT);
}

/* Identification at 375 kHz, then 4 lines at the transfer clock */
static int bring_up(void)
{
    uint32_t r, ocr = 0, csd[4];
    int rc;

    pads_and_clocks();
    uint32_t t0 = sl6806_usec();
    while (!(REG(GATE_B) & GATE_BIT))
        if (sl6806_usec() - t0 > POLL_US)
            return -10;
    if (!controller_setup(CTRL_MODE_ID, FIFOTH_ID))
        return -11;

    rca = 0;
    command(CMD0, 0, 0, NULL);
    mdelay(1);
    bool v2 = command(CMD8, CMD8_ARG, EV_ERRORS, &r) == 0 && (r & 0xfff) == CMD8_ARG;
    t0 = sl6806_usec();
    do {
        if ((rc = app_command(ACMD41, v2 ? ACMD41_HCS : ACMD41_SDSC,
                              EV_ERRORS_R3, &ocr)))
            return -12;
        if (sl6806_usec() - t0 > INIT_US)
            return -13;
    } while (!(ocr & OCR_READY));
    mdelay(30);
    if (command(CMD2, 0, EV_ERRORS, NULL))
        return -14;
    if (command(CMD3, 0, EV_ERRORS, &r))
        return -15;
    rca = r >> 16;
    if (command(CMD9, rca << 16, EV_ERRORS, NULL))
        return -16;
    for (int i = 0; i < 4; i++)
        csd[i] = REG(SD_RESP(3 - i));
    if (command_r1(CMD7, rca << 16, NULL))
        return -17;
    if (app_command(ACMD6, 2, EV_ERRORS, NULL))     /* 4-bit bus */
        return -18;

    card_clock(DIV_XFER);
    if (!controller_setup(CTRL_MODE_XFER, FIFOTH_XFER))
        return -19;
    REG(SD_WIDTH) |= 1u;
    sdhc = ocr & OCR_CCS;
    if (!sdhc && command_r1(CMD16, BLOCK, NULL))
        return -20;

    memset(&card, 0, sizeof card);
    card.ocr = ocr;
    for (int i = 0; i < 4; i++)
        card.csd[i] = csd[i];
    card.rca = rca;
    card.sd2plus = v2;
    sd_parse_csd(&card);
    card.initialized = 1;
#ifdef HAVE_DEVLOG
    dev_log("sd: %s, %lu sectors, rca %04lx", sdhc ? "SDHC" : "SDSC",
            (unsigned long)card.numblocks, (unsigned long)rca);
#endif
    return 0;
}

/* N blocks at SECTOR to or from BUF (word-aligned, N <= MAX_BLOCKS) */
static int transfer(uint32_t sector, uint8_t *buf, unsigned n, bool write)
{
    uint32_t r, ev, addr = sdhc ? sector : sector * BLOCK;
    uint32_t t0;
    int rc = 0;

    desc.flags = DESC_ONE;
    desc.size = n * BLOCK;
    desc.buf = (uint32_t)buf;
    desc.next = (uint32_t)&desc;

    REG(SD_CTRL) |= CTRL_DMA_RESET;
    if (!wait_clear(SD_CTRL, CTRL_RESETS, POLL_US))
        return -30;
    REG(SD_DMA_CTRL) |= 0x83;
    REG(SD_DMA_IEN) = 3;
    REG(SD_DMA_DESC) = (uint32_t)&desc;
    REG(SD_INTMASK) = 0x300 | (n > 1 ? 0x4008 : (write ? 8 : 0));
    if (write && n == 1)
        REG(SD_REG100) |= 2;
    REG(SD_DMA_STAT) = REG(SD_DMA_STAT);
    REG(SD_CTRL) |= CTRL_USE_DMA;
    REG(SD_TIMEOUT) = 0xffffffffu;
    REG(SD_BLKSIZE) = BLOCK;
    REG(SD_BYTES) = n * BLOCK;

    uint32_t cmd = write ? (n > 1 ? CMD25_AUTOSTOP : CMD24)
                         : (n > 1 ? CMD18_AUTOSTOP : CMD17);
    if ((rc = command_r1(cmd, addr, &r)))
        goto stop;
    desc.flags |= DESC_OWN;
    REG(SD_DMA_POLL) = 1;

    /* Done: the data phase, the DMA (reads) and the auto-stop (n > 1) */
    uint32_t want = EV_DATA_DONE | (n > 1 ? EV_AUTOSTOP : 0);
    t0 = sl6806_usec();
    while (((ev = REG(SD_EVENT)) & want) != want ||
           (!write && !(REG(SD_DMA_STAT) & DMA_RX_DONE))) {
        if (ev & 0x300) { rc = -31; goto stop; }
        if (sl6806_usec() - t0 > POLL_US * n) { rc = -32; goto stop; }
    }
    if (write) {
        /* until the card has programmed the data */
        t0 = sl6806_usec();
        do {
            if ((rc = command(CMD13, rca << 16, EV_ERRORS & ~EV_BUSY_DONE, &r)))
                goto stop;
            if (r & R1_ERRORS) { rc = -4; goto stop; }
            if (sl6806_usec() - t0 > 1000000u) { rc = -33; goto stop; }
        } while (!(r & R1_READY) || R1_STATE(r) != R1_TRAN);
    }
stop:
    REG(SD_CTRL) &= ~CTRL_USE_DMA;
    REG(SD_DMA_CTRL) &= ~0x80u;
    REG(SD_DMA_STAT) = REG(SD_DMA_STAT);
    REG(SD_EVENT) = EV_ACK_ALL | EV_AUTOSTOP;
    return rc;
}

static int sectors(sector_t start, int count, uint8_t *buf, bool write)
{
    if (!ready)
        return -ENODEV;
    if (count <= 0 || start + count > card.numblocks)
        return -EINVAL;
    mutex_lock(&sd_mutex);
    busy = true;
    int rc = 0;
    while (count > 0 && rc == 0) {
        unsigned n = MIN((unsigned)count, MAX_BLOCKS);
        bool aligned = !((uintptr_t)buf & 3);
        uint8_t *p = aligned ? buf : (uint8_t *)bounce;
        if (write && !aligned)
            memcpy(bounce, buf, n * BLOCK);
        rc = transfer(start, p, n, write);
        if (rc == 0 && !write && !aligned)
            memcpy(buf, bounce, n * BLOCK);
#ifdef HAVE_DEVLOG
        if (rc)
            dev_log("sd %s %lu+%u: rc %d event %08lx dma %08lx (cmd %08lx event %08lx)",
                    write ? "write" : "read", (unsigned long)start, n, rc,
                    (unsigned long)REG(SD_EVENT), (unsigned long)REG(SD_DMA_STAT),
                    (unsigned long)fail_cmd, (unsigned long)fail_event);
#endif
        start += n;
        buf += n * BLOCK;
        count -= n;
    }
    busy = false;
    last_activity = current_tick;
    mutex_unlock(&sd_mutex);
    return rc ? -EIO : 0;
}

int sd_init(void)
{
    static bool tried;
    if (tried)
        return ready ? 0 : -EIO;
    tried = true;
    mutex_init(&sd_mutex);
    int rc = bring_up();
#ifdef HAVE_DEVLOG
    if (rc)
        dev_log("sd init: rc %d event %08lx", rc, (unsigned long)REG(SD_EVENT));
#endif
    ready = rc == 0;
    return ready ? 0 : -EIO;
}

int sd_read_sectors(IF_MD(int drive,) sector_t start, int count, void *buf)
{
    IF_MD((void)drive;)
    return sectors(start, count, buf, false);
}

int sd_write_sectors(IF_MD(int drive,) sector_t start, int count, const void *buf)
{
    IF_MD((void)drive;)
    return sectors(start, count, (uint8_t *)buf, true);
}

#ifdef HAVE_HOTSWAP
bool sd_present(IF_MD_NONVOID(int drive))
{
    IF_MD((void)drive;)
    return !(REG(SL6806_GPIO_INPUT(DETECT_BANK)) & (1u << DETECT_PIN));
}

bool sd_removable(IF_MD_NONVOID(int drive))
{
    IF_MD((void)drive;)
    return false;
}
#endif

bool sd_disk_is_active(void) { return busy; }
long sd_last_disk_activity(void) { return last_activity; }
int sd_spinup_time(void) { return 0; }
void sd_enable(bool on) { (void)on; }
void sd_sleepnow(void) {}
int sd_soft_reset(void) { return -EOPNOTSUPP; }

int sd_event(long id, intptr_t data)
{
    return storage_event_default_handler(id, data, last_activity, STORAGE_SD);
}

#ifdef CONFIG_STORAGE_MULTI
int sd_num_drives(int first_drive)
{
    (void)first_drive;
    return 1;
}
#endif

tCardInfo *card_get_info_target(int card_no)
{
    return card_no == 0 && ready ? &card : NULL;
}
