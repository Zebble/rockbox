/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SL6806 system support: the tick on SysTick, delays on the 1 MHz counter.
 * Clocks stay as the boot ROM leaves them (64 MHz, measured), apart from
 * the flash controller's (flash-sl6806.c). */
#include "config.h"
#include "system.h"
#include "wdt-sl6806.h"
#include "usb-target.h"
#include "tick.h"
#include "panic.h"
#include "cpu.h"
#ifndef BOOTLOADER
#include "flash-sl6806.h"
#endif
#include "pmu-yp4.h"
#ifdef YP4_DEV
#include "dev-yp4.h"
#include "devlog.h"
#ifndef BOOTLOADER
#include <string.h>
#include "lcd.h"
#include "font.h"
#endif
#endif


#define SYST_ENABLE    (1u << 0)
#define SYST_TICKINT   (1u << 1)
#define SYST_CPU_CLOCK (1u << 2)    /* SysTick on the processor clock */

/* The CPU clock, measured: 64 MHz in ROM USB, 192 MHz after the stock
 * bootloader (xip-facts Q11) */
static uint32_t cpu_hz = CPU_FREQ;

static uint32_t measure_cpu_hz(void)
{
    REG(SL6806_SYST_CSR) = 0;
    REG(SL6806_SYST_RVR) = 0x00ffffff;
    REG(SL6806_SYST_CVR) = 0;
    REG(SL6806_SYST_CSR) = SYST_ENABLE | SYST_CPU_CLOCK;
    uint32_t t0 = sl6806_usec();
    while (sl6806_usec() == t0)
        ;
    uint32_t c0 = REG(SL6806_SYST_CVR);
    t0 = sl6806_usec();
    while (sl6806_usec() - t0 < 10000)
        ;
    uint32_t c1 = REG(SL6806_SYST_CVR);
    REG(SL6806_SYST_CSR) = 0;
    /* 10 ms: 1.92 M counts at 192 MHz, within 24 bits */
    return ((c0 - c1) & 0x00ffffff) * 100u;
}

/* Clocks the drivers expect on, as the boot ROM's USB mode leaves them;
 * the stock bootloader gates all of them off first (xip-facts Q11) */
static void clocks_init(void)
{
    static const uint32_t gates[3] = { 0x00000002, 0x0000880a, 0x01100160 };
    REG(SL6806_CLK_PLL_DIV) |= 0x70;
    for (unsigned i = 0; i < 3; i++)
        REG(SL6806_CLK_ENA_70 + 4 * i) |= gates[i];
    for (unsigned i = 0; i < 3; i++)
        REG(SL6806_CLK_ENA_60 + 4 * i) |= gates[i];
}

/* The CPU at 192 MHz in ROM USB too, as after the stock bootloader: there
 * PLL1 runs at 192 MHz and clock 3 divides it by 3, so clock 3 goes to /1
 * (PLL1, the flash clock and the AHB clock are left as they are). The
 * level-1 settings first, as the bootloader writes them before raising the
 * clock (clock-facts Q4). From SRAM, IRQs off. */
__attribute__((section(".icode.cpu_clock")))
static void cpu_full_speed(void)
{
    uint32_t core = REG(SL6806_CLK_CORE);
    /* only the ROM USB state: clock 3 from PLL1 at 192 MHz, /3 */
    if (REG(SL6806_PLL1) != 0xd0010802u || (core & 3) != 1 ||
        (core & SL6806_CLK_CORE_DIV) != (2u << 2))
        return;
    int old = disable_irq_save();
    REG(SL6806_MEM_TIMING) = (REG(SL6806_MEM_TIMING) & 0xf8f8f8f8u & ~0x00b800b8u) |
                             0x04830483u;
    REG(SL6806_MEM_TIMING2) = (REG(SL6806_MEM_TIMING2) & ~0x1fu) | 0x13u;
    REG(SL6806_CLK_CORE) = core & ~SL6806_CLK_CORE_DIV;
    for (volatile int i = 0; i < 15; i++)
        ;
    while (REG(SL6806_CLK_CORE) & SL6806_CLK_CORE_BUSY)
        ;
    restore_irq(old);
}

void system_init(void)
{
    clocks_init();
    cpu_full_speed();
    cpu_hz = measure_cpu_hz();
#ifdef YP4_DEV
    yp4_dev_init();     /* the run config and the log ring (dev-yp4.c) */
    dev_log("cpu %lu kHz, pll1 %08lx, sfc clock %08lx, core clock %08lx, ahb %08lx",
            (unsigned long)(cpu_hz / 1000), (unsigned long)REG(SL6806_PLL1),
            (unsigned long)REG(SL6806_CLK_SFC), (unsigned long)REG(SL6806_CLK_CORE),
            (unsigned long)REG(0x40080048));
#endif
}

void tick_start(unsigned int interval_in_ms)
{
    REG(SL6806_SYST_CSR) = 0;
    REG(SL6806_SYST_RVR) = cpu_hz / 1000 * interval_in_ms - 1;
    REG(SL6806_SYST_CVR) = 0;
    /* Least urgent: its tasks run for milliseconds (Bluetooth's SBC
     * encoder), and the Bluetooth controller must get its interrupt within
     * a slot (625 us), or it sends queued packets twice or not at all. The
     * reset value, 0, is above every other line. */
    *(volatile uint8_t *)SL6806_SCB_SHPR_SYSTICK = 0xff;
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
#define USB_POWER          (USB_BASE + USB_REG_POWER)
#define ROM_VECTORS_SRAM   0x00800000
#define ROM_PROBE          0x0003cbec

static void __attribute__((noreturn, naked, used)) rom_probe_loop(uint32_t sp __attribute__((unused)))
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

/* From an exception handler: return from it into thread mode at
 * rom_probe_loop(SP), so the boot ROM's USB interrupt can get in. A frame
 * on the ROM's stack below SP: r0 = SP, pc = rom_probe_loop, xPSR Thumb;
 * no lazy FP state left pending; EXC_RETURN thread mode, MSP, basic frame.
 * Assumes this is the only active exception. */
static void __attribute__((noreturn, naked)) exit_to_rom_thread(uint32_t sp __attribute__((unused)))
{
    __asm__ volatile (
        "sub  r1, r0, #32\n"
        "msr  msp, r1\n"
        "str  r0, [r1, #0]\n"           /* r0 */
        "movs r2, #0\n"
        "str  r2, [r1, #4]\n"
        "str  r2, [r1, #8]\n"
        "str  r2, [r1, #12]\n"
        "str  r2, [r1, #16]\n"          /* r12 */
        "str  r2, [r1, #20]\n"          /* lr */
        "ldr  r2, =rom_probe_loop\n"
        "bic  r2, r2, #1\n"
        "str  r2, [r1, #24]\n"          /* pc */
        "mov  r2, #0x01000000\n"
        "str  r2, [r1, #28]\n"          /* xPSR: Thumb */
        "ldr  r2, =%0\n"
        "ldr  r3, [r2]\n"
        "bic  r3, r3, #1\n"
        "str  r3, [r2]\n"               /* FPCCR.LSPACT = 0 */
        "ldr  lr, =0xfffffff9\n"
        "dsb\n"
        "isb\n"
        "bx   lr\n"
        ".ltorg\n"
        :: "i"(SL6806_FPCCR));
}

#if defined(YP4_DEV) && !defined(BOOTLOADER)
/* No MPU here (its TYPE reads 0). The debug unit's comparators stop code that
 * runs in the boot ROM's first pages instead (a jump through a bad pointer
 * or return address; nothing here calls the ROM): DebugMonitor, exception
 * 12, at the first instruction there. Returns the bytes covered. */
#define DEMCR       0xe000edfc          /* bit 24 TRCENA, bit 16 MON_EN */
#define DWT_CTRL    0xe0001000          /* bits 31:28: comparators */
#define DWT_COMP(n) (0xe0001020 + 16 * (n))     /* +4 mask, +8 function */
static unsigned rom_trap(bool on)
{
    unsigned covered = 0;
    REG(DEMCR) |= 1u << 24;
    for (unsigned n = 0; n < REG(DWT_CTRL) >> 28; n++) {
        REG(DWT_COMP(n) + 8) = 0;
        if (!on)
            continue;
        REG(DWT_COMP(n) + 4) = 31;      /* reads back the widest there is */
        unsigned bits = MIN(REG(DWT_COMP(n) + 4) & 31, 17);
        REG(DWT_COMP(n) + 4) = bits;
        REG(DWT_COMP(n)) = covered;
        REG(DWT_COMP(n) + 8) = 4;       /* instruction address */
        covered += 1u << bits;
    }
    if (on)
        REG(DEMCR) |= 1u << 16;
    else
        REG(DEMCR) &= ~(1u << 16);
    return covered;
}

void sl6806_trap_rom(void)
{
    unsigned n = rom_trap(true);
    dev_log("code in the boot ROM below %x traps", n);
}
#endif

void sl6806_return_to_rom(void)
{
    disable_irq();
#if defined(YP4_DEV) && !defined(BOOTLOADER)
    rom_trap(false);
#endif
#if defined(YP4_DEV) && !defined(BOOTLOADER)
    yp4_boot_reason(false);     /* crashlog=1 set it */
#endif
    sl6806_wdt_stop();   /* the ROM has no handler for its IRQ */
    REG(SL6806_SYST_CSR) = 0;
    /* A tick that came due with interrupts off (a panic's wait) would fire
     * through the ROM's table once its loop turns them on */
    REG(SL6806_SCB_ICSR) = (1u << 25) | (1u << 27);
    for (unsigned i = 0; i < 8; ++i) {
        REG(SL6806_NVIC_ICER0 + 4 * i) = 0xffffffffu;
        REG(SL6806_NVIC_ICPR0 + 4 * i) = 0xffffffffu;
    }
#ifndef BOOTLOADER
    yp4_usb_rom_state();
#endif
    *(volatile uint8_t *)USB_POWER &= ~USB_POWER_SOFTCONN;
    udelay(500000);
#ifndef BOOTLOADER
    sl6806_flash_rom_state();
#endif

    REG(SL6806_SCB_VTOR) = ROM_VECTORS_SRAM;
    __asm__ volatile ("dsb\n isb" ::: "memory");
    uint32_t ipsr;
    __asm__ volatile ("mrs %0, ipsr" : "=r"(ipsr));
    if (ipsr & 0x1ff)
        exit_to_rom_thread(*(volatile uint32_t *)0x0);
    rom_probe_loop(*(volatile uint32_t *)0x0);
}

#if defined(YP4_DEV) || !defined(BOOTLOADER)
/* Faults and unexpected interrupts (UIE, system-arm-micro.c): dev builds
 * log where, then go back to the host; a release panics, so the player
 * says what happened and then starts again. The stacked frame is read as
 * it is: a fault from a broken stack may fault again here. */
uint32_t sl6806_fault_regs[8] __attribute__((used));     /* r4-r11 */
void __attribute__((naked)) sl6806_fault_entry(void)
{
    __asm__ volatile (
        "tst   lr, #4\n"
        "ite   eq\n"
        "mrseq r0, msp\n"
        "mrsne r0, psp\n"
        "mov   r1, lr\n"
        "ldr   r2, =sl6806_fault_regs\n"
        "stmia r2, {r4-r11}\n"
        "b     sl6806_fault\n"
        ".ltorg\n");
}

void __attribute__((noreturn, used)) sl6806_fault(const uint32_t *frame,
                                                  uint32_t exc_return)
{
    uint32_t ipsr;
    __asm__ volatile ("mrs %0, ipsr" : "=r"(ipsr));
#ifdef YP4_DEV
    dev_log_raw("FAULT: exception %lu, pc %08lx lr %08lx, cfsr %08lx hfsr %08lx "
                "mmfar %08lx bfar %08lx, exc_return %08lx",
                (unsigned long)(ipsr & 0x1ff), (unsigned long)frame[6],
                (unsigned long)frame[5], (unsigned long)REG(SL6806_SCB_CFSR),
                (unsigned long)REG(SL6806_SCB_HFSR), (unsigned long)REG(SL6806_SCB_MMFAR),
                (unsigned long)REG(SL6806_SCB_BFAR), (unsigned long)exc_return);
    const uint32_t *r = sl6806_fault_regs;
    dev_log_raw("r0-r3 %08lx %08lx %08lx %08lx r12 %08lx psr %08lx sp %08lx",
                (unsigned long)frame[0], (unsigned long)frame[1], (unsigned long)frame[2],
                (unsigned long)frame[3], (unsigned long)frame[4], (unsigned long)frame[7],
                (unsigned long)(frame + 8));
    dev_log_raw("r4-r11 %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx",
                (unsigned long)r[0], (unsigned long)r[1], (unsigned long)r[2],
                (unsigned long)r[3], (unsigned long)r[4], (unsigned long)r[5],
                (unsigned long)r[6], (unsigned long)r[7]);
    sl6806_return_to_rom();
#else
    static bool again;
    if (again)                      /* the panic itself faulted */
        system_reboot();
    again = true;
    (void)exc_return;
    panicf("Fault %lu pc %08lx lr %08lx cfsr %08lx bfar %08lx",
           (unsigned long)(ipsr & 0x1ff), (unsigned long)frame[6],
           (unsigned long)frame[5], (unsigned long)REG(SL6806_SCB_CFSR),
           (unsigned long)REG(SL6806_SCB_BFAR));
#endif
    for (;;)
        ;
}
#endif

/* A run the host started goes back to it (ROM USB); otherwise reboot
 * through the stock bootloader (power-yp4.c) */
void system_reboot(void)
{
#ifdef YP4_DEV
    if (yp4_dev_from_host())
        sl6806_return_to_rom();
#endif
    disable_irq();
    sl6806_wdt_stop();
    yp4_reboot();
}

#if defined(YP4_DEV) && !defined(BOOTLOADER)
/* A run without the host: the log's last lines under the panic text, as
 * the reset pin that gets the player back to the host clears the log */
static void panic_show_log(void)
{
    static char buf[1024];
    uint32_t head = dev_log_head();
    uint32_t pos = head > sizeof buf - 1 ? head - (sizeof buf - 1) : 0;
    size_t n = dev_log_read(&pos, buf, sizeof buf - 1);
    buf[n] = '\0';
    char *lines[16];
    int count = 0;
    for (char *p = buf, *line = buf; *p; p++) {
        if (*p == '\n') {
            *p = '\0';
            if (line != buf || head <= sizeof buf - 1) {    /* skip a cut line */
                if (count == 16)
                    memmove(lines, lines + 1, 15 * sizeof *lines), count = 15;
                lines[count++] = line;
            }
            line = p + 1;
        }
    }
    lcd_setfont(FONT_SYSFIXED);
    for (int i = 0; i < count; i++)
        lcd_putsxy(0, 100 + i * 8, lines[i]);
    lcd_update();
}
#endif

void system_exception_wait(void)
{
    sl6806_wdt_stop();   /* keep the panic on screen */
#if defined(YP4_DEV) && !defined(BOOTLOADER)
    if (!yp4_dev_from_host())
        panic_show_log();
#endif
    /* The panic stays on screen 10 s, then panicf() calls system_reboot():
     * back to the host, or a reboot when no host started us. (From an
     * interrupt handler the boot ROM's USB IRQ may not get in: then the
     * player needs M + plug-in.) */
    uint32_t t0 = sl6806_usec();
    while (sl6806_usec() - t0 < 10000000u)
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

/* Not there yet: no I2C, no debug screens, no user timer (timer_set()
 * fails, so plugins that want the user timer go without it). */
void i2c_init(void) {}
bool dbg_ports(void) { return false; }
bool dbg_hw_info(void) { return false; }

bool timer_set(long cycles, bool start)
{
    (void)cycles;
    (void)start;
    return false;
}

bool timer_start(void) { return false; }
void timer_stop(void) {}
