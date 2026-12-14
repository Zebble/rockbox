/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SL6806 system support: the tick on SysTick, delays on the 1 MHz counter.
 * Clocks stay as the boot ROM leaves them (64 MHz, measured). */
#include "config.h"
#include "system.h"
#include "tick.h"
#include "cpu.h"

#define REG(a) (*(volatile uint32_t *)(a))

#define SYST_ENABLE    (1u << 0)
#define SYST_TICKINT   (1u << 1)
#define SYST_CPU_CLOCK (1u << 2)    /* SysTick on the processor clock */

void system_init(void)
{
}

void tick_start(unsigned int interval_in_ms)
{
    REG(SL6806_SYST_CSR) = 0;
    REG(SL6806_SYST_RVR) = CPU_FREQ / 1000 * interval_in_ms - 1;
    REG(SL6806_SYST_CVR) = 0;
    REG(SL6806_SYST_CSR) = SYST_ENABLE | SYST_TICKINT | SYST_CPU_CLOCK;
}

void systick_handler(void)
{
    call_tick_tasks();
}

void udelay(uint32_t us)
{
    uint32_t t0 = sl6806_usec();
    while (sl6806_usec() - t0 <= us)
        ;
}

/* No reboot path yet (no software way back into ROM USB): stop here and
 * let the host see the player gone quiet. */
void system_reboot(void)
{
    disable_irq();
    for (;;)
        ;
}

void system_exception_wait(void)
{
    for (;;)
        ;
}

int system_memory_guard(int newmode)
{
    (void)newmode;
    return 0;
}

/* The Cortex-M4 has no caches: barriers are enough. */
void commit_dcache(void) { __asm__ volatile ("dsb" ::: "memory"); }
void commit_discard_dcache(void) { commit_dcache(); }
void commit_discard_idcache(void)
{
    __asm__ volatile ("dsb\n isb" ::: "memory");
}
void commit_discard_dcache_range(const void *p, unsigned int n)
{
    (void)p; (void)n; commit_dcache();
}
void commit_dcache_range(const void *p, unsigned int n)
{
    (void)p; (void)n; commit_dcache();
}
void discard_dcache_range(const void *p, unsigned int n)
{
    (void)p; (void)n; commit_dcache();
}
