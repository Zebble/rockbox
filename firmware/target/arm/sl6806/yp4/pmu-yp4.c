/* SPDX-License-Identifier: GPL-2.0-or-later */
/* PMU bridge access, bounded polls (protocol: sl6806.h, PMU bridge). */
#include "system.h"
#include "pmu-yp4.h"

#define POLL_US     500u            /* between busy polls: reading right after
                                       busy clears gave stale data on the YP3 */
#define POLL_BUDGET 64u             /* 32 ms a transfer */

static volatile bool locked;
static uint32_t async_command;
static bool async_read;

bool yp4_pmu_try_lock(void)
{
    int oldlevel = disable_irq_save();
    bool got = !locked;
    locked = true;
    restore_irq(oldlevel);
    return got;
}

void yp4_pmu_unlock(void)
{
    locked = false;
}

static uint32_t command_word(uint8_t index, bool write)
{
    return ((uint32_t)index << 8) |
           (write ? SL6806_PMU_CMD_WRITE : SL6806_PMU_CMD_READ);
}

static bool command_start(uint32_t command)
{
    if (REG(SL6806_PMU_CMD) & SL6806_PMU_START)
        return false;
    REG(SL6806_PMU_CMD) = command;
    if (REG(SL6806_PMU_CMD) != command)
        return false;
    REG(SL6806_PMU_CMD) = command | SL6806_PMU_START;
    return true;
}

static bool command(uint32_t command)
{
    if (!command_start(command))
        return false;
    for (unsigned i = 0; i < POLL_BUDGET; i++) {
        udelay(POLL_US);
        uint32_t v = REG(SL6806_PMU_CMD);
        if (!(v & SL6806_PMU_START))
            return v == command &&
                   !(REG(SL6806_PMU_STATUS) & SL6806_PMU_STATUS_ERROR);
    }
    return false;
}

bool yp4_pmu_read(uint8_t index, uint8_t *value)
{
    if (!command(command_word(index, false)))
        return false;
    *value = (uint8_t)REG(SL6806_PMU_RDATA);
    return true;
}

bool yp4_pmu_write(uint8_t index, uint8_t value)
{
    REG(SL6806_PMU_WDATA) = value;
    return command(command_word(index, true));
}

bool yp4_pmu_async_start(uint8_t index, bool write, uint8_t value)
{
    if (write)
        REG(SL6806_PMU_WDATA) = value;
    async_command = command_word(index, write);
    async_read = !write;
    return command_start(async_command);
}

int yp4_pmu_async_done(uint8_t *value)
{
    uint32_t v = REG(SL6806_PMU_CMD);
    if (v & SL6806_PMU_START)
        return 0;
    if (v != async_command || (REG(SL6806_PMU_STATUS) & SL6806_PMU_STATUS_ERROR))
        return -1;
    if (async_read)
        *value = (uint8_t)REG(SL6806_PMU_RDATA);
    return 1;
}
