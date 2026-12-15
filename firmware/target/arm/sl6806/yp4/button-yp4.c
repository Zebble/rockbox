/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 keys (hardware.md, Keys): two ADC ladders, read every tick, and the
 * power key's PMU events, read and cleared through the bridge a step a tick.
 * A ladder key counts once two ticks in a row agree (a release passes
 * through the other bands). */
#include "config.h"
#include "system.h"
#include "button.h"
#include "adc.h"
#include "pmu-yp4.h"
#ifdef HAVE_DEVLOG
#include "devlog.h"
#endif

/* A key is the first band the sample is below; at or above the last, none */
struct band { unsigned short below; unsigned short button; };
static const struct band ladder_a[] = {     /* channel 0 */
    { 0x3e8, BUTTON_MENU }, { 0xaf0, BUTTON_BACK }, { 0xf3c, BUTTON_UP },
};
static const struct band ladder_b[] = {     /* channel 9 */
    { 0x320, BUTTON_DOWN }, { 0xaf0, BUTTON_LEFT }, { 0xf3c, BUTTON_RIGHT },
};

static int ladder(int channel, const struct band *b, size_t n)
{
    unsigned short v = adc_read(channel);
    for (size_t i = 0; i < n; i++)
        if (v < b[i].below)
            return b[i].button;
    return 0;
}

static int last_scan, ladder_keys;

/* The power key: idle -> reading the events -> clearing them -> (while it
 * is down) reading its level -> idle. Press and short release come as
 * events; a press held past 0.94 s ends with no release event (measured),
 * so while the key is down its level (PMU 0x2a bit 1) decides. */
static enum { PMU_IDLE, PMU_READING, PMU_CLEARING, PMU_LEVEL } pmu_step;
static bool pmu_owned, power_key, release_next;
static uint8_t pmu_events;

static bool level_start(void)
{
    if (!power_key || release_next)
        return false;
    if (!yp4_pmu_async_start(PMU_STATUS, false, 0))
        return false;
    pmu_step = PMU_LEVEL;
    return true;
}

static void power_key_step(void)
{
    uint8_t v;
    int done;

    switch (pmu_step) {
    case PMU_IDLE:
        if (release_next) {             /* a tap: down for one scan, now up */
            power_key = release_next = false;
            return;
        }
        if (!yp4_pmu_try_lock())
            return;
        pmu_owned = true;
        if (yp4_pmu_async_start(PMU_KEY_EVENTS, false, 0))
            pmu_step = PMU_READING;
        else
            break;
        return;
    case PMU_READING:
        if ((done = yp4_pmu_async_done(&v)) == 0)
            return;
        if (done > 0 && (v & PMU_KEY_ALL)) {
            pmu_events = v & PMU_KEY_ALL;
            bool press = pmu_events & PMU_KEY_PRESS;
            bool release = pmu_events & PMU_KEY_RELEASE;
            if (press && release)       /* a tap within one scan */
                power_key = release_next = true;
            else if (press)
                power_key = true;
            else if (release)
                power_key = false;
            if (yp4_pmu_async_start(PMU_KEY_EVENTS, true, pmu_events)) {
                pmu_step = PMU_CLEARING;
                return;
            }
        }
        if (level_start())
            return;
        break;
    case PMU_CLEARING:
        if (yp4_pmu_async_done(&v) == 0)
            return;
        if (level_start())
            return;
        break;
    case PMU_LEVEL:
        if ((done = yp4_pmu_async_done(&v)) == 0)
            return;
        if (done > 0 && !(v & PMU_KEY_DOWN))
            power_key = false;
        break;
    }
    pmu_step = PMU_IDLE;
    if (pmu_owned) {
        pmu_owned = false;
        yp4_pmu_unlock();
    }
}

void button_init_device(void)
{
    adc_init();
}

int button_read_device(void)
{
    int scan = ladder(ADC_KEYS_A, ladder_a, ARRAYLEN(ladder_a)) |
               ladder(ADC_KEYS_B, ladder_b, ARRAYLEN(ladder_b));
    if (scan == last_scan)
        ladder_keys = scan;
    last_scan = scan;
    power_key_step();
    int buttons = ladder_keys | (power_key ? BUTTON_SELECT : 0);
#ifdef HAVE_DEVLOG
    buttons |= dev_held_buttons();
#endif
    return buttons;
}
