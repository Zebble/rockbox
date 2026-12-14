/* SPDX-License-Identifier: GPL-2.0-or-later */
/* ADC for the key ladders (hardware.md, Keys): channels 0 and 9 convert
 * continuously once set up; a sample is the latest 12-bit reading. */
#include "system.h"
#include "adc.h"

#define CLK_WAIT_US    1000u

static const struct { unsigned channel, pad; } keys[] = {
    { ADC_KEYS_A, 9 },          /* pad 1.9 */
    { ADC_KEYS_B, 0 },          /* pad 1.0 */
};

static bool running;

static void pad_analog(unsigned pin)
{
    const uint32_t bank = SL6806_GPIO_BANK1;
    unsigned m = (pin & 7) * 4, p = (pin & 15) * 2;
    REG(SL6806_GPIO_MUX(bank, pin)) |= 0xfu << m;      /* SL6806_MUX_ANALOG */
    REG(SL6806_GPIO_DRIVE(bank, pin)) &= ~(3u << p);
    REG(SL6806_GPIO_PULLA(bank, pin)) &= ~(3u << p);
    REG(SL6806_GPIO_PULLB(bank, pin)) &= ~(3u << p);
}

void adc_init(void)
{
    REG(SL6806_CLK_ADC_A) |= SL6806_CLK_ADC_BIT;
    REG(SL6806_CLK_ADC_B) |= SL6806_CLK_ADC_BIT;
    uint32_t t0 = sl6806_usec();
    while (!(REG(SL6806_CLK_ADC_B) & SL6806_CLK_ADC_BIT))
        if (sl6806_usec() - t0 > CLK_WAIT_US)
            return;                     /* no clock: adc_read() says no key */
    udelay(2);
    REG(SL6806_ADC_MODE(0)) = 0;
    REG(SL6806_ADC_MODE(8)) = 0;
    REG(SL6806_ADC_0C) = 0;
    REG(SL6806_ADC_RUN) = SL6806_ADC_RUN_ON;
    REG(SL6806_ADC_CTRL) = SL6806_ADC_CTRL_ON;
    udelay(5);
    for (unsigned i = 0; i < ARRAYLEN(keys); i++) {
        unsigned ch = keys[i].channel;
        REG(SL6806_ADC_CFG(ch)) = SL6806_ADC_CFG_KEYS;
        REG(SL6806_ADC_MODE(ch)) = (REG(SL6806_ADC_MODE(ch)) &
                                    ~(0xfu << SL6806_ADC_MODE_SHIFT(ch))) |
                                   SL6806_ADC_MODE_KEYS << SL6806_ADC_MODE_SHIFT(ch);
        REG(SL6806_ADC_0C) |= 1u << ch;
        REG(SL6806_ADC_CTRL) |= 1u << ch;
        pad_analog(keys[i].pad);
    }
    running = true;
}

unsigned short adc_read(int channel)
{
    if (!running || channel < 0 || channel >= NUM_ADC_CHANNELS)
        return 0xfff;                   /* reads as no key */
    return REG(SL6806_ADC_DATA(channel)) & 0xfff;
}
