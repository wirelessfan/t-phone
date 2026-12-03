/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : sys_monitor.c
Description : Processor heartbeat monitoring and recovery.
History:
***************************************************************************/

#include "sys_monitor.h"

#include <stddef.h>
#include <string.h>

#include "basic_io.h"
#include "mem_share.h"
#include "u560_aon_cu.h"
#include "u560_addr.h"

#define SYS_MONITOR_AON_SCRATCH_VERSION AON_SCRATCH_VERSION
#undef AON_BASE_ADDR
#include "soc_reset.h"

#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
#include "ap_sleep_ctrl.h"
#endif

#ifndef SYS_MONITOR_POLL_INTERVAL_MS
#define SYS_MONITOR_POLL_INTERVAL_MS 5000u
#endif

#define SYS_MONITOR_RTC_HZ 32768u
#define SYS_MONITOR_POLL_INTERVAL_RTC \
    ((SYS_MONITOR_POLL_INTERVAL_MS * SYS_MONITOR_RTC_HZ + 999u) / 1000u)

#define SYS_MONITOR_TIMEOUT_PS  (1u << 0)
#define SYS_MONITOR_TIMEOUT_PHY (1u << 1)
#define SYS_MONITOR_TIMEOUT_M3  (1u << 2)

typedef struct
{
    volatile uint32_t started;
    volatile uint32_t enabled;
    volatile uint32_t rebooting;
    volatile uint32_t poll_armed;
    volatile uint32_t last_poll_rtc;
    volatile sys_monitor_core_status_t core[SYS_MONITOR_CORE_COUNT];
    volatile uint32_t timeout_mask;
    volatile uint32_t reboot_count;
    volatile uint32_t recovery_mask;
    volatile uint32_t reset_request_count;
    volatile int32_t last_reset_request_result;
} sys_monitor_state_t;

static sys_monitor_state_t s_sys_monitor;

static uint32_t prvRtcNow(void)
{
    return io_in32(U560_AON_RTC_CUR_CNT_ADDR);
}

static volatile vTickWatch *prvWatchSlot(uint32_t slot)
{
    volatile vTickWatchShare *watch_share = chip_get_vtickwatch_share();

    switch (slot)
    {
        case SYS_MONITOR_CORE_PS:
            return &watch_share->ps;
        case SYS_MONITOR_CORE_PHY:
            return &watch_share->phy;
        case SYS_MONITOR_CORE_AP:
            return &watch_share->ap;
        case SYS_MONITOR_CORE_M3:
            return &watch_share->m3;
        default:
            return (volatile vTickWatch *)0;
    }
}

static uint32_t prvRefreshWatch(uint32_t slot)
{
    volatile vTickWatch *watch = prvWatchSlot(slot);
    volatile sys_monitor_core_status_t *status = &s_sys_monitor.core[slot];
    uint32_t magic;
    uint32_t interval;
    uint32_t last;
    uint32_t elapsed;

    if (watch == (volatile vTickWatch *)0)
    {
        return 0u;
    }

    magic = watch->watchDogMagicId;
    status->magic_valid = (magic == VTICKWATCH_MAGIC_ID) ? 1u : 0u;
    status->stale = 0u;
    status->elapsed_rtc = 0u;
    status->interval_rtc = 0u;

    if (status->magic_valid == 0u)
    {
        return 0u;
    }

    interval = watch->acceptInterval;
    if (interval == 0u)
    {
        return 0u;
    }

    last = watch->lastRtcCnt;
    elapsed = prvRtcNow() - last;
    status->elapsed_rtc = elapsed;
    status->interval_rtc = interval;
    if (elapsed > interval)
    {
        status->stale = 1u;
        return 1u;
    }

    return 0u;
}

static void prvCheckWatchdogs(uint32_t now)
{
    uint32_t slot;
    uint32_t timeout_mask = 0u;
    uint32_t recovery_mask = s_sys_monitor.recovery_mask;
    uint32_t reboot_mask = 0u;

    /* Keep all four shared watch slots observable. The local AP slot is only
     * diagnostic because this monitor runs on AP; CM3, PS and PHY may each
     * request a full SoC restart when selected by the persisted web policy. */
    for (slot = 0u; slot < SYS_MONITOR_CORE_COUNT; slot++)
    {
        uint32_t expired = prvRefreshWatch(slot);

        if ((slot == SYS_MONITOR_CORE_PS) && (expired != 0u))
        {
            timeout_mask |= SYS_MONITOR_TIMEOUT_PS;
        }
        else if ((slot == SYS_MONITOR_CORE_PHY) && (expired != 0u))
        {
            timeout_mask |= SYS_MONITOR_TIMEOUT_PHY;
        }
        else if ((slot == SYS_MONITOR_CORE_M3) && (expired != 0u))
        {
            timeout_mask |= SYS_MONITOR_TIMEOUT_M3;
        }
    }

    s_sys_monitor.timeout_mask = timeout_mask;

    /* Keep the existing CP ABI guard: modem recovery does not arm until PS
     * and PHY have both published the watchdog layout expected by this AP. */
    if (((recovery_mask & SYS_MONITOR_RECOVERY_MODEM) != 0u) &&
        (s_sys_monitor.core[SYS_MONITOR_CORE_PS].magic_valid != 0u) &&
        (s_sys_monitor.core[SYS_MONITOR_CORE_PHY].magic_valid != 0u))
    {
        reboot_mask |= timeout_mask & (SYS_MONITOR_TIMEOUT_PS | SYS_MONITOR_TIMEOUT_PHY);
    }
    if (((recovery_mask & SYS_MONITOR_RECOVERY_AP) != 0u) &&
        (s_sys_monitor.core[SYS_MONITOR_CORE_M3].magic_valid != 0u))
    {
        reboot_mask |= timeout_mask & SYS_MONITOR_TIMEOUT_M3;
    }

    /* The selected domain has advertised the current watchdog ABI. Do not
     * require unrelated cores to be online before recovering that domain. */
    if ((reboot_mask == 0u) ||
        (s_sys_monitor.rebooting != 0u))
    {
        return;
    }

    s_sys_monitor.rebooting = 1u;
    s_sys_monitor.reboot_count++;
    /* Idle-hook code must not block on logging before entering reset. */
    if (sys_monitor_silent_reboot() != 0)
    {
        /* A failed local send cannot reset a stalled CM3. Re-arm the monitor
         * so a transient transport error is retried on the next poll. */
        s_sys_monitor.rebooting = 0u;
    }
}

static void prvPrepareReset(void)
{
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
    ap_sleep_reset_state();
#endif
    io_out32(SYS_MONITOR_AON_SCRATCH_VERSION, 0u);
    io_out32(SYS_MONITOR_AON_SCRATCH_VERSION + 0x4u, 0u);
}

int sys_monitor_start(void)
{
    if (s_sys_monitor.started != 0u)
    {
        return 0;
    }

    s_sys_monitor.started = 1u;
    return 0;
}

int sys_monitor_enable(void)
{
    if (s_sys_monitor.started == 0u)
    {
        return -1;
    }

    s_sys_monitor.rebooting = 0u;
    s_sys_monitor.poll_armed = 0u;
    s_sys_monitor.enabled = 1u;
    return 0;
}

void sys_monitor_disable(void)
{
    s_sys_monitor.enabled = 0u;
    s_sys_monitor.poll_armed = 0u;
}

int sys_monitor_is_enabled(void)
{
    return (s_sys_monitor.enabled != 0u) ? 1 : 0;
}

void sys_monitor_set_recovery_policy(uint32_t recovery_mask)
{
    s_sys_monitor.recovery_mask = recovery_mask &
                                  (SYS_MONITOR_RECOVERY_AP | SYS_MONITOR_RECOVERY_MODEM);
}

uint32_t sys_monitor_get_recovery_policy(void)
{
    return s_sys_monitor.recovery_mask;
}

int sys_monitor_ap_crash_recovery_enabled(void)
{
    return ((s_sys_monitor.enabled != 0u) &&
            ((s_sys_monitor.recovery_mask & SYS_MONITOR_RECOVERY_AP) != 0u)) ? 1 : 0;
}

int sys_monitor_modem_crash_recovery_enabled(void)
{
    return ((s_sys_monitor.enabled != 0u) &&
            ((s_sys_monitor.recovery_mask & SYS_MONITOR_RECOVERY_MODEM) != 0u)) ? 1 : 0;
}

void sys_monitor_idle_hook(void)
{
    uint32_t now;

    if ((s_sys_monitor.started == 0u) || (s_sys_monitor.enabled == 0u))
    {
        return;
    }

    now = prvRtcNow();
    if ((s_sys_monitor.poll_armed != 0u) &&
        ((now - s_sys_monitor.last_poll_rtc) < SYS_MONITOR_POLL_INTERVAL_RTC))
    {
        return;
    }

    s_sys_monitor.last_poll_rtc = now;
    s_sys_monitor.poll_armed = 1u;
    prvCheckWatchdogs(now);
}

void sys_monitor_get_status(sys_monitor_status_t *status)
{
    if (status == NULL)
    {
        return;
    }

    memset(status, 0, sizeof(*status));
    status->started = s_sys_monitor.started;
    status->enabled = s_sys_monitor.enabled;
    for (uint32_t slot = 0u; slot < SYS_MONITOR_CORE_COUNT; slot++)
    {
        status->core[slot].magic_valid = s_sys_monitor.core[slot].magic_valid;
        status->core[slot].stale = s_sys_monitor.core[slot].stale;
        status->core[slot].elapsed_rtc = s_sys_monitor.core[slot].elapsed_rtc;
        status->core[slot].interval_rtc = s_sys_monitor.core[slot].interval_rtc;
    }
    status->timeout_mask = s_sys_monitor.timeout_mask;
    status->reboot_count = s_sys_monitor.reboot_count;
    status->reset_request_count = s_sys_monitor.reset_request_count;
    status->last_reset_request_result = s_sys_monitor.last_reset_request_result;
}

static int prvRequestReset(reset_type mode)
{
    int ret;

    /* Crash handlers arrive here with interrupts disabled. Do not wait for an
     * AT/cellular task before attempting reset; that task cannot run then. */
    prvPrepareReset();
    ret = reset_mode_request(mode);
    s_sys_monitor.reset_request_count++;
    s_sys_monitor.last_reset_request_result = ret;
    return ret;
}

int sys_monitor_silent_reboot(void)
{
    io_printf("Silent_reboot requested by %p\r\n", __builtin_return_address(0));
    return prvRequestReset(RESET_TO_NORMAL);
}

int sys_monitor_reset_to_download(void)
{
    return prvRequestReset(RESET_TO_DL);
}
