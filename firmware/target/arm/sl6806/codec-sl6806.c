/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SL6806 audio codec at 0x40009000: DAC, audio PLL and analog outputs.
 * The codec fetches playback samples from RAM itself (no data port, no
 * general DMA). Register facts and orders: docs/yp4/hardware.md, Audio;
 * most bit roles are unknown, and the orders follow the facts. */
#include "config.h"
#include "system.h"
#include "codec-sl6806.h"

#define REG(a) (*(volatile uint32_t *)(a))
#define C(n)   (0x40009000u + (n))

/* codec block */
#define CODEC_CTRL      C(0x000)
#define CODEC_CTRL_PLAY 0x80000022u     /* bits 31, 5, 1: set for playback */
#define CODEC_RESET     (1u << 28)      /* strobe */
#define CH2_GAIN        C(0x02c)        /* third output: unused */
#define OUT_GAIN        C(0x030)        /* bit 0 L, bit 4 R enable; gains 20:16, 28:24 */
#define OUT_GAIN_L_ON   (1u << 0)
#define OUT_GAIN_R_ON   (1u << 4)
#define OUT_GAIN_CODES  0x1f1f0000u     /* 0 = loudest (as SL6801) */
#define OUT_GAIN_RAMP   0xe0000000u     /* 31:29, busy while a gain ramps */
#define CODEC_3C        C(0x03c)
#define OUT_BIAS        C(0x040)
#define OUT_CTRL        C(0x04c)
#define OUT_DRV(c)      C(0x050 + 4 * (c))  /* bit 29 on, 28 stage, 15 bias */
#define OUT_TRIM(c)     C(0x064 + 4 * (c))
#define DAC_CTRL        C(0x100)        /* bit 0, bit 1 rate set, 11:8 rate, 22:20 channels */
#define DAC_CTRL_RATE   (0xfu << 8)
#define DAC_CTRL_CHS    (7u << 20)
#define PLAY_START      C(0x104)        /* 31:16 threshold, bit 2 stop, bit 0 start */
#define PLAY_CTRL       C(0x108)        /* 31:16 bytes, bit 10/8 events, bit 4 enable, bit 2 16-bit */
#define PLAY_CTRL_ON    (1u << 4)
#define PLAY_CTRL_16BIT (1u << 2)
#define PLAY_ADDR       C(0x10c)
#define DAC_110         C(0x110)
#define DAC_HANDSHAKE   C(0x114)        /* bit 1: set, then poll clear */
#define DAC_FLUSH       C(0x120)
#define DAC_FLUSH_VALUE 0x80000777u
#define DAC_CH_MODE(c)  C(0x130 + 0x20 * (c))   /* bits 1:0 = 3: on */
#define DAC_CH_134(c)   C(0x134 + 0x20 * (c))   /* bit 16 */
#define DAC_CH_VOL(c)   C(0x138 + 0x20 * (c))   /* 8:0 signed, 0 = unity */
#define DAC_CHANNELS    3
#define CODEC_RAM       C(0x400)
#define CODEC_RAM_END   C(0x600)

/* clocks and power */
#define AUDIO_PLL       0x40080010u     /* N 11:5, enable 31:30, lock 28 */
#define AUDIO_PLL_FRAC  0x40080014u     /* F 30:14, busy 11 */
#define AUDIO_CLK       0x40080088u     /* bit 0: clock id 0x13 */
#define SYS_20          0x40000020u     /* bit 2: during the codec RAM clear */
#define ANALOG_D8       0x400f70d8u     /* bit 1: set at codec init */
#define EFUSE_TRIM      0x4009902cu     /* L 6:0, R 13:7 */

#define GATE_CODEC      0x25
#define GATE_CODEC_RAM  0x20
#define GATE_EFUSE      0x58

#define POLL_US         100000u

static bool poll(uint32_t reg, uint32_t mask, uint32_t want)
{
    uint32_t t0 = sl6806_usec();
    while ((REG(reg) & mask) != want)
        if (sl6806_usec() - t0 > POLL_US)
            return false;
    return true;
}

/* Clock gate pairs: 0x70/0x74/0x78 then 0x60/0x64/0x68 by id / 32 */
static bool gate(unsigned id, bool on)
{
    uint32_t a = 0x40080070u + 4 * (id >> 5), b = 0x40080060u + 4 * (id >> 5);
    uint32_t bit = 1u << (id & 31);
    if (on) {
        REG(a) |= bit;
        REG(b) |= bit;
        return poll(b, bit, bit);
    }
    REG(b) &= ~bit;
    REG(a) &= ~bit;
    return true;
}

static void set_bits(uint32_t reg, uint32_t mask, uint32_t value)
{
    REG(reg) = (REG(reg) & ~mask) | value;
}

bool sl6806_codec_init(void)
{
    REG(ANALOG_D8) |= 1u << 1;
    if (!gate(GATE_CODEC, true))
        return false;
    REG(AUDIO_CLK) |= 1u << 0;

    /* codec RAM clear, with the RAM's gate on only meanwhile */
    REG(DAC_CTRL) |= 1u << 0;
    udelay(20);
    for (int c = 0; c < DAC_CHANNELS; c++)
        set_bits(DAC_CH_VOL(c), 0x1ffu, 0x1ffu);
    if (!gate(GATE_CODEC_RAM, true))
        return false;
    REG(SYS_20) |= 1u << 2;
    bool clear = true;
    for (uint32_t a = CODEC_RAM; a < CODEC_RAM_END; a += 4) {
        int tries = 20;
        do
            REG(a) = 0;
        while (REG(a) != 0 && --tries);
        clear = clear && tries;
    }
    REG(SYS_20) &= ~(1u << 2);
    gate(GATE_CODEC_RAM, false);

    set_bits(DAC_CTRL, 0xf000u, 0);
    for (int c = 0; c < DAC_CHANNELS; c++)
        REG(DAC_CH_134(c)) &= ~(1u << 16);
    REG(CODEC_3C) |= 1u << 10;
    REG(CODEC_CTRL) |= 1u << 5;
    REG(CODEC_CTRL) |= CODEC_RESET;
    mdelay(1);
    REG(CODEC_CTRL) &= ~CODEC_RESET;
    return clear;
}

/* 512 fs from the 24 MHz crystal: f = 24 MHz * (N + 1 + F / 2^17) / 4 */
static bool pll_set(bool family_44k)
{
    uint32_t n = family_44k ? 2 : 3, f = family_44k ? 0x186c2 : 0x3126;
    if (!poll(AUDIO_PLL_FRAC, 1u << 11, 0))
        return false;
    int old = disable_irq_save();
    REG(AUDIO_PLL) = (REG(AUDIO_PLL) & 0xfc1f0000u) | 0x3000u | (n << 5);
    REG(AUDIO_PLL_FRAC) = (REG(AUDIO_PLL_FRAC) & 0x3800u) | 0x80000000u | 0x400u |
                          (f << 14);
    restore_irq(old);
    REG(AUDIO_PLL) |= 0xc0000000u;
    return poll(AUDIO_PLL, 1u << 28, 1u << 28);
}

static int rate_code(unsigned long rate)
{
    static const struct { unsigned long rate; uint8_t code; } codes[] = {
        { 8000, 0 }, { 12000, 1 }, { 11025, 2 }, { 16000, 3 }, { 24000, 4 },
        { 22050, 5 }, { 32000, 6 }, { 48000, 7 }, { 44100, 8 }, { 96000, 9 },
        { 88200, 0xa },
    };
    for (unsigned i = 0; i < ARRAYLEN(codes); i++)
        if (codes[i].rate == rate)
            return codes[i].code;
    return -1;
}

bool sl6806_codec_set_rate(unsigned long rate)
{
    int code = rate_code(rate);
    if (code < 0 || !pll_set(rate % 11025 == 0))
        return false;
    REG(CODEC_CTRL) |= CODEC_CTRL_PLAY;
    REG(DAC_110) &= ~0x03ffffffu;
    /* headphone channels 0 and 1 */
    set_bits(DAC_CTRL, DAC_CTRL_RATE | DAC_CTRL_CHS,
             ((uint32_t)code << 8) | (3u << 20) | (1u << 1));
    REG(PLAY_CTRL) |= PLAY_CTRL_16BIT;
    REG(DAC_HANDSHAKE) |= 1u << 1;
    if (!poll(DAC_HANDSHAKE, 1u << 1, 0))
        return false;
    REG(DAC_CH_MODE(0)) |= 3u;
    REG(DAC_CH_MODE(1)) |= 3u;
    REG(DAC_CH_MODE(2)) &= ~3u;
    return true;
}

void sl6806_codec_volume(int code)
{
    for (int c = 0; c < DAC_CHANNELS; c++)
        set_bits(DAC_CH_VOL(c), 0x1ffu, (uint32_t)code & 0x1ffu);
}

void sl6806_codec_enable(bool on)
{
    if (on)
        REG(PLAY_CTRL) |= PLAY_CTRL_ON;
    else
        REG(PLAY_CTRL) &= ~PLAY_CTRL_ON;
}

void sl6806_codec_start(const void *addr, size_t bytes)
{
    REG(PLAY_ADDR) = (uint32_t)addr;
    set_bits(PLAY_CTRL, 0xffff0000u, (uint32_t)bytes << 16);
    REG(PLAY_START) = ((uint32_t)(3 * bytes / 4) << 16) | 1u;
}

void sl6806_codec_stop(void)
{
    REG(DAC_FLUSH) = DAC_FLUSH_VALUE;
    REG(PLAY_START) |= 1u << 2;
    REG(PLAY_CTRL) &= ~PLAY_CTRL_ON;
}

uint32_t sl6806_codec_status(void)
{
    return REG(PLAY_CTRL);
}

void sl6806_codec_ack(uint32_t status)
{
    REG(PLAY_CTRL) = status;
}

static uint32_t efuse_trim(void)
{
    if (!gate(GATE_EFUSE, true))
        return 0;
    return REG(EFUSE_TRIM);
}

/* Headphone outputs L and R; the DAC must already run (on silence), so
 * the outputs come up on a steady signal */
void sl6806_codec_analog(bool on)
{
    if (on) {
        uint32_t trim = efuse_trim();
        REG(OUT_GAIN) |= OUT_GAIN_L_ON;
        REG(OUT_GAIN) |= OUT_GAIN_R_ON;
        REG(OUT_BIAS) |= 1u << 9;
        REG(OUT_CTRL) |= 1u << 17;
        REG(OUT_CTRL) |= 1u << 16;
        set_bits(OUT_BIAS, 0x30u, 0x20u);
        REG(OUT_CTRL) |= 1u << 20;
        REG(OUT_BIAS) |= 1u << 11;
        REG(OUT_DRV(0)) |= 1u << 15;
        REG(OUT_DRV(1)) |= 1u << 15;
        REG(OUT_TRIM(0)) = trim & 0x7fu;
        REG(OUT_TRIM(1)) = (trim >> 7) & 0x7fu;
        mdelay(10);
        REG(OUT_DRV(0)) |= 1u << 28;
        REG(OUT_DRV(1)) |= 1u << 28;
        REG(OUT_DRV(0)) |= 1u << 29;
        REG(OUT_DRV(1)) |= 1u << 29;
        REG(OUT_CTRL) |= 0x30u;
        REG(OUT_CTRL) |= 0x3u;
        mdelay(10);
        REG(OUT_DRV(0)) |= 0xfffu;
        REG(OUT_DRV(1)) |= 0xfffu;
        mdelay(10);
        REG(OUT_CTRL) &= ~0x3u;
        set_bits(OUT_GAIN, OUT_GAIN_CODES, 0);
    } else {
        set_bits(OUT_GAIN, OUT_GAIN_CODES, 0);
        for (int i = 0; i < 10 && (REG(OUT_GAIN) & OUT_GAIN_RAMP); i++)
            mdelay(1);
        mdelay(10);
        for (int c = 0; c < DAC_CHANNELS; c++)
            REG(OUT_DRV(c)) &= ~0xfffu;
        REG(OUT_CTRL) &= ~0x430u;
        for (int c = 0; c < DAC_CHANNELS; c++)
            REG(OUT_DRV(c)) &= ~(1u << 29);
        for (int c = 0; c < DAC_CHANNELS; c++)
            REG(OUT_DRV(c)) &= ~(1u << 28);
        REG(OUT_BIAS) &= ~(1u << 9);
        set_bits(CH2_GAIN, 0x1f0000u, 0);
    }
}
