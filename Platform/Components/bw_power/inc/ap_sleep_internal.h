/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ap_sleep_internal.h
Description : Internal interfaces for AP sleep management.
History:
***************************************************************************/

#ifndef AP_SLEEP_INTERNAL_H
#define AP_SLEEP_INTERNAL_H

#include <stdint.h>

#include "ap_sleep_common.h"

#define AP_CNTFRQ_FALLBACK_HZ           26000000u

#define AP_RET_RESERVED_LOOP_TARGET     9u
#define AP_RET_RESERVED_LOOPS_REMAINING 10u
#define AP_RET_RESERVED_FPU_CONTEXT     11u

typedef struct
{
    uint32_t period_ms;
    uint32_t armed;
    uint32_t next_cntpct;
    uint32_t loop_target;
    uint32_t loops_remaining;
} ap_sleep_runtime_t;

extern ap_sleep_runtime_t g_ap_sleep_runtime;

uint32_t ap_sleep_ms_to_ticks_floor(uint32_t timeout_ms);
void ap_sleep_cpu_critical_enter(void);
void ap_sleep_cpu_critical_exit(void);
void ap_sleep_runtime_reset(void);
uint32_t ap_sleep_runtime_is_periodic(void);
void ap_sleep_sentinel_update_retention(uint32_t control, uint32_t state, uint32_t hits);
void ap_sleep_stepind_set(uint32_t stepind);
void ap_sleep_sentinel_poll(uint32_t state_tag);
uint32_t ap_sleep_capture_flags(void);
void ap_sleep_restore_runtime_flags(uint32_t flags);
int ap_sleep_request_cm3_sleep(uint32_t exp_rtc_time, uint32_t seq, uint32_t period_ms);

#endif /* AP_SLEEP_INTERNAL_H */
