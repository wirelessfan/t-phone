/* SPDX-License-Identifier: MIT
 *
 * port_ca7.c - U560 Cortex-A7 (AP) port of the dwc2 USB2.0 device driver.
 *
 * This file is the only place in the AP USB driver that knows about the
 * Cortex-A7 core and the U560 SoC: clock/PHY, interrupt controller, OS
 * detection timer, FreeRTOS delay, cable/reset policy and the old IPC glue.
 * dw_usbd_core.c talks exclusively to the usb_port_* API declared in
 * usb_port.h, so it stays CPU/SoC neutral (same split as the reference dwc2
 * driver, where the CR8/CM3 images select port/u560/<core>/port_*.c).
 *
 * Compile/link selection: Platform/Components/bw_usb/component.cmake adds
 * this file instead of a SoC port for the CA7 AP image.
 */
#include "dw_usbd_core.h"       /* brings in dw_usb2_hw.h register definitions */
#include "usb_port.h"
#include "dw_usb2_hw.h"
#include "dw_usb2_reg.h"
#include "usb_def.h"
#include "usb_dc_profile.h"
#include "basic_io.h"
#include "usleep.h"
#include "u560_aon_cu.h"
#include "gpio_pad.h"
#include "irq_ctrl.h"
#include "dw_timer.h"
#include "FreeRTOS.h"
#include "task.h"

/*lint -save -e**/

/* Host-OS identification state.  It belongs to the reset handler, which is
 * board glue and therefore lives here, not in the controller core. */
static uint8_t  g_usb_plat_flag;
static uint32_t g_usb_monTimer_start;
static uint32_t g_usb_monTimer_stop;

/* ------------------------------------------------------------------------- *
 * SoC level
 * ------------------------------------------------------------------------- */
uint32_t usb_port_get_base(void)
{
    return USB_PORT_USB_BASE;
}

uint32_t usb_port_get_irq_id(void)
{
    return (uint32_t)USB_PORT_IRQ_ID;
}

/*
 * The CA7 controller reaches the low latency RAM directly; no address
 * translation is required.  A SoC with a remapped DMA window would do the
 * conversion here.
 */
uint32_t usb_port_dma_addr(const void *addr)
{
    return (uint32_t)(uintptr_t)addr;
}

uint8_t usb_port_is_asic(void)
{
    /* The AP firmware is only built for the ASIC (CHIP_ASIC_VERSION). */
    return 1U;
}

uint8_t usb_port_is_fpga(void)
{
    return  0U;
}

void usb_port_early_init(void)
{
    /* No boot-ROM patch hook on the CA7 AP image. */
}

uint32_t usb_port_get_phy_tx_status(uint8_t idx)
{
    uint32_t addr = (idx == 0U) ? 0x630C0050U : 0x630C0054U;
    return *(volatile uint32_t *)addr;
}

void usb_port_vote_per1_sleep(uint8_t enable)
{
    /* Per1 power domain is owned by the PS power manager on U560. */
    (void)enable;
}

uint32_t usb_port_get_plug_gpio(void)
{
    uint32_t level = 0U;

    gpio_read(USB_PORT_PLUG_GPIO_NUM, &level);
    g_dwc2_udc.LinkState = (uint8_t)level;
    return level;
}

void usb_port_rndis_reset_state(void)
{
#ifdef RNDIS_ENABLE
    set_ecm_state(0);
#endif
}

uint8_t usb_port_is_ecm_net(void)
{
    /* The CA7 image has no IPC monitor link; the network flavour is not
     * negotiated here. */
    return 0U;
}

/* ------------------------------------------------------------------------- *
 * CPU / OS level (Cortex-A7 + FreeRTOS)
 * ------------------------------------------------------------------------- */
void usb_port_mon_timer_start(void)
{
    /* 2 MHz PWM timer 1, free running */
    dw_timer_start(PWM_TIMER1, 0);
    dw_timer_set(PWM_TIMER1, 0xFFFFFFFFU);
    dw_timer_start(PWM_TIMER1, 1);
    g_usb_monTimer_start = usb_port_mon_timer_now();
}

uint32_t usb_port_mon_timer_now(void)
{
    return (uint32_t)dw_timer_current_value(PWM_TIMER1);
}

void usb_port_delay_us(uint32_t us)
{
    usleep(us);
}

void usb_port_delay_ms(uint32_t ms, uint8_t in_task)
{
    if (in_task) {
        vTaskDelay(ms);
        return;
    }
    usb_port_delay_us(ms * 1000U);
}

void usb_port_delay_dev_mode(uint32_t ms, uint8_t in_task)
{
    /* Force-device-mode wait: only needed on silicon.  The AP image always
     * busy-waits here because the interrupt may not be wired up yet. */
    (void)in_task;
    usb_port_delay_us(ms * 1000U);
}

void usb_port_irq_install(void (*handler)(void))
{
    IRQ_RegisterCallBack(USB_PORT_IRQ_ID, handler);
}

void usb_port_irq_uninstall(void)
{
    IRQ_DeRegister(USB_PORT_IRQ_ID);
}

void usb_port_irq_disable(void)
{
    IRQ_Disable(USB_PORT_IRQ_ID);
}

void usb_port_irq_enable(void)
{
    IRQ_Enable(USB_PORT_IRQ_ID);
}

void usb_port_irq_clear_pending(void)
{
    /* GIC pending bits are cleared by the interrupt controller wrapper. */
}

void usb_port_set_usb_init_done(uint8_t done)
{
    (void)done;
}

uint8_t usb_port_get_usb_init_done(void)
{
    return 0U;
}

void usb_port_assert_failed(const char *expr, const char *file, uint32_t line)
{
    USB_PORT_PRINTF("\n[usb assert] %s:%u  %s\n", file, (unsigned int)line, expr);
    for (;;) {
    }
}

/*
 * Board part of bring up.  The core has already reset the SG pool and
 * allocated the board's descriptor slices; here we only select the reset
 * handler matching the cable detection scheme of this board.
 */
void usb_port_low_level_init(void)
{
    g_dwc2_udc.ResetIntrHandler = usbdResetIntrHandler;
}

/* ------------------------------------------------------------------------- *
 * Cable / link management (board glue, formerly in dw_usbd_core.c)
 * ------------------------------------------------------------------------- */
void usbd_send_msg_to_admin(uint32_t ulEvent)
{
    /* No administration task in the AP image. */
    (void)ulEvent;
}

void usbd_link_isr_handle(void)
{
    if (USB_SET_ADDRESS_NONE == g_dwc2_udc.SetAddress) {
        usbd_unplug_reconnect();
        USB_PORT_PRINTF("usb plug out\n");
    } else {
        USB_PORT_PRINTF("usb plug in <0x%x>\n", g_dwc2_udc.SetAddress);
    }
}

void usbd_link_disconnect(uint32_t isInIsr)
{
    /* 1. disconnect, then let the host see the disconnect */
    usbd_core_link_disable();
    usb_port_delay_ms(5U, (uint8_t)isInIsr);

    /* 2. detach the controller interrupt line */
    usb_port_irq_disable();
    usbd_core_intr_mask_all();

    /* 3. close the keep-alive/link timer of the upper layer */
    g_dwc2_udc.ResetUpperCallBack(NULL);
    g_dwc2_udc.ResetDummyTst = 0U;
    usbd_send_msg_to_admin(USBD_EVENT_TYPE_RESET_STOP_TIMER);

    /* 4. reset all endpoints (hardware only) */
    if (usb_dc_deinit() != 0) return;
}

void usbd_link_connect(uint32_t isInIsr)
{
    int ret;

    usb_port_irq_disable();
    ret = usb_dc_init((uint8_t)isInIsr);
    usb_dc_notify_link_result(ret == 0);
    if (ret != 0) {
        usbd_core_link_disable();
        return;
    }
    usb_port_irq_enable();
    usbd_core_link_enable();
}

void usbd_unplug_reconnect(void)
{
    /* 1. mask all controller interrupts */
    usbd_core_intr_mask_all();

    /* 2. stop the link monitor timer of the upper layer */
    g_dwc2_udc.ResetUpperCallBack(NULL);
    g_dwc2_udc.ResetDummyTst = 0U;
    usbd_send_msg_to_admin(USBD_EVENT_TYPE_RESET_STOP_TIMER);

    /* 3. reset all endpoints */
    if (usb_dc_deinit() != 0) return;
    usb_port_delay_ms(500U, 1U);

    /* 4. stack init */
    usbd_core_reset_dbg_block();
    if (usb_dc_init(1U) != 0) return;
    g_dwc2_udc.ResetState = RST_USB_UNPLUG;
}

/* ------------------------------------------------------------------------- *
 * Reset interrupt handler (bus-event scheme, NTO/MPW removed)
 * ------------------------------------------------------------------------- */
void usbdResetIntrHandler(struct Usb_DevData *usbdInstance)
{
    (void)usbdInstance;

    USB_PORT_PRINTF("usbd: reset %d\n", g_dwc2_udc.ResetState);
    g_dwc2_udc.Ep0_intflg = 0U;

    /* First power-up: identify the host OS with the 2 MHz PWM timer. */
    if (usb_port_is_asic()) {
        if (g_usb_plat_flag == USB_BOOT_OS_SEQ_SETP1) {
            g_usb_monTimer_stop = usb_port_mon_timer_now();
            if ((g_usb_monTimer_start - g_usb_monTimer_stop) <=
                (USB_OS_PLAT_MONITOR_DELY * 2000U)) {
                if ((g_dwc2_udc.EnumStag == 0xABCD) &&
                    (g_dwc2_udc.ResetState == RST_START_DONE)) {
                    g_dwc2_udc.EnumStag = 0U;
                    g_dwc2_udc.Os = USBD_OS_LINUX;
                    g_dwc2_udc.ResetState = RST_USB_SET_PWRDNE;
                    g_usb_plat_flag = USB_BOOT_OS_SEQ_SETP2;
                    return;
                }
            } else {
                g_dwc2_udc.EnumStag = 0U;
                g_dwc2_udc.Os = usb_port_is_ecm_net() ? USBD_OS_LINUX : USBD_OS_WIN;
                g_usb_plat_flag = USB_BOOT_OS_SEQ_SETP2;
            }
        }
    }

    if (g_dwc2_udc.ResetState == RST_START_REQ) {
        g_usb_plat_flag = USB_BOOT_OS_SEQ_SETP1;
        usb_port_mon_timer_start();
        g_dwc2_udc.ResetState = RST_START_DONE;
    }

    /* Re-arm endpoint 0 and the DMA setup buffer after the bus reset. */
    usbd_core_reset_service(USB_OTG_DOEPMSK_STUPM | USB_OTG_DOEPMSK_XFRCM |
                            USB_OTG_DOEPMSK_OTEPSPRM,
                            USB_OTG_DIEPMSK_XFRCM);

    usb_port_rndis_reset_state();
}

/* ------------------------------------------------------------------------- *
 * IPC kick service (kept only for API compatibility on the CA7 image)
 * ------------------------------------------------------------------------- */
void USBD_IRQHandler_IPC_Kick_Handler(void)
{
    /* No CM3 monitor / IPC kick on this image. */
}

/*lint -restore*/
