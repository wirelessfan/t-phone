/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : main.c
Description : AP firmware initialization and scheduler startup.
History:
***************************************************************************/

#include "FreeRTOS.h"
#include "task.h"
#include "portable.h"
#include "t4mod_product.h"

#include "bsp_gic.h"
#include "bsp_uart.h"
#include "board_config.h"
#include "basic_io.h"
#include "cli_app.h"
#include "core_ca.h"
#include "ap_version.h"
#include "ap_crash_store.h"
#include "crash_diag.h"
#include "ap_sleep_ctrl.h"
#include "key.h"
#include "soc_reset.h"
#include "poweroff_charge.h"
#include "poweroff_charge_internal.h"
#include "runtime_power.h"
#include "u560_mod.h"
#include "sys_monitor.h"
#include "rtos_common_hooks.h"
#include "nand_lfs_port.h"
#include "u560_netif.h"
#if defined(ENABLE_U560_ETHERNET) && (ENABLE_U560_ETHERNET == 1)
#include "u560_eth_netif.h"
#endif
#include "tick_diag.h"
#include "u560_crashdump.h"
#include "u560_addr.h"
#include "lwip/stats.h"
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
#include "usb_diag.h"
#include "ap_diag/log_backend.h"
#include "u560_task_profile_diag.h"
#endif
#include "ap2syscore_comm.h"
#include "u560_vserial.h"
#if ENABLE_U560_CONTROL_PLANE
#include "u560_cp_monitor.h"
#if defined(ENABLE_U560_CP_STATE_MONITOR) && (ENABLE_U560_CP_STATE_MONITOR == 1)
#include "u560_cp_state_monitor.h"
#endif
#include "u560_cplog_trace_relay.h"
#endif
#if ENABLE_U560_NETWORK_5GNET
#include "u560_5gnet.h"
#endif
#if ENABLE_U560_AMP
#include "u560_apdiag_bridge.h"
#include "virtio_amp_ctrl.h"
#endif
#include "nand_lfs_port.h"

#include "mem_share.h"
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
#include "usb_cdc_handle.h"
#include "usb_rndis_netif.h"
#endif

#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
#include "u560_at_broker.h"
#if ENABLE_U560_UART_AT
#include "uart_at.h"
#endif
#endif

#include "bw_mdm_chan_internal.h"
#include "bwCmi.h"

#include <stdio.h>

#ifndef ENABLE_U560_BATTERY_POWER
#define ENABLE_U560_BATTERY_POWER 1
#endif

#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
extern void * volatile pxCurrentTCB;

/*
 * Capture AP DRAM and TOPRAM required for offline TRACE32 replay. The CP DRAM
 * image is retained separately for cross-core analysis and is not replayed.
 */
#define U560_CRASHDUMP_AP_FRONT_SIZE (7u * U560_MIB)
#define U560_CRASHDUMP_CP_FRONT_BASE 0x50000000u
#define U560_CRASHDUMP_CP_FRONT_SIZE (16u * U560_MIB)
#define U560_CRASHDUMP_TOPRAM_BASE   0x60200000u
#define U560_CRASHDUMP_TOPRAM_SIZE   (192u * U560_KIB)
#define U560_CRASHDUMP_CM3_LOW_BASE  0x00200000u
#define U560_CRASHDUMP_CM3_HIGH_BASE 0x00300000u
#define U560_CRASHDUMP_CM3_SIZE      (64u * U560_KIB)

#if (U560_AP_DRAM_SIZE < U560_CRASHDUMP_AP_FRONT_SIZE)
#error "AP DRAM is smaller than the crash replay window"
#endif

static const u560_crashdump_region_t s_crashdump_regions[] = {
    { "crash_snapshot", (const void *)&g_u560_crash_snapshot, sizeof(g_u560_crash_snapshot), 0U },
    { "cm3_0x00200000_64k", (const void *)(uintptr_t)U560_CRASHDUMP_CM3_LOW_BASE, U560_CRASHDUMP_CM3_SIZE, 0U },
    { "cm3_0x00300000_64k", (const void *)(uintptr_t)U560_CRASHDUMP_CM3_HIGH_BASE, U560_CRASHDUMP_CM3_SIZE, 0U },
    { "ap_dram_front_7m", (const void *)(uintptr_t)U560_AP_DRAM_BASE, U560_CRASHDUMP_AP_FRONT_SIZE, 0U },
    { "cp_dram_front_16m", (const void *)(uintptr_t)U560_CRASHDUMP_CP_FRONT_BASE, U560_CRASHDUMP_CP_FRONT_SIZE, 0U },
    { "topram_192k", (const void *)(uintptr_t)U560_CRASHDUMP_TOPRAM_BASE, U560_CRASHDUMP_TOPRAM_SIZE, 0U },
};
#endif

void rtos_printf_init(void);

#define U560_BOOT_CONTINUE_TASK_STACK (configMINIMAL_STACK_SIZE * 8U)
#define U560_BOOT_CONTINUE_TASK_PRIO  5U
#define U560_BOOT_HOST_READY_WAIT_MS  2400U

#if defined(ENABLE_U560_ETHERNET) && (ENABLE_U560_ETHERNET == 1)
static const uint8_t s_eth_mac[6] = { 0x02u, 0x00u, 0xBBu, 0x00u, 0x00u, 0x02u };
#endif

#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
static volatile uint32_t s_usb_early_init_ok;
#endif

/* Both module boards share flash with the CP, even without cellular networking. */
static void prvWaitForPsFlashRelease(void)
{
    volatile chip_common_mem_share_ctl_t *chipMemShrCtrPtr = getChipCommonMemShrCtrl();

    if ((chipMemShrCtrPtr->magic_version & 0xFFFFFF00u) == 0x5A5B5C00u) {
        if (chipMemShrCtrPtr->ps_startup_status < C_PS_STRUP_FLASH_USE_DONE)
        {
            bsp_uart_boot_puts("[boot] waiting for CP flash release\r\n");
        }
        while (chipMemShrCtrPtr->ps_startup_status < C_PS_STRUP_FLASH_USE_DONE) {
            __asm volatile("" ::: "memory");
        }
    }
}

#if ENABLE_U560_USB
static int prvShouldInitUsb(void)
{
#if defined(U560_USB_FORCE_INIT_IGNORE_AP_USEUSB) && (U560_USB_FORCE_INIT_IGNORE_AP_USEUSB == 1)
    return 1;
#endif

    volatile chip_common_mem_share_ctl_t *chipMemShrCtrPtr = getChipCommonMemShrCtrl();
    uint32_t spin = 10000000u;

    if ((chipMemShrCtrPtr != NULL) &&
        ((chipMemShrCtrPtr->magic_version & 0xFFFFFF00u) == 0x5A5B5C00u))
    {
        while ((chipMemShrCtrPtr->ps_startup_status < C_PS_STRUP_NVM_INIT_DONE) && (spin > 0u))
        {
            __asm volatile("" ::: "memory");
            spin--;
        }

#if defined(U560_BOARD_BOOT_TRACE) && (U560_BOARD_BOOT_TRACE == 1)
        char state[96];
        (void)snprintf(state, sizeof(state),
                       "[boot] USB ps_status=%d ap_start=%d ap_useusb=%d\r\n",
                       chipMemShrCtrPtr->ps_startup_status, chipMemShrCtrPtr->ap_start,
                       chipMemShrCtrPtr->ap_useusb);
        bsp_uart_boot_puts(state);
#endif
        return chip_is_ap_usb_owner((const chip_common_mem_share_ctl_t *)chipMemShrCtrPtr);
    }

    bsp_uart_boot_puts("[boot] invalid CP shared header\r\n");
    /* Leave USB with the CP until its ownership record is valid. */
    return 0;
}
#endif

int prvIsFactoryMode(void)
{
#if defined(U560_USB_FORCE_INIT_IGNORE_AP_USEUSB) && (U560_USB_FORCE_INIT_IGNORE_AP_USEUSB == 1)
    return 0;
#else
    int mode = u560_get_factory_mode();
    return mode < 0 ? 0 : mode;
#endif
}

int prvSetFactoryMode(int mode)
{
#if defined(U560_USB_FORCE_INIT_IGNORE_AP_USEUSB) && (U560_USB_FORCE_INIT_IGNORE_AP_USEUSB == 1)
    (void)mode;
    return -1;
#endif

    volatile chip_common_mem_share_ctl_t *chipMemShrCtrPtr = getChipCommonMemShrCtrl();

    if ((chipMemShrCtrPtr == NULL) ||
        ((chipMemShrCtrPtr->magic_version & 0xFFFFFF00u) != 0x5A5B5C00u))
    {
        return -1;
    }

    chipMemShrCtrPtr->ucFtmode = (uint8_t)(mode != 0 ? 1 : 0);
    return 0;
}

static void prvMarkApStarted(void)
{
    volatile chip_common_mem_share_ctl_t *chipMemShrCtrPtr = getChipCommonMemShrCtrl();

    /* CM3 gates SYS vserial polling on ap_start, so assert the AP-online
     * handshake early during CA7 boot before optional USB relay logic runs. */
    if ((chipMemShrCtrPtr != NULL) &&
        ((chipMemShrCtrPtr->magic_version & 0xFFFFFF00u) == 0x5A5B5C00u))
    {
        chipMemShrCtrPtr->ap_start = 1;
    }
}

static void prvPrintClockStatus(const char *phase)
{
    bsp_uart_diag_t uart_diag;
    u560_tick_diag_t tick_diag;

    bsp_uart_get_diag(&uart_diag);
    u560_tick_get_diag(&tick_diag);

    io_printf("u560 %s: uart init=%s base=0x%08lx clk=%lu baud=%lu divisor=%lu lcr=0x%02lx lsr=0x%02lx\r\n",
           phase,
           uart_diag.initialized ? "yes" : "no",
           (unsigned long)uart_diag.base,
           (unsigned long)uart_diag.clock_hz,
           (unsigned long)uart_diag.baudrate,
           (unsigned long)uart_diag.divisor,
           (unsigned long)uart_diag.lcr,
           (unsigned long)uart_diag.lsr);
    io_printf("u560 %s: tick cfg=%s cntfrq=%lu fallback=%lu tick_hz=%lu reload=%lu irq=%lu prio=%lu ctl=0x%lx\r\n",
           phase,
           tick_diag.configured ? "yes" : "no",
           (unsigned long)tick_diag.counter_freq_hz,
           (unsigned long)tick_diag.fallback_freq_hz,
           (unsigned long)tick_diag.tick_rate_hz,
           (unsigned long)tick_diag.reload_count,
           (unsigned long)tick_diag.gic_id,
           (unsigned long)tick_diag.priority,
           (unsigned long)tick_diag.control);
}


#define U560_NIC_USER_REG   0x6011C228u
static void u560_start_cr8(int core)
{
    volatile uint32_t *nic_user = (volatile uint32_t *)U560_NIC_USER_REG;

    if ((core != 0) && (core != 1))
    {
        return;
    }

    *nic_user |= ((core == 0) ? 0x00000100u : 0x00000200u);
    __asm volatile("dmb sy" ::: "memory");
}


static void prvPowerKeyNormalBoot(void *context)
{
    (void)context;

    if (!ap2syscore_comm_is_ready() &&
        ((u560_vserial_init_default() != 0) || (ap2syscore_comm_init() != 0)))
    {
        bsp_uart_boot_puts("[boot] CM3 unavailable, hold POWER to retry\r\n");
        return;
    }

    if (reset_mode_request(RESET_TO_NORMAL) == 0)
    {
        key_deinit_all();
    }
    else
    {
        bsp_uart_boot_puts("[boot] reset request failed, hold POWER to retry\r\n");
    }
}

static void prvBootContinueTask(void *pvParameters)
{
    (void)pvParameters;

    (void)u560_log_restore();
    if (!g_lfs_data_mounted) {
        u560_log_printf(U560_LOG_GLOBAL, U560_LOG_ERROR, "data mount failed");
    }

#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
    /* Start the local dump worker before the CP monitor can request recovery. */
    if (u560_cplog_trace_relay_init() != 0)
    {
        u560_log_printf(U560_LOG_MODEM, U560_LOG_ERROR, "CP trace relay init failed");
    }
#if ENABLE_U560_USB
    else if (s_usb_early_init_ok != 0U)
    {
        u560_cplog_trace_relay_set_ap_usb_enabled(1);
    }
#endif
#endif
    if (u560_vserial_init_default() != 0)
    {
        io_printf("u560 boot: vserial init failed\r\n");
    }
    else if ((ENABLE_U560_SLEEP ? ap_sleep_init() : ap2syscore_comm_init()) != 0)
    {
        io_printf("u560 boot: SYS comm init failed\r\n");
    }
    else
    {
        /* Factory reset needs the SYS channel even on boards without a battery. */
        if ((key_register_event_handler(KEY_ID_FACTORY_RESET, KEY_EVENT_LONG_RELEASE, factory_key_long_release_handler, NULL) != 0) ||
            (key_register_event_handler(KEY_ID_FACTORY_RESET, KEY_EVENT_LONG, factory_key_long_handler, NULL) != 0) ||
            (key_register_event_handler(KEY_ID_FACTORY_RESET, KEY_EVENT_SHORT, factory_key_short_handler, NULL) != 0))
        {
            io_printf("u560 boot: factory key registration failed\r\n");
        }
#if ENABLE_U560_CONTROL_PLANE
#if defined(ENABLE_U560_CP_STATE_MONITOR) && (ENABLE_U560_CP_STATE_MONITOR == 1)
        if (u560_cp_state_monitor_start() != 0)
        {
            io_printf("u560 boot: cp state monitor start failed\r\n");
        }
#endif
        if (u560_cp_monitor_start() != 0)
        {
            io_printf("u560 boot: cp monitor start failed\r\n");
        }
#endif
    }

#if ENABLE_U560_CONTROL_PLANE
#if (ENABLE_U560_BATTERY_POWER == 1)
    if (ap_sleep_is_ready() == 0)
    {
        io_printf("u560 boot: runtime power manager skipped, SYS comm unavailable\r\n");
    }
    else if (runtime_power_start() != pdPASS)
    {
        io_printf("u560 boot: runtime power manager start failed\r\n");
    }
#endif

    u560_at_broker_init();
#if ENABLE_U560_UART_AT
    if (s_usb_early_init_ok != 0U && uart_at_init() != 0)
    {
        u560_log_printf(U560_LOG_AT, U560_LOG_ERROR, "USB AT worker init failed");
    }
#endif
#endif
    u560_netif_init();
    u560_netif_start();

#if defined(ENABLE_U560_ETHERNET) && (ENABLE_U560_ETHERNET == 1)
    eth_netif_add(s_eth_mac);
    eth_netif_start();
#endif

#if defined(ENABLE_U560_NETWORK_5GNET) && (ENABLE_U560_NETWORK_5GNET == 1)
    if (u560_5gnet_start() != 0)
    {
        u560_log_printf(U560_LOG_MODEM, U560_LOG_ERROR, "5gnet start failed");
    }
#endif

#if defined(ENABLE_U560_AMP) && (ENABLE_U560_AMP == 1)
    if (amp_ctrl_init() != 0)
    {
        io_printf("u560 boot: amp_ctrl init failed\r\n");
    }
    else if (ENABLE_U560_USB && u560_apdiag_bridge_init() != 0)
    {
        io_printf("u560 boot: apdiag bridge init failed\r\n");
    }
#endif

#if ENABLE_U560_CONTROL_PLANE
    if(bw_mdm_chan_init() != 0)
	{
		io_printf("bw mdm chan init failed\r\n");
	}
#if ENABLE_U560_MDM_CHAN_TAF_REFERENCE
    /* Optional reference binding, separate from transport bring-up. */
    if (bwCmiInit() != 0) io_printf("bw cmi reference init failed\r\n");
#endif
#endif /* ENABLE_U560_CONTROL_PLANE */


#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
    if ((s_usb_early_init_ok != 0U) && u560_usb_profile_uses_rndis())
    {
        if (u560_usb_rndis_netif_start(&g_br_lan_netif) != 0)
        {
            u560_log_printf(U560_LOG_USB, U560_LOG_ERROR, "RNDIS netif start failed");
        }
    }
#endif

    t4mod_product_user_entry();
    u560_ap_vtickwatch_enable();
    vTaskDelete(NULL);
}

int main(void)
{
    volatile chip_common_mem_share_ctl_t *chipMemShrCtrPtr = getChipCommonMemShrCtrl();

    u560_ap_vtickwatch_init();

    /* Use low level for all PS modules and disable PHY logs by default. */
    prvMarkApStarted();
    for (uint32_t i = 0u; i < CHIP_PS_LOG_FILTER_COUNT; i++)
    {
        chipMemShrCtrPtr->ps_level_gate[i] = CHIP_LOG_FILTER_LOW_LEVEL;
    }
    chipMemShrCtrPtr->phy_level_gate = CHIP_PHY_LOG_FILTER_DISABLE;

    bsp_uart_init();
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
    ap_diag_log_backend_start_boot_capture();
#endif
    bsp_uart_boot_puts("[boot] AP main\r\n");
    t4mod_product_board_init();

#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
    u560_crashdump_init(s_crashdump_regions,
                        (uint32_t)(sizeof(s_crashdump_regions) / sizeof(s_crashdump_regions[0])));
#endif

    rtos_printf_init();
    if (sys_monitor_start() != 0)
    {
        io_printf("u560 boot: sys monitor start failed\r\n");
    }
    io_printf("u560_p1_ca7_demo: start\r\n");
    io_printf("%s\r\n", ap_version_banner());
    bsp_gic_init();
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
    ap_diag_log_backend_set_usb_enabled(1U);
#endif

    int key_status = key_init();
    if (key_status != 0)
    {
        io_printf("u560 boot: key driver init failed\r\n");
    }

    if (pwr_common_shared_memory_valid(chipMemShrCtrPtr) &&
        (chipMemShrCtrPtr->poweron_type == PWR_CHARGER))
    {
#if U560_ENABLE_NETWORK_LED_SAMPLE
        t4mod_product_init_network_leds();
#endif
        if ((key_status == 0) &&
            (key_register_event_handler(KEY_ID_POWER, KEY_EVENT_LONG, prvPowerKeyNormalBoot, NULL) == 0))
        {
            bsp_uart_boot_puts("[boot] Power-off charge: hold POWER to restart in normal mode\r\n");
        }
        else
        {
            bsp_uart_boot_puts("[boot] Power-off charge: power key unavailable\r\n");
        }
        u560_ap_vtickwatch_enable();
        vTaskStartScheduler();
        for (;;)
        {
        }
    }

#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1) && (ENABLE_U560_BATTERY_POWER == 1)
    if (lowbatt_boot_gate_should_block() != 0)
    {
        lowbatt_boot_gate_block();
    }
#endif

    /* AP boots first: invalidate all previous CP capability/ready fields. */
    bw_mdm_chan_prepare_cp_boot();

    u560_start_cr8(0);
    u560_start_cr8(1);
    prvPrintClockStatus("boot");
#if ENABLE_U560_CLI
    cli_app_start();
#endif
    prvWaitForPsFlashRelease();
    /* Mount flash partitions before starting tasks. */
    bsp_uart_boot_puts("[boot] mounting data\r\n");
    nand_lfs_mount();
    u560_ap_crash_store_pending();
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
    bsp_uart_boot_puts("[boot] checking USB ownership\r\n");
    if (!prvShouldInitUsb())
    {
        bsp_uart_boot_puts("[boot] USB skipped: AP ownership unavailable\r\n");
    }
    else
    {
#if defined(U560_USB_FORCE_INIT_IGNORE_AP_USEUSB) && (U560_USB_FORCE_INIT_IGNORE_AP_USEUSB == 1)
        io_printf("u560 boot: force usb init, ignore ap_useusb handshake\r\n");
#else
        io_printf("u560 boot: usb init start\r\n");
#endif
        bsp_uart_boot_puts("[boot] starting USB\r\n");
        if (u560_usb_init() != 0)
        {
            bsp_uart_boot_puts("[boot] USB init failed\r\n");
            io_printf("u560 boot: usb init failed\r\n");
        }
        else
        {
            s_usb_early_init_ok = 1U;
            bsp_uart_boot_puts("[boot] USB initialized\r\n");
        }
    }
#endif

    if (xTaskCreate(prvBootContinueTask,
                    "boot_cont",
                    U560_BOOT_CONTINUE_TASK_STACK,
                    NULL,
                    U560_BOOT_CONTINUE_TASK_PRIO,
                    NULL) != pdPASS)
    {
        io_printf("u560 boot: continuation task start failed\r\n");
    }

    vTaskStartScheduler();

    for (;;)
    {
    }
}
