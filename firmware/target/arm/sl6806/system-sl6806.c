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

/* Back to the boot ROM's USB download mode. The ROM's strap read sets pad
 * 1.9 up itself (it is on mux 3 in ROM USB, measured), so driving the pad
 * cannot assert the strap: skip it and run the ROM's boot probe (UART
 * loaders, then USB detect and download; hardware.md, "Boot chain") again
 * and again in the ROM's own context: its vector table in SRAM (VTOR
 * 0x800000 in ROM USB, measured), its stack top 0x806000 (ROM vector 0),
 * interrupts on. First drop the USB pull-up (MUSB POWER.SOFTCONN at
 * 0x40040001, set in ROM USB: measured) for 0.5 s, so the host sees the
 * device leave and enumerates the ROM's again. Our image must stay intact
 * while the probe runs (it lives above 0x810000; the ROM uses SRAM below
 * 0x806000). */
#define USB_POWER          0x40040001
#define USB_POWER_SOFTCONN 0x40u
#define ROM_VECTORS_SRAM   0x00800000
#define ROM_PROBE          0x0003cbec

static void __attribute__((noreturn, naked)) rom_probe_loop(uint32_t sp __attribute__((unused)))
{
    __asm__ volatile (
        "msr  msp, r0\n"
        "movs r1, #0\n"
        "msr  control, r1\n"
        "isb\n"
        "cpsie i\n"
        "1:\n"
        "ldr  r2, =%0\n"
        "blx  r2\n"
        "b    1b\n"
        ".ltorg\n"
        :: "i"(ROM_PROBE | 1));
}

void sl6806_return_to_rom(void)
{
    disable_irq();
    REG(SL6806_SYST_CSR) = 0;
    for (unsigned i = 0; i < 8; ++i) {
        REG(SL6806_NVIC_ICER0 + 4 * i) = 0xffffffffu;
        REG(SL6806_NVIC_ICPR0 + 4 * i) = 0xffffffffu;
    }
    *(volatile uint8_t *)USB_POWER &= ~USB_POWER_SOFTCONN;
    udelay(500000);

    REG(SL6806_SCB_VTOR) = ROM_VECTORS_SRAM;
    __asm__ volatile ("dsb\n isb" ::: "memory");
    rom_probe_loop(*(volatile uint32_t *)0x0);
}

void system_reboot(void)
{
    sl6806_return_to_rom();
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
