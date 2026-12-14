/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 backlight: pad 1.3 as a GPIO output, on when high (measured). The
 * PWM channel the pad can also carry comes later. */
#include "config.h"
#include "backlight-target.h"
#include "cpu.h"
#include <stdint.h>

#define REG(a) (*(volatile uint32_t *)(a))
#define BL_BANK SL6806_GPIO_BANK1
#define BL_PIN  3u

bool backlight_hw_init(void)
{
    uint32_t s4 = (BL_PIN & 7) * 4, s2 = (BL_PIN & 15) * 2;
    REG(SL6806_GPIO_SET(BL_BANK)) = 1u << BL_PIN;
    REG(SL6806_GPIO_MUX(BL_BANK, BL_PIN)) =
        (REG(SL6806_GPIO_MUX(BL_BANK, BL_PIN)) & ~(0xfu << s4))
        | (SL6806_MUX_GPIO_OUT << s4);
    REG(SL6806_GPIO_DRIVE(BL_BANK, BL_PIN)) &= ~(3u << s2);
    return true;
}

void backlight_hw_on(void)
{
    REG(SL6806_GPIO_SET(BL_BANK)) = 1u << BL_PIN;
}

void backlight_hw_off(void)
{
    REG(SL6806_GPIO_CLR(BL_BANK)) = 1u << BL_PIN;
}
