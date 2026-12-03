/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_vsleep_profile.c
Description : Sleep profiling and wake event tracking.
History:
***************************************************************************/

#include "u560_vsleep_profile.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "mem_share.h"

#include "u560_addr.h"
#include "vsleep_state.h"

#define U560_VSLEEP_PROFILE_INTERVAL_RTC32K  (32768u / 10u)
#define U560_VSLEEP_WINDOW_INTERVAL_RTC32K   32768u
#define U560_VSLEEP_PERCENT_X100_MAX          10000u
#define U560_CP_RRC_STATE_NR_IDLE             1u
#define U560_CP_RRC_STATE_LTE_IDLE            3u

/* AP-private control is grouped separately from the fixed shared ABI. */
typedef struct
{
    volatile vsleep_state_t *shared_state;
    volatile uint32_t lock;
    volatile uint32_t started;
    uint32_t window_elapsed_rtc32k;
    uint32_t window_light_sleep_rtc32k;
    uint32_t window_last_publish_rtc32k;
    uint32_t window_idle_task_runtime_counter;
    uint32_t light_sleep_runtime_counter;
    uint32_t window_light_sleep_runtime_counter;
    uint32_t idle_task_runtime_valid;
} u560_vsleep_profile_runtime_t;

static u560_vsleep_profile_runtime_t s_profile;
extern volatile uint32_t ulPortInterruptNesting;

static void prvDataBarrier(void)
{
    __asm volatile("dmb sy" : : : "memory");
}

static uint32_t prvRtcNow(void)
{
    return *(volatile uint32_t *)(uintptr_t)U560_AON_RTC_CUR_CNT_ADDR;
}

static int prvTryLock(void)
{
    if (s_profile.started == 0u)
    {
        return 0;
    }

    return (__atomic_exchange_n(&s_profile.lock, 1u, __ATOMIC_ACQUIRE) == 0u) ? 1 : 0;
}

static void prvUnlock(void)
{
    __atomic_store_n(&s_profile.lock, 0u, __ATOMIC_RELEASE);
}

static void prvApUpdateBegin(volatile vsleep_state_t *state)
{
    state->ap.seq++;
    prvDataBarrier();
}

static void prvApUpdateEnd(volatile vsleep_state_t *state)
{
    prvDataBarrier();
    state->ap.seq++;
}

static uint32_t prvPercentX100(uint32_t value, uint32_t total)
{
    uint64_t scaled;

    if (total == 0u)
    {
        return 0u;
    }
    if (value > total)
    {
        value = total;
    }
    scaled = ((uint64_t)value * U560_VSLEEP_PERCENT_X100_MAX) + ((uint64_t)total / 2u);
    return (uint32_t)(scaled / total);
}

static int prvReadIdleTaskRuntimeCounter(uint32_t *counter,
                                         uint32_t *counter_hz)
{
    uint32_t hz = 32768u;

    if ((counter == (uint32_t *)0) || (counter_hz == (uint32_t *)0) ||
        (hz == 0u) || (xTaskGetSchedulerState() != taskSCHEDULER_RUNNING))
    {
        return 0;
    }

    *counter = ulTaskGetIdleRunTimeCounterEx();
    *counter_hz = hz;
    return 1;
}

static uint32_t prvRuntimeTicksToRtc32k(uint32_t runtime_ticks,
                                         uint32_t runtime_hz)
{
    uint64_t scaled;

    if (runtime_hz == 0u)
    {
        return 0u;
    }

    scaled = ((uint64_t)runtime_ticks * U560_VSLEEP_WINDOW_INTERVAL_RTC32K) +
        ((uint64_t)runtime_hz / 2u);
    return (uint32_t)(scaled / runtime_hz);
}

static void prvCaptureIdleTaskRuntimeBaseline(void)
{
    uint32_t runtime_counter;
    uint32_t runtime_hz;

    if (s_profile.idle_task_runtime_valid != 0u)
    {
        return;
    }

    if (prvReadIdleTaskRuntimeCounter(&runtime_counter, &runtime_hz) == 0)
    {
        return;
    }

    (void)runtime_hz;
    s_profile.window_idle_task_runtime_counter = runtime_counter;
    s_profile.idle_task_runtime_valid = 1u;
}

static void prvPublishWindow(volatile vsleep_state_t *state, uint32_t now)
{
    volatile vsleep_ap_profile_window_t *window = &state->ap_window;
    uint32_t elapsed;
    uint32_t light_sleep;
    uint32_t idle_task = 0u;
    uint32_t idle_task_pct = 0u;
    uint32_t light_sleep_of_idle_pct = 0u;
    uint32_t idle_task_runtime_ticks = 0u;
    uint32_t light_sleep_runtime_ticks;
    uint32_t idle_task_runtime_counter;
    uint32_t idle_task_runtime_hz;
    uint32_t window_flags = VSLEEP_AP_PROFILE_VALID;

    /* Defer task-only runtime sampling until task context. */
    if( ulPortInterruptNesting != 0u )
    {
        return;
    }

    if ((now - s_profile.window_last_publish_rtc32k) < U560_VSLEEP_WINDOW_INTERVAL_RTC32K)
    {
        return;
    }

    elapsed = state->ap.ap_profile_elapsed_rtc32k - s_profile.window_elapsed_rtc32k;
    light_sleep = state->ap.ap_light_sleep_rtc32k - s_profile.window_light_sleep_rtc32k;
    if (light_sleep > elapsed)
    {
        light_sleep = elapsed;
    }
    light_sleep_runtime_ticks = s_profile.light_sleep_runtime_counter -
        s_profile.window_light_sleep_runtime_counter;

    if (prvReadIdleTaskRuntimeCounter(&idle_task_runtime_counter,
                                      &idle_task_runtime_hz) != 0)
    {
        if (s_profile.idle_task_runtime_valid != 0u)
        {
            idle_task_runtime_ticks = idle_task_runtime_counter -
                s_profile.window_idle_task_runtime_counter;
            idle_task = prvRuntimeTicksToRtc32k(idle_task_runtime_ticks,
                                                 idle_task_runtime_hz);
            if (idle_task > elapsed)
            {
                idle_task = elapsed;
            }
            if (light_sleep_runtime_ticks > idle_task_runtime_ticks)
            {
                /* Both counters are measured by the FreeRTOS runtime clock.
                 * Light Sleep is an Idle Task subset, so retain this invariant
                 * even if a counter snapshot is interrupted. */
                light_sleep_runtime_ticks = idle_task_runtime_ticks;
            }
            idle_task_pct = prvPercentX100(idle_task, elapsed);
            light_sleep_of_idle_pct = prvPercentX100(light_sleep_runtime_ticks,
                                                      idle_task_runtime_ticks);
            window_flags |= VSLEEP_AP_PROFILE_IDLE_TASK_VALID;
        }
        s_profile.window_idle_task_runtime_counter = idle_task_runtime_counter;
        s_profile.idle_task_runtime_valid = 1u;
    }

    window->seq++;
    prvDataBarrier();
    window->flags = window_flags;
    window->elapsed_rtc32k = elapsed;
    window->light_sleep_rtc32k = light_sleep;
    window->light_sleep_pct_x100 = prvPercentX100(light_sleep, elapsed);
    window->last_update_rtc32k = now;
    window->publish_count++;
    window->idle_task_rtc32k = idle_task;
    window->idle_task_pct_x100 = idle_task_pct;
    window->light_sleep_of_idle_pct_x100 = light_sleep_of_idle_pct;
    window->idle_task_runtime_ticks = idle_task_runtime_ticks;
    window->light_sleep_runtime_ticks = light_sleep_runtime_ticks;
    prvDataBarrier();
    window->seq++;

    s_profile.window_elapsed_rtc32k = state->ap.ap_profile_elapsed_rtc32k;
    s_profile.window_light_sleep_rtc32k = state->ap.ap_light_sleep_rtc32k;
    s_profile.window_last_publish_rtc32k = now;
    s_profile.window_light_sleep_runtime_counter =
        s_profile.light_sleep_runtime_counter;
}

static int prvRrcIsIdle(uint32_t rrc_state)
{
    return (rrc_state == U560_CP_RRC_STATE_NR_IDLE) ||
           (rrc_state == U560_CP_RRC_STATE_LTE_IDLE);
}

static uint32_t prvCurrentRrcState(void)
{
    volatile const chip_common_mem_share_ctl_t *share =
        (volatile const chip_common_mem_share_ctl_t *)getChipCommonMemShrCtrl();

    if (share == (volatile const chip_common_mem_share_ctl_t *)0)
    {
        return 0u;
    }

    return (uint32_t)share->extent_vec[CHIP_EXTENT_CP_RRC_STATE_INDEX];
}

static void prvAdvanceResidency(volatile vsleep_state_t *state,
                                uint32_t now,
                                int force)
{
    uint32_t last = state->ap.ap_profile_last_rtc32k;
    uint32_t delta = now - last;
    uint32_t flags;

    if ((force == 0) && (delta < U560_VSLEEP_PROFILE_INTERVAL_RTC32K))
    {
        return;
    }

    state->ap.ap_profile_elapsed_rtc32k += delta;
    flags = state->ap.ap_profile_flags & VSLEEP_AP_PROFILE_LIGHT_SLEEP;
    flags |= VSLEEP_AP_PROFILE_VALID;
    state->ap.ap_profile_flags = flags;
    state->ap.ap_profile_last_rtc32k = now;
    prvPublishWindow(state, now);
}

void u560_vsleep_profile_init(void)
{
    volatile vsleep_state_t *state = vsleep_state_get();
    uint32_t now = prvRtcNow();
    uint32_t epoch;
    uint32_t writer_mask = VSLEEP_WRITER_AP;

    s_profile.shared_state = state;
    s_profile.started = 0u;
    s_profile.lock = 0u;
    s_profile.window_elapsed_rtc32k = 0u;
    s_profile.window_light_sleep_rtc32k = 0u;
    s_profile.window_last_publish_rtc32k = now;
    s_profile.window_idle_task_runtime_counter = 0u;
    s_profile.light_sleep_runtime_counter = 0u;
    s_profile.window_light_sleep_runtime_counter = 0u;
    s_profile.idle_task_runtime_valid = 0u;

    if (vsleep_state_header_is_valid(state))
    {
        epoch = state->header.boot_epoch + 1u;
        writer_mask |= state->header.writer_mask;
        state->header.magic = 0u;
        prvDataBarrier();
        memset((void *)(uintptr_t)&state->ap, 0, sizeof(state->ap));
        memset((void *)(uintptr_t)&state->ap_window, 0, sizeof(state->ap_window));
    }
    else
    {
        epoch = 1u;
        state->header.magic = 0u;
        prvDataBarrier();
        /* CP/PHY can publish before AP starts.  Their region has separate
         * ownership, so an AP-side cold/header recovery must not erase it. */
        memset((void *)(uintptr_t)&state->header, 0, sizeof(state->header));
        memset((void *)(uintptr_t)&state->ap, 0, sizeof(state->ap));
        memset((void *)(uintptr_t)&state->ap_window, 0, sizeof(state->ap_window));
    }

    state->ap.ap_profile_flags = VSLEEP_AP_PROFILE_VALID;
    state->ap.ap_profile_last_rtc32k = now;
    state->ap_window.flags = VSLEEP_AP_PROFILE_VALID;
    state->ap_window.last_update_rtc32k = now;
    state->header.version = VSLEEP_STATE_VERSION;
    state->header.total_bytes = VSLEEP_STATE_SIZE;
    state->header.flags = 0u;
    state->header.boot_epoch = epoch;
    state->header.writer_mask = writer_mask;
    state->header.init_rtc32k = now;
    state->header.reserved = 0u;
    prvDataBarrier();
    state->header.magic = VSLEEP_STATE_MAGIC;
    prvDataBarrier();
    s_profile.started = 1u;
}

void u560_vsleep_profile_idle_tick(void)
{
    volatile vsleep_state_t *state = s_profile.shared_state;
    uint32_t now;

    if (s_profile.started == 0u)
    {
        return;
    }

    now = prvRtcNow();
    prvCaptureIdleTaskRuntimeBaseline();
    if ((now - state->ap.ap_profile_last_rtc32k) < U560_VSLEEP_PROFILE_INTERVAL_RTC32K)
    {
        return;
    }
    if (prvTryLock() == 0)
    {
        return;
    }

    prvApUpdateBegin(state);
    prvAdvanceResidency(state, now, 0);
    prvApUpdateEnd(state);
    prvUnlock();
}

void u560_vsleep_profile_note_ap2cp_doorbell(uint32_t mask, uint32_t source)
{
    volatile vsleep_state_t *state = s_profile.shared_state;
    uint32_t now;
    uint32_t rrc_state;

    if ((mask == 0u) || (prvTryLock() == 0))
    {
        return;
    }

    now = prvRtcNow();
    rrc_state = prvCurrentRrcState();
    prvApUpdateBegin(state);
    prvAdvanceResidency(state, now, 0);
    state->ap.ap2cm3_wake_int_total++;
    if (prvRrcIsIdle(rrc_state))
    {
        state->ap.ap2cm3_wake_int_when_rrc_idle++;
    }
    state->ap.ap2cm3_last_int_mask = mask;
    state->ap.ap2cm3_last_source = source;
    state->ap.ap2cm3_last_rtc32k = now;
    prvApUpdateEnd(state);
    prvUnlock();
}

void u560_vsleep_profile_note_ap2cm3_wakebit(void)
{
    volatile vsleep_state_t *state = s_profile.shared_state;

    if (prvTryLock() == 0)
    {
        return;
    }

    prvApUpdateBegin(state);
    prvAdvanceResidency(state, prvRtcNow(), 0);
    state->ap.ap2cm3_wakebit_total++;
    prvApUpdateEnd(state);
    prvUnlock();
}

void u560_vsleep_profile_note_ap2cp_message(uint32_t message_id,
                                             uint32_t bytes,
                                             uint32_t rrc_state)
{
    volatile vsleep_state_t *state = s_profile.shared_state;
    uint32_t now;

    if (prvTryLock() == 0)
    {
        return;
    }

    now = prvRtcNow();
    prvApUpdateBegin(state);
    prvAdvanceResidency(state, now, 0);
    state->ap.ap2cp_msg_total++;
    if (prvRrcIsIdle(rrc_state))
    {
        state->ap.ap2cp_msg_when_rrc_idle++;
        state->ap.ap2cp_msg_bytes_when_rrc_idle += bytes;
    }
    state->ap.ap2cp_msg_last_id = message_id;
    state->ap.ap2cp_msg_last_rtc32k = now;
    prvApUpdateEnd(state);
    prvUnlock();
}

void u560_vsleep_profile_light_sleep_enter(uint32_t begin_rtc32k)
{
    volatile vsleep_state_t *state = s_profile.shared_state;

    if (prvTryLock() == 0)
    {
        return;
    }

    prvApUpdateBegin(state);
    prvAdvanceResidency(state, begin_rtc32k, 1);
    state->ap.ap_profile_flags |= VSLEEP_AP_PROFILE_VALID | VSLEEP_AP_PROFILE_LIGHT_SLEEP;
    prvApUpdateEnd(state);
    prvUnlock();
}

void u560_vsleep_profile_light_sleep_exit(uint32_t begin_rtc32k,
                                           uint32_t end_rtc32k,
                                           uint32_t runtime_ticks)
{
    volatile vsleep_state_t *state = s_profile.shared_state;
    uint32_t delta;

    if (prvTryLock() == 0)
    {
        return;
    }

    delta = end_rtc32k - begin_rtc32k;
    prvApUpdateBegin(state);
    state->ap.ap_profile_elapsed_rtc32k += delta;
    state->ap.ap_light_sleep_rtc32k += delta;
    s_profile.light_sleep_runtime_counter += runtime_ticks;
    state->ap.ap_profile_flags &= ~VSLEEP_AP_PROFILE_LIGHT_SLEEP;
    state->ap.ap_profile_flags |= VSLEEP_AP_PROFILE_VALID;
    state->ap.ap_profile_last_rtc32k = end_rtc32k;
    prvPublishWindow(state, end_rtc32k);
    prvApUpdateEnd(state);
    prvUnlock();
}
