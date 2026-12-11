/* SPDX-License-Identifier: MIT
 *
 * usb_port.h - porting (platform abstraction) layer of the dwc2 USB2.0 device
 *              controller driver.
 *
 * dw_usbd_core.c only talks to the controller registers and to the usb_port_*
 * API declared here.  Everything that depends on the CPU core (Cortex-A7),
 * on the SoC (U560 clock/PHY/interrupt controller) or on the board (cable
 * detection, OS identification timer, reset handler flavour) is implemented
 * in port/ca7/port_ca7.c.  This mirrors the layout of the reference dwc2
 * driver (usb/port/u560/...).
 */
#ifndef __USB_PORT_H__
#define __USB_PORT_H__

#include <stdint.h>
#include "platform_config.h"
#include "armv7_system.h"       /* U560_USB_BASE / USB_IRQn */
#include "basic_io.h"           /* io_printf */

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------- *
 * Fixed platform properties used by the controller register headers
 * ------------------------------------------------------------------------- */
#ifndef USB_PORT_SOC_U560
#define USB_PORT_SOC_U560       1
#endif

#ifndef USB_PORT_CORE_CA7
#define USB_PORT_CORE_CA7       1
#endif

#ifndef USB_PORT_USB_BASE
#define USB_PORT_USB_BASE       (U560_USB_BASE)
#endif

#ifndef USB_PORT_IRQ_ID
#define USB_PORT_IRQ_ID         (USB_IRQn)
#endif

/* Kept as aliases: legacy code in the wrapper and in the register headers
 * still refers to the old names. */
#ifndef USB_BASE
#define USB_BASE                USB_PORT_USB_BASE
#endif
#ifndef USB_DEV_INT_ID
#define USB_DEV_INT_ID          USB_PORT_IRQ_ID
#endif

/* GPIO pad sampled for cable detection, must match the board schematic. */
#ifndef USB_PORT_PLUG_GPIO_NUM
#define USB_PORT_PLUG_GPIO_NUM  59
#endif

/* Section attribute of the driver state.  The core itself knows nothing
 * about the memory layout of a particular board. */
#if defined(CONFIG_PLATFORM_CHIP) && !defined(U560_CA7)
#define USB_PORT_TRACE_SECTION  __attribute__((section(".ps_phy_ocm_s5"), aligned(64)))
#else
#define USB_PORT_TRACE_SECTION
#endif

/* ------------------------------------------------------------------------- *
 * Generic helpers used by the core
 * ------------------------------------------------------------------------- */
#ifndef USB_PORT_PRINTF
#define USB_PORT_PRINTF(...)    io_printf(__VA_ARGS__)
#endif

/* Full-system barriers.  The core uses these around descriptor/DMA handover;
 * the implementation is supplied by the port header. */
#ifndef USB_PORT_DSB
#define USB_PORT_DSB()          __asm volatile("dsb sy" : : : "memory")
#endif
#ifndef USB_PORT_DMB
#define USB_PORT_DMB()          __asm volatile("dmb sy" : : : "memory")
#endif

/**
 * Driver invariant check.  Replaces the old COM_ASSERT() (which pulled the
 * VOS headers into the core) with a single port hook.
 */
#ifndef usbd_assert
#define usbd_assert(expr)                                                       \
    do {                                                                        \
        if (!(expr)) {                                                          \
            usb_port_assert_failed(#expr, __FILE__, (uint32_t)__LINE__);         \
        }                                                                       \
    } while (0)
#endif

/* ------------------------------------------------------------------------- *
 * SoC level (U560)
 * ------------------------------------------------------------------------- */
uint32_t usb_port_get_base(void);
uint32_t usb_port_get_irq_id(void);
/** CPU pointer -> address to program into DIEPDMA/DOEPDMA. */
uint32_t usb_port_dma_addr(const void *addr);
/** 1 on ASIC, 0 on FPGA/emulation. */
uint8_t  usb_port_is_asic(void);
uint8_t  usb_port_is_fpga(void);
/** SoC / boot-ROM pre-initialisation performed before the PHY select/reset. */
void     usb_port_early_init(void);
uint32_t usb_port_get_phy_tx_status(uint8_t idx);
/** Peripheral power-domain sleep vote (no-op on U560 CA7). */
void     usb_port_vote_per1_sleep(uint8_t enable);
/** Board part of the controller bring up: chooses the reset handler. */
void     usb_port_low_level_init(void);
/** Cable GPIO level (1 = plugged). */
uint32_t usb_port_get_plug_gpio(void);
/** Reset the optional RNDIS/ECM state after a bus reset. */
void     usb_port_rndis_reset_state(void);
uint8_t  usb_port_is_ecm_net(void);

/* ------------------------------------------------------------------------- *
 * CPU / OS level (Cortex-A7 + FreeRTOS)
 * ------------------------------------------------------------------------- */
void     usb_port_delay_us(uint32_t us);
void     usb_port_delay_ms(uint32_t ms, uint8_t in_task);
void     usb_port_delay_dev_mode(uint32_t ms, uint8_t in_task);
void     usb_port_mon_timer_start(void);
uint32_t usb_port_mon_timer_now(void);
void     usb_port_irq_install(void (*handler)(void));
void     usb_port_irq_uninstall(void);
void     usb_port_irq_disable(void);
void     usb_port_irq_enable(void);
void     usb_port_irq_clear_pending(void);
void     usb_port_set_usb_init_done(uint8_t done);
uint8_t  usb_port_get_usb_init_done(void);
void     usb_port_assert_failed(const char *expr, const char *file, uint32_t line);

#ifdef __cplusplus
}
#endif

#endif /* __USB_PORT_H__ */
