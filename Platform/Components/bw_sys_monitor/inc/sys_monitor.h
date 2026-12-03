/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : sys_monitor.h
Description : Processor heartbeat monitoring and recovery.
History:
***************************************************************************/

#ifndef SYS_MONITOR_H
#define SYS_MONITOR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    SYS_MONITOR_CORE_PS = 0,
    SYS_MONITOR_CORE_PHY,
    SYS_MONITOR_CORE_AP,
    SYS_MONITOR_CORE_M3,
    SYS_MONITOR_CORE_COUNT
} sys_monitor_core_t;

typedef struct
{
    uint32_t magic_valid;
    uint32_t stale;
    uint32_t elapsed_rtc;
    uint32_t interval_rtc;
} sys_monitor_core_status_t;

typedef struct
{
    uint32_t started;
    uint32_t enabled;
    sys_monitor_core_status_t core[SYS_MONITOR_CORE_COUNT];
    uint32_t timeout_mask;
    uint32_t reboot_count;
    uint32_t reset_request_count;
    int32_t last_reset_request_result;
} sys_monitor_status_t;

#define SYS_MONITOR_RECOVERY_AP     (1u << 0)
#define SYS_MONITOR_RECOVERY_MODEM  (1u << 1)

/* Initialize the idle-hook monitor. Monitoring remains disabled until enabled. */
int sys_monitor_start(void);
int sys_monitor_enable(void);
void sys_monitor_disable(void);
int sys_monitor_is_enabled(void);
/* Select the cores that may trigger a full SoC reset while monitoring is
 * enabled. AP recovery covers the CM3 watch slot and AP crash handler;
 * modem recovery covers the PS and PHY watch slots. */
void sys_monitor_set_recovery_policy(uint32_t recovery_mask);
uint32_t sys_monitor_get_recovery_policy(void);
int sys_monitor_ap_crash_recovery_enabled(void);
int sys_monitor_modem_crash_recovery_enabled(void);
void sys_monitor_idle_hook(void);
void sys_monitor_get_status(sys_monitor_status_t *status);

/* These functions return the local reset-request result. A zero result only
 * confirms that the request was handed to the selected reset transport. */
int sys_monitor_silent_reboot(void);
int sys_monitor_reset_to_download(void);

#ifdef __cplusplus
}
#endif

#endif /* SYS_MONITOR_H */
