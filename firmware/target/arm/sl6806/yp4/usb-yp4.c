/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 USB: board side of the shared MUSB driver (sl6801/yp3/usb-drv-yp3.c).
 * The core, its registers, IRQs and DMA are the SL6801's; clock, PHY and
 * pads are not (re-yp4 usb-facts). Full speed on the PHY branch stock uses,
 * clocked from the 24 MHz crystal, so no PLL or clock 9 is involved. */
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "power.h"
#include "usb.h"
#include "usb_core.h"
#include "usb_drv.h"
#include "usb-target.h"
#include "devlog.h"
#ifdef YP4_DEV
#include "dev-yp4.h"
#endif

#define REG8(a) (*(volatile uint8_t *)(uintptr_t)(a))

#define GATE_POLLS          100000u
#define GATE_SETTLE_US      20u
#define ROLE_SETTLE_US      50000u  /* after the device-role bit (stock) */
#define DISCONNECT_US       3000u   /* after SOFTCONN goes off (stock) */
#define FLUSH_US            2000u   /* after the endpoint flushes (stock) */
/* Below Bluetooth's (bt-target.h); both lines alike: the driver's two
 * handlers must not interrupt each other */
#define USB_IRQ_PRIO        0xc0u

volatile uint8_t yp3_usb_softconn;

static bool prepared;

/* Registers our set-up changes, as they were before it (the boot ROM's USB
 * state in a dev run), in the order they are put back */
static const uint32_t saved_regs[] = {
    USB_PHY_314, USB_PHY_334, USB_PHY_310, USB_PHY_324, USB_PHY_344,
    SL6806_SYS_00, SL6806_CLK_USB_HS,   /* the clock last */
};
static uint32_t saved[ARRAYLEN(saved_regs)];
static bool have_saved;

static bool gate_on(void)
{
    int old = disable_irq_save();
    REG(SL6806_CLK_USB_A) |= SL6806_CLK_USB_BIT;
    REG(SL6806_CLK_USB_B) |= SL6806_CLK_USB_BIT;
    restore_irq(old);
    for (unsigned i = 0; i < GATE_POLLS; i++)
        if (REG(SL6806_CLK_USB_B) & SL6806_CLK_USB_BIT)
            return true;
    return false;
}

static void gate_off(void)
{
    int old = disable_irq_save();
    REG(SL6806_CLK_USB_B) &= ~SL6806_CLK_USB_BIT;
    REG(SL6806_CLK_USB_A) &= ~SL6806_CLK_USB_BIT;
    restore_irq(old);
}

static void reg_update(uint32_t reg, uint32_t clear, uint32_t set)
{
    int old = disable_irq_save();
    REG(reg) = (REG(reg) & ~clear) | set;
    restore_irq(old);
}

/* Pads 1.10 and 1.11: analog, level 0, drive 1, no pulls */
static void usb_pads(void)
{
    const uint32_t b = SL6806_GPIO_BANK1;
    for (unsigned pin = 10; pin <= 11; pin++) {
        unsigned m = (pin & 7) * 4, f = (pin & 15) * 2;
        reg_update(SL6806_GPIO_MUX(b, pin), 0, (uint32_t)SL6806_MUX_ANALOG << m);
        REG(SL6806_GPIO_CLR(b)) = 1u << pin;
        reg_update(SL6806_GPIO_DRIVE(b, pin), 3u << f, 1u << f);
        reg_update(SL6806_GPIO_PULLA(b, pin), 3u << f, 0);
        reg_update(SL6806_GPIO_PULLB(b, pin), 3u << f, 0);
    }
}

/* Fills the endpoint type table; without it usb_core cannot allocate bulk
 * endpoints and silently drops mass storage from the configuration. */
void usb_init_device(void)
{
    usb_drv_startup();
}

/* Called from the USB tick. External power (power-yp4.c, updated with each
 * battery sample) is the only cable signal: a PC and a charger look alike.
 * In a run the host started, USB stays the host tool's unless the run
 * config asks for it (usb=). */
int usb_detect(void)
{
#ifdef YP4_DEV
    if (yp4_dev_from_host() && !dev_usb_enabled)
        return USB_EXTRACTED;
#endif
    return yp3_usb_board_vbus_valid() ? USB_INSERTED : USB_EXTRACTED;
}

void usb_enable(bool on)
{
    if (on)
        usb_core_init();
    else
        usb_core_exit();
}

bool yp3_usb_board_vbus_valid(void)
{
    return power_input_status() != POWER_INPUT_NONE;
}

bool yp3_usb_board_prepare(void)
{
    if (prepared)
        return true;
    if (!gate_on()) {
        dev_log("usb: clock gate, no ack");
        return false;
    }
    udelay(GATE_SETTLE_US);
    /* the PHY words only with their clock on: without it an access may
     * hang the bus */
    uint32_t clk = REG(SL6806_CLK_USB_HS);
    reg_update(SL6806_CLK_USB_HS, 0, SL6806_CLK_USB_HS_ON);
    udelay(GATE_SETTLE_US);
    if (!have_saved) {
        for (unsigned i = 0; i < ARRAYLEN(saved_regs); i++)
            saved[i] = REG(saved_regs[i]);
        saved[ARRAYLEN(saved_regs) - 1] = clk;
        have_saved = true;
        dev_log("usb before: 314 %lx 334 %lx 310 %lx 324 %lx 344 %lx, "
                "sys %08lx clk %08lx, power %02x",
                (unsigned long)saved[0], (unsigned long)saved[1],
                (unsigned long)saved[2], (unsigned long)saved[3],
                (unsigned long)saved[4], (unsigned long)saved[5],
                (unsigned long)saved[6], REG8(USB_BASE + USB_REG_POWER));
    }
    /* The boot ROM's connection (a dev run): off long enough that the host
     * sees it leave before we appear */
    if (REG8(USB_BASE + USB_REG_POWER) & USB_POWER_SOFTCONN) {
        REG8(USB_BASE + USB_REG_POWER) &= ~USB_POWER_SOFTCONN;
        sleep(HZ / 2);
    }
    reg_update(SL6806_SYS_00, SL6806_SYS_00_USB, 0);
    usb_pads();
    reg_update(USB_PHY_344, 3u, 0);     /* LIKELY PHY power-down bits */
    reg_update(USB_PHY_324, 2u, 0);
    reg_update(USB_PHY_310, 0, 1u);     /* device role */
    udelay(ROLE_SETTLE_US);
    REG8(SL6806_NVIC_IPR(SL6806_USB_IRQ)) = USB_IRQ_PRIO;
    REG8(SL6806_NVIC_IPR(SL6806_USB_DMA_IRQ)) = USB_IRQ_PRIO;
    prepared = true;
    return true;
}

bool yp3_usb_board_controller_stage(enum yp3_usb_controller_stage stage)
{
    if (stage == YP3_USB_CONTROLLER_DISCONNECTED) {
        udelay(DISCONNECT_US);
        return true;
    }
    udelay(FLUSH_US);
    /* Full speed only, then what stock sets right before the pull-up */
    REG8(USB_BASE + USB_REG_POWER) &= ~USB_POWER_HSEN;
    reg_update(USB_PHY_334, 0, 1u);
    reg_update(USB_PHY_314, 0, 1u);
    dev_log("usb: ready, power %02x", REG8(USB_BASE + USB_REG_POWER));
    return true;
}

void yp3_usb_board_release(void)
{
    if (!prepared)
        return;
    yp3_usb_board_irq_enable(false);
    udelay(DISCONNECT_US);
    reg_update(SL6806_CLK_USB_HS, SL6806_CLK_USB_HS_ON, 0);
    gate_off();
    prepared = false;
}

void yp3_usb_board_irq_enable(bool enable)
{
    /* both lines are in the second NVIC word */
    const uint32_t bits = 1u << (SL6806_USB_IRQ - 32) |
                          1u << (SL6806_USB_DMA_IRQ - 32);
    if (enable) {
        REG(SL6806_NVIC_ICPR0 + 4) = bits;
        REG(SL6806_NVIC_ISER0 + 4) = bits;
    } else {
        REG(SL6806_NVIC_ICER0 + 4) = bits;
    }
}

void yp3_usb_drop_softconn(void)
{
    if (yp3_usb_softconn) {
        REG8(USB_BASE + USB_REG_POWER) &= ~USB_POWER_SOFTCONN;
        yp3_usb_softconn = 0;
    }
}

void yp4_usb_rom_state(void)
{
    if (!have_saved)
        return;
    gate_on();      /* off after a release: the registers need both */
    REG(SL6806_CLK_USB_HS) |= SL6806_CLK_USB_HS_ON;
    udelay(GATE_SETTLE_US);
    REG8(USB_BASE + USB_REG_POWER) &= ~USB_POWER_SOFTCONN;
    REG(USB_BASE + USB_DMA_CTRL0) = 0;
    for (unsigned i = 0; i < ARRAYLEN(saved_regs); i++)
        REG(saved_regs[i]) = saved[i];
}

/* IRQ 41 and 42 (vectors-sl6806.S) */
void sl6806_usb_irq(void)
{
    usb_drv_int();
}

void sl6806_usb_dma_irq(void)
{
    yp3_usb_drv_dma_int();
}
