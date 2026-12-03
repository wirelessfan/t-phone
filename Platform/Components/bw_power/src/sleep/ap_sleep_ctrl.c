/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ap_sleep_ctrl.c
Description : AP sleep state management.
History:
***************************************************************************/

#include "ap_sleep_internal.h"

#include <stdarg.h>
#include <stdio.h>

#include "FreeRTOS.h"
#include "task.h"
#include "ap2syscore_comm.h"
#include "ap_sleep_ctrl.h"
#include "mem_share.h"
#include "basic_io.h"
#include "bsp_cache.h"
#include "bsp_gic.h"
#include "bsp_mmu.h"
#include "bsp_uart.h"
#include "core_ca.h"
#include "ap_deepsleep.h"
#include "ap_light_sleep.h"
#include "u560_arch_counter_calibration.h"

ap_sleep_runtime_t g_ap_sleep_runtime;

#if defined(ENABLE_U560_SLEEP) && (ENABLE_U560_SLEEP == 0)
static uint32_t g_ap_sleep_ctrl_flags = 0u;
#else
static uint32_t g_ap_sleep_ctrl_flags = AP_SLEEP_CTRL_FLAG_DEFAULT;
#endif

static u560_arch_counter_calibration_t g_ap_arch_counter_calibration;
/* Aligned 32-bit publication from idle to the tick ISR. Re-arming or rejecting
 * a window must never revoke a previously measured frequency. */
static volatile uint32_t s_ap_arch_calibrated_hz;

#ifndef U560_ARCH_COUNTER_CONTINUOUS_IN_LIGHT_SLEEP
#define U560_ARCH_COUNTER_CONTINUOUS_IN_LIGHT_SLEEP 0
#endif

/* The boot-time window only sees the first seconds of oscillator behaviour,
 * so re-arm a fresh one-second calibration window periodically and keep the
 * effective frequency tracking the always-on RTC.  0 disables re-arming;
 * runtime-tunable via ap_arch_counter_calibration_set_interval_ms(). */
#define AP_ARCH_COUNTER_RECAL_INTERVAL_MS_DEFAULT (30u * 60u * 1000u)
static uint32_t s_ap_arch_recal_interval_ms = AP_ARCH_COUNTER_RECAL_INTERVAL_MS_DEFAULT;
static uint32_t s_ap_arch_recal_due_rtc;
static uint32_t s_ap_arch_recal_armed;

extern void SystemInit(void);
extern void vConfigureTickInterrupt(void);
extern volatile uint32_t ulPortInterruptNesting;
extern volatile uint32_t ulPortTaskHasFPUContext;

_Static_assert(sizeof(ap_retention_ctx_t) <= U560_CA7_RET_CTX_SIZE,
               "ap_retention_ctx_t exceeds retained slot");

static size_t prvAppendf(char *buf, size_t len, size_t used, const char *fmt, ...)
{
    va_list ap;
    int n;

    if ((buf == NULL) || (len == 0u) || (used >= len)) {
        return used;
    }

    va_start(ap, fmt);
    n = vsnprintf(buf + used, len - used, fmt, ap);
    va_end(ap);

    if (n < 0) {
        return used;
    }
    if ((size_t)n >= (len - used)) {
        return len - 1u;
    }

    return used + (size_t)n;
}

static void prvZeroWords(volatile uint32_t *dst, size_t word_count)
{
    size_t i;

    for (i = 0u; i < word_count; i++) {
        dst[i] = 0u;
    }
}

uint32_t ap_sleep_ms_to_ticks_floor(uint32_t timeout_ms)
{
    TickType_t ticks = pdMS_TO_TICKS(timeout_ms);

    if ((timeout_ms != 0u) && (ticks == 0u)) {
        ticks = 1u;
    }

    return (uint32_t)ticks;
}

void ap_sleep_cpu_critical_enter(void)
{
    __asm volatile("CPSID i" ::: "memory");
    __asm volatile("DSB");
    __asm volatile("ISB");
}

void ap_sleep_cpu_critical_exit(void)
{
    __asm volatile("CPSIE i" ::: "memory");
    __asm volatile("DSB");
    __asm volatile("ISB");
}

void ap_sleep_runtime_reset(void)
{
    g_ap_sleep_runtime.period_ms = 0u;
    g_ap_sleep_runtime.armed = 0u;
    g_ap_sleep_runtime.next_cntpct = 0u;
    g_ap_sleep_runtime.loop_target = 0u;
    g_ap_sleep_runtime.loops_remaining = 0u;
}

uint32_t ap_sleep_runtime_is_periodic(void)
{
    return ((g_ap_sleep_runtime.period_ms != 0u) && (g_ap_sleep_runtime.loop_target != 1u)) ? 1u : 0u;
}

void ap_sleep_sentinel_update_retention(uint32_t control, uint32_t state, uint32_t hits)
{
    volatile ap_retention_ctx_t *ctx = ap_retention_ctx();

    ctx->reserved[12] = *(volatile const uint32_t *)(uintptr_t)AP_RET_STEPIND_ADDR;
    ctx->reserved[13] = control;
    ctx->reserved[14] = state;
    *(volatile uint32_t *)(uintptr_t)AP_RET_SENTINEL_CTRL_ADDR = control;
    *(volatile uint32_t *)(uintptr_t)AP_RET_SENTINEL_STATE_ADDR = state;
    *(volatile uint32_t *)(uintptr_t)AP_RET_SENTINEL_HITS_ADDR = hits;
}

void ap_sleep_stepind_set(uint32_t stepind)
{
    *(volatile uint32_t *)(uintptr_t)AP_RET_STEPIND_ADDR = stepind;
    ap_sleep_sentinel_update_retention(*(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_CTRL_ADDR,
                                    *(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_STATE_ADDR,
                                    *(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_HITS_ADDR);
}

void ap_sleep_sentinel_poll(uint32_t state_tag)
{
    uint32_t hits = *(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_HITS_ADDR + 1u;
    uint32_t control = *(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_CTRL_ADDR;

    ap_sleep_sentinel_update_retention(control, state_tag, hits);

    while ((*(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_CTRL_ADDR == state_tag) ||
           (*(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_CTRL_ADDR == 0xFFFFFFFFu)) {
        __DSB();
        __ISB();
        __asm volatile("nop");
    }
}

uint32_t ap_sleep_capture_flags(void)
{
    uint32_t flags = 0u;
    uint32_t sctlr = __get_SCTLR();

    if ((sctlr & SCTLR_M_Msk) != 0u) {
        flags |= AP_CPU_FLAG_MMU;
    }
    if ((sctlr & SCTLR_I_Msk) != 0u) {
        flags |= AP_CPU_FLAG_ICACHE;
    }
    if ((sctlr & SCTLR_C_Msk) != 0u) {
        flags |= AP_CPU_FLAG_DCACHE;
    }
    if ((sctlr & SCTLR_Z_Msk) != 0u) {
        flags |= AP_CPU_FLAG_BP;
    }

    return flags;
}

void ap_sleep_restore_runtime_flags(uint32_t flags)
{
    if ((flags & AP_CPU_FLAG_DCACHE) == 0u) {
        bsp_dcache_disable();
    }
    if ((flags & AP_CPU_FLAG_ICACHE) == 0u) {
        bsp_icache_disable();
    }
    if ((flags & AP_CPU_FLAG_BP) == 0u) {
        bsp_branch_predictor_disable();
    }
    if ((flags & AP_CPU_FLAG_MMU) == 0u) {
        bsp_mmu_disable();
    }

    __DSB();
    __ISB();
}

static void prvRecordVserialDiag(int rc)
{
    volatile ap_retention_ctx_t *ctx = ap_retention_ctx();
    ap2syscore_comm_diag_t diag;

    ap2syscore_comm_get_diag(&diag);
    ctx->reserved[3] = (uint32_t)rc;
    ctx->reserved[4] = diag.ctrl_magic;
    ctx->reserved[5] = diag.tx_write;
    ctx->reserved[6] = diag.tx_read;
    ctx->reserved[7] = diag.rx_write;
    ctx->reserved[8] = diag.rx_read;
}

/* Send the one-way sleep request; CM3 does not return a sleep ACK. */
int ap_sleep_request_cm3_sleep(uint32_t exp_rtc_time, uint32_t seq, uint32_t period_ms)
{
    int rc = ap2syscore_comm_write_msg_3u32(BW_M3A7_MSG_SLEEP_CTRL,
                                            exp_rtc_time,
                                            seq,
                                            period_ms);

    prvRecordVserialDiag(rc);
    return rc;
}

static void prvResetRetentionContext(volatile ap_retention_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }

    prvZeroWords((volatile uint32_t *)ctx, sizeof(*ctx) / sizeof(uint32_t));
    ctx->last_status = AP_SLEEP_STATUS_IDLE;
}

volatile ap_retention_ctx_t *ap_retention_ctx(void)
{
    return (volatile ap_retention_ctx_t *)(uintptr_t)AP_RET_CTX_ADDR;
}

/* Arm the same state as "cpdslp en": publish the CP deep-sleep key and
 * enable the AP->CM3 PS wake-ahead.  The shared-memory window itself is
 * validated first. */
static int prv_cp_deepsleep_default_enable(void)
{
    volatile chip_common_mem_share_ctl_t *share = getChipCommonMemShrCtrl();

    if ((share == NULL) ||
        (((uint32_t)share->magic_version & 0xffffff00u) != 0x5a5b5c00u)) {
        return -1;
    }

    share->ap_deepsleep_en_key = CHIP_AP_DEEPSLEEP_EN_KEY;
    ap2syscore_comm_set_wake_ps_enabled(1);
    return 0;
}

int ap_sleep_init(void)
{
    int rc;

    ap_sleep_reset_state();
    /* Program the static LPC/clock-gate prerequisites before tickless idle
     * can select the light-sleep path. */
    ap_light_sleep_init();
    /* Sample after any boot-time clock programming. Idle closes the window
     * after one RTC second; unverified light sleep cancels an open window.
     * Deep-sleep resume is outside the current calibration scope. */
    ap_arch_counter_calibration_start();
    rc = ap2syscore_comm_init();
    if (rc != 0)
    {
        return rc;
    }

    rc = prv_cp_deepsleep_default_enable();
    if (rc != 0)
    {
        io_printf("ap_sleep: cpdslp default enable failed rc=%d\r\n", rc);
    }

    return 0;
}

int ap_sleep_is_ready(void)
{
    return ap2syscore_comm_is_ready();
}

void ap_sleep_ctrl_set_flags(uint32_t flags)
{
    g_ap_sleep_ctrl_flags = flags &
        (AP_SLEEP_CTRL_FLAG_TICKLESS | AP_SLEEP_CTRL_FLAG_LIGHT_SLEEP | AP_SLEEP_CTRL_FLAG_DEEP_SLEEP);
}

uint32_t ap_sleep_ctrl_get_flags(void)
{
    return g_ap_sleep_ctrl_flags;
}

int ap_sleep_tickless_idle_enabled(void)
{
    return ((g_ap_sleep_ctrl_flags & AP_SLEEP_CTRL_FLAG_TICKLESS) != 0u) ? 1 : 0;
}

int ap_sleep_light_sleep_enabled(void)
{
    uint32_t required = AP_SLEEP_CTRL_FLAG_TICKLESS | AP_SLEEP_CTRL_FLAG_LIGHT_SLEEP;

    return (((g_ap_sleep_ctrl_flags & required) == required) &&
            (ap_light_sleep_is_supported() != 0) &&
            ((ap_light_sleep_cm3_enabled() == 0) ||
             (ap_sleep_is_ready() != 0))) ? 1 : 0;
}

int ap_sleep_deep_sleep_enabled(void)
{
    return ((g_ap_sleep_ctrl_flags & AP_SLEEP_CTRL_FLAG_DEEP_SLEEP) != 0u) ? 1 : 0;
}

void ap_sleep_reset_state(void)
{
    volatile ap_retention_ctx_t *ctx = ap_retention_ctx();

    prvResetRetentionContext(ctx);
    ap_sleep_runtime_reset();
    *(volatile uint32_t *)(uintptr_t)AP_RET_STEPIND_ADDR = 0u;
    *(volatile uint32_t *)(uintptr_t)AP_RET_SENTINEL_CTRL_ADDR = 0u;
    *(volatile uint32_t *)(uintptr_t)AP_RET_SENTINEL_STATE_ADDR = 0u;
    *(volatile uint32_t *)(uintptr_t)AP_RET_SENTINEL_HITS_ADDR = 0u;
    ap_sleep_sentinel_update_retention(0u, 0u, 0u);
}

uint32_t ap_rtc_current(void)
{
    return io_in32(U560_AON_RTC_CUR_CNT_ADDR);
}

uint32_t ap_arch_cntfrq_effective(void)
{
    uint32_t cntfrq = __get_CNTFRQ();
    uint32_t calibrated_hz = s_ap_arch_calibrated_hz;

    if (calibrated_hz != 0u) {
        return calibrated_hz;
    }
    return (cntfrq != 0u) ? cntfrq : AP_CNTFRQ_FALLBACK_HZ;
}

/*
 * CNTPCT and the always-on RTC form one timestamp pair.  Mask IRQ/FIQ only
 * while reading that pair; the one-second calibration window stays fully
 * interruptible.  Restore the entry IRQ/FIQ mask state rather than blindly
 * enabling IRQs, because this path can also run from an already-critical
 * context.
 */
static uint32_t prvApCounterSampleCriticalEnter(void)
{
    uint32_t cpsr;

    __asm volatile("mrs %0, cpsr" : "=r"(cpsr) :: "memory");
    __asm volatile("cpsid if" ::: "memory");
    __asm volatile("dsb" ::: "memory");
    __asm volatile("isb" ::: "memory");

    return cpsr;
}

static void prvApCounterSampleCriticalExit(uint32_t saved_cpsr)
{
    if ((saved_cpsr & (1u << 6)) == 0u) {
        __asm volatile("cpsie f" ::: "memory");
    }
    if ((saved_cpsr & (1u << 7)) == 0u) {
        __asm volatile("cpsie i" ::: "memory");
    }
    __asm volatile("dsb" ::: "memory");
    __asm volatile("isb" ::: "memory");
}

static void prvApArchCounterCalibrationSample(uint64_t *cntpct, uint32_t *rtc)
{
    uint32_t saved_cpsr = prvApCounterSampleCriticalEnter();

    *cntpct = __get_CNTPCT();
    *rtc = ap_rtc_current();

    prvApCounterSampleCriticalExit(saved_cpsr);
}

void ap_arch_counter_calibration_start(void)
{
    uint64_t cntpct;
    uint32_t rtc;
    uint32_t raw_cntfrq_hz;

    prvApArchCounterCalibrationSample(&cntpct, &rtc);
    raw_cntfrq_hz = __get_CNTFRQ();
    if (raw_cntfrq_hz == 0u) {
        raw_cntfrq_hz = AP_CNTFRQ_FALLBACK_HZ;
    }
    u560_arch_counter_calibration_start(&g_ap_arch_counter_calibration,
                                        raw_cntfrq_hz,
                                        cntpct,
                                        rtc);
}

int ap_arch_counter_calibration_stop_and_fill(void)
{
    uint64_t cntpct;
    uint32_t rtc;
    int rc;

    prvApArchCounterCalibrationSample(&cntpct, &rtc);
    rc = u560_arch_counter_calibration_stop_and_fill(
        &g_ap_arch_counter_calibration,
        cntpct,
        rtc);
    if (rc == 0) {
        s_ap_arch_calibrated_hz = g_ap_arch_counter_calibration.effective_hz;
    }
    return rc;
}

static void prvApArchCounterScheduleNext(void)
{
    /* Serialize with the CLI setter, which can preempt idle maintenance. */
    uint32_t saved_cpsr = prvApCounterSampleCriticalEnter();

    s_ap_arch_recal_due_rtc = ap_rtc_current() +
        ap_ms_to_rtc_ticks(s_ap_arch_recal_interval_ms);
    s_ap_arch_recal_armed = (s_ap_arch_recal_interval_ms != 0u) ? 1u : 0u;
    prvApCounterSampleCriticalExit(saved_cpsr);
}

void ap_arch_counter_calibration_before_light_sleep(void)
{
#if !U560_ARCH_COUNTER_CONTINUOUS_IN_LIGHT_SLEEP
    /* Until continuity is verified on this product/memory/clock layout,
     * never interpret a clock-gated interval as oscillator drift. */
    if (g_ap_arch_counter_calibration.started != 0u) {
        g_ap_arch_counter_calibration.started = 0u;
        prvApArchCounterScheduleNext();
    }
#endif
}

void ap_arch_counter_calibration_service(void)
{
    uint32_t now;
    uint32_t saved_cpsr;
    int rc;

    if (g_ap_arch_counter_calibration.started != 0u) {
        rc = ap_arch_counter_calibration_stop_and_fill();
        if (rc == -4) {
            /* The window exceeded the half-wrap limit.  Discard it and
             * re-open immediately so the next idle stretch can calibrate. */
            ap_arch_counter_calibration_start();
        } else if (rc != -2) {
            /* -2 keeps the window open until it spans at least one RTC
             * second; any other outcome closes the cycle, so schedule the
             * next one. */
            prvApArchCounterScheduleNext();
        }
        return;
    }

    saved_cpsr = prvApCounterSampleCriticalEnter();
    now = ap_rtc_current();
    if ((s_ap_arch_recal_interval_ms != 0u) &&
        (s_ap_arch_recal_armed != 0u) &&
        ((int32_t)(now - s_ap_arch_recal_due_rtc) >= 0)) {
        s_ap_arch_recal_armed = 0u;
        ap_arch_counter_calibration_start();
    }
    prvApCounterSampleCriticalExit(saved_cpsr);
}

int ap_arch_counter_calibration_set_interval_ms(uint32_t interval_ms)
{
    uint32_t saved_cpsr;

    if (interval_ms > AP_ARCH_COUNTER_RECAL_INTERVAL_MS_MAX) {
        return -1;
    }
    saved_cpsr = prvApCounterSampleCriticalEnter();
    s_ap_arch_recal_interval_ms = interval_ms;
    /* An open window finishes normally; otherwise count from this setting. */
    if (g_ap_arch_counter_calibration.started == 0u) {
        prvApArchCounterScheduleNext();
    }
    prvApCounterSampleCriticalExit(saved_cpsr);
    return 0;
}

uint32_t ap_arch_counter_calibration_get_interval_ms(void)
{
    return s_ap_arch_recal_interval_ms;
}

uint32_t ap_arch_cntpct(void)
{
    return (uint32_t)__get_CNTPCT();
}

uint32_t ap_ms_to_arch_ticks(uint32_t ms)
{
    uint64_t ticks = ((uint64_t)ap_arch_cntfrq_effective() * (uint64_t)ms) / 1000u;

    if (ticks == 0u) {
        ticks = 1u;
    }
    if (ticks > 0xffffffffu) {
        ticks = 0xffffffffu;
    }

    return (uint32_t)ticks;
}

uint32_t ap_ms_to_rtc_ticks(uint32_t ms)
{
    uint64_t ticks = ((uint64_t)ms * 32768u) / 1000u;

    if (ticks == 0u) {
        ticks = 1u;
    }
    if (ticks > 0xffffffffu) {
        ticks = 0xffffffffu;
    }

    return (uint32_t)ticks;
}

void ap_period_sleep_set(uint32_t period_ms, uint32_t loop_count)
{
    volatile ap_retention_ctx_t *ctx = ap_retention_ctx();
    uint32_t curr_rtc = ap_rtc_current();
    uint32_t periodic;

    if (period_ms == 0u) {
        ap_period_sleep_disable();
        return;
    }

    periodic = (loop_count != 1u) ? 1u : 0u;

    g_ap_sleep_runtime.period_ms = period_ms;
    g_ap_sleep_runtime.armed = 1u;
    g_ap_sleep_runtime.next_cntpct = ap_arch_cntpct();
    g_ap_sleep_runtime.loop_target = loop_count;
    g_ap_sleep_runtime.loops_remaining = loop_count;

    ctx->sleep_mode = periodic ? AP_SLEEP_MODE_PERIODIC : AP_SLEEP_MODE_ONESHOT;
    ctx->sleep_period_ms = period_ms;
    ctx->sleep_next_cntpct = g_ap_sleep_runtime.next_cntpct;
    ctx->sleep_exp_rtc = curr_rtc + ap_ms_to_rtc_ticks(period_ms);
    ctx->sleep_flags = AP_SLEEP_META_FLAG_ARMED |
        (periodic != 0u ? AP_SLEEP_META_FLAG_PERIODIC : 0u);
    ctx->reserved[AP_RET_RESERVED_LOOP_TARGET] = periodic != 0u ? loop_count : 1u;
    ctx->reserved[AP_RET_RESERVED_LOOPS_REMAINING] = periodic != 0u ? loop_count : 1u;
}

void ap_period_sleep_disable(void)
{
    volatile ap_retention_ctx_t *ctx = ap_retention_ctx();

    ap_sleep_runtime_reset();

    ctx->sleep_mode = AP_SLEEP_MODE_IDLE;
    ctx->sleep_period_ms = 0u;
    ctx->sleep_next_cntpct = 0u;
    ctx->sleep_exp_rtc = 0u;
    ctx->sleep_flags = 0u;
    ctx->reserved[AP_RET_RESERVED_LOOP_TARGET] = 0u;
    ctx->reserved[AP_RET_RESERVED_LOOPS_REMAINING] = 0u;
}

static int prvPeriodSleepIsDue(void)
{
    uint32_t now;
    int32_t remain;

    if ((g_ap_sleep_runtime.armed == 0u) || (g_ap_sleep_runtime.period_ms == 0u)) {
        return 0;
    }

    now = ap_arch_cntpct();
    remain = (int32_t)(g_ap_sleep_runtime.next_cntpct - now);
    return (remain <= 0) ? 1 : 0;
}

static int prvRunDeepSleepRequest(uint32_t request_flags)
{
    volatile ap_retention_ctx_t *ctx = ap_retention_ctx();
    uint32_t periodic = ap_sleep_runtime_is_periodic();
    int rc;

    ap_sleep_stepind_set(AP_STEPIND_SLEEP_DUE);
    rc = ap_deep_sleep_request(0u,
                               g_ap_sleep_runtime.period_ms,
                               (periodic != 0u) ? AP_DEEP_SLEEP_REASON_PERIODIC
                                                : AP_DEEP_SLEEP_REASON_IDLE,
                               request_flags);
    if (rc != 0) {
        if (rc == -102) {
            io_printf("%s sleep blocked: idle path owns FPU context=0x%08lx\r\n",
                      (periodic != 0u) ? "period" : "single",
                      (unsigned long)ctx->reserved[AP_RET_RESERVED_FPU_CONTEXT]);
        } else {
            io_printf("%s sleep request failed ms=%lu rc=%ld magic=0x%08lx\r\n",
                      (periodic != 0u) ? "period" : "single",
                      (unsigned long)g_ap_sleep_runtime.period_ms,
                      (long)rc,
                      (unsigned long)ctx->reserved[4]);
        }
        ap_period_sleep_disable();
        ctx->last_status = AP_SLEEP_STATUS_IDLE;
    }

    return rc;
}

void ap_sleep_idle_maintenance(void)
{
    ap_arch_counter_calibration_service();
    ap_sleep_stepind_set(AP_STEPIND_IDLE_ENTER);
    ap_sleep_sentinel_poll(AP_SENTINEL_IDLE_SERVICE);
}

ap_sleep_idle_mode_t ap_sleep_select_idle_mode(uint32_t expected_idle_ticks)
{
    uint32_t required_ticks;

    if (ap_sleep_tickless_idle_enabled() == 0) {
        return AP_SLEEP_IDLE_NORMAL;
    }

    if ((ap_sleep_deep_sleep_enabled() != 0) && (prvPeriodSleepIsDue() != 0)) {
        required_ticks = ap_sleep_ms_to_ticks_floor(g_ap_sleep_runtime.period_ms);
        if (required_ticks == 0u) {
            required_ticks = 1u;
        }

        if (expected_idle_ticks >= required_ticks) {
            return AP_SLEEP_IDLE_DEEP;
        }
    }

    if (ap_sleep_light_sleep_enabled() != 0) {
        return AP_SLEEP_IDLE_LIGHT;
    }

    return AP_SLEEP_IDLE_NORMAL;
}

int ap_sleep_tickless_deep_sleep(uint32_t expected_idle_ticks)
{
    uint32_t required_ticks;

    if (ap_sleep_deep_sleep_enabled() == 0) {
        return -1;
    }
    if (prvPeriodSleepIsDue() == 0) {
        return -2;
    }

    required_ticks = ap_sleep_ms_to_ticks_floor(g_ap_sleep_runtime.period_ms);
    if (required_ticks == 0u) {
        required_ticks = 1u;
    }
    if (expected_idle_ticks < required_ticks) {
        return -3;
    }

    return prvRunDeepSleepRequest(AP_DEEP_SLEEP_FLAG_KEEP_CPU_IRQ_DISABLED);
}

void ap_sleep_idle_service(void)
{
    ap_sleep_idle_maintenance();

    if (ap_sleep_deep_sleep_enabled() == 0) {
        return;
    }
    if (prvPeriodSleepIsDue() == 0) {
        return;
    }

    (void)prvRunDeepSleepRequest(0u);
}

void ap_debug_stage_set(uint32_t stage)
{
    *(volatile uint32_t *)(uintptr_t)AP_RET_STAGE_MARKER_ADDR = stage;
}

uint32_t ap_debug_stage_get(void)
{
    return *(volatile const uint32_t *)(uintptr_t)AP_RET_STAGE_MARKER_ADDR;
}

const char *ap_debug_stage_name(uint32_t stage)
{
    switch (stage) {
    case AP_STAGE_NONE:
        return "none";
    case AP_STAGE_RESET_HANDLER:
        return "reset_handler";
    case AP_STAGE_WARM_DETECTED:
        return "warm_detected";
    case AP_STAGE_WAKE_REINIT_CALL:
        return "wake_reinit_call";
    case AP_STAGE_WAKE_REINIT_RETURN:
        return "wake_reinit_return";
    case AP_STAGE_WAKE_ENTRY:
        return "wake_entry";
    case AP_STAGE_WAKE_MODE_RESTORE:
        return "wake_mode_restore";
    case AP_STAGE_WAKE_GPR_RESTORE:
        return "wake_gpr_restore";
    case AP_STAGE_WAKE_RETURN_TO_CALLER:
        return "wake_return_to_caller";
    case AP_STAGE_WAKE_C_ENTRY:
        return "wake_c_entry";
    case AP_STAGE_WAKE_C_AFTER_SYSTEM:
        return "wake_after_system";
    case AP_STAGE_WAKE_C_AFTER_UART:
        return "wake_after_uart";
    case AP_STAGE_WAKE_C_AFTER_GIC:
        return "wake_after_gic";
    case AP_STAGE_WAKE_C_AFTER_TICK:
        return "wake_after_tick";
    case AP_STAGE_WAKE_C_AFTER_CP:
        return "wake_after_cp";
    case AP_STAGE_WAKE_C_AFTER_FLAGS:
        return "wake_after_flags";
    case AP_STAGE_WAKE_C_DONE:
        return "wake_c_done";
    case AP_STAGE_SLEEP_REQ_ONESHOT:
        return "sleep_req_oneshot";
    case AP_STAGE_SLEEP_REQ_PERIODIC:
        return "sleep_req_periodic";
    case AP_STAGE_SLEEP_WFI:
        return "sleep_wfi";
    case AP_STAGE_WAKE_POST_ONESHOT:
        return "wake_post_oneshot";
    case AP_STAGE_WAKE_POST_PERIODIC:
        return "wake_post_periodic";
    default:
        return "unknown";
    }
}

size_t ap_sleep_format_ctx(char *buf, size_t len)
{
    volatile const ap_retention_ctx_t *ctx = ap_retention_ctx();
    size_t used = 0u;

    if ((buf == NULL) || (len == 0u)) {
        return 0u;
    }

    used = prvAppendf(buf, len, used,
                      "CTX magic=0x%08lx ver=0x%08lx reason=%lu cpu=0x%08lx resume=%lu status=0x%08lx\r\n",
                      (unsigned long)ctx->magic,
                      (unsigned long)ctx->version,
                      (unsigned long)ctx->resume_reason,
                      (unsigned long)ctx->cpu_flags,
                      (unsigned long)ctx->resume_count,
                      (unsigned long)ctx->last_status);
    used = prvAppendf(buf, len, used,
                      "SLP mode=%lu period_ms=%lu seq=%lu flags=0x%08lx\r\n",
                      (unsigned long)ctx->sleep_mode,
                      (unsigned long)ctx->sleep_period_ms,
                      (unsigned long)ctx->sleep_seq,
                      (unsigned long)ctx->sleep_flags);
    used = prvAppendf(buf, len, used,
                      "TIM next_cnt=0x%08lx exp_rtc=0x%08lx last_cnt=0x%08lx last_rtc=0x%08lx\r\n",
                      (unsigned long)ctx->sleep_next_cntpct,
                      (unsigned long)ctx->sleep_exp_rtc,
                      (unsigned long)ctx->sleep_last_cntpct,
                      (unsigned long)ctx->sleep_last_rtc);
    used = prvAppendf(buf, len, used,
                      "CLK cntfrq_raw=%lu effective=%lu cal_rtc=%lu cal_cnt=%lu valid=%lu "
                      "recal_ms=%lu recal_due=0x%08lx recal_armed=%lu\r\n",
                      (unsigned long)__get_CNTFRQ(),
                      (unsigned long)ap_arch_cntfrq_effective(),
                      (unsigned long)g_ap_arch_counter_calibration.rtc_ticks,
                      (unsigned long)g_ap_arch_counter_calibration.counter_ticks,
                      (unsigned long)g_ap_arch_counter_calibration.valid,
                      (unsigned long)s_ap_arch_recal_interval_ms,
                      (unsigned long)s_ap_arch_recal_due_rtc,
                      (unsigned long)s_ap_arch_recal_armed);
    used = prvAppendf(buf, len, used,
                      "REQ wake_rtc=0x%08lx exp_ms=%lu reason=0x%08lx flags=0x%08lx err=0x%08lx\r\n",
                      (unsigned long)ctx->request_wake_rtc,
                      (unsigned long)ctx->request_expected_ms,
                      (unsigned long)ctx->request_reason,
                      (unsigned long)ctx->request_flags,
                      (unsigned long)ctx->last_error);
    used = prvAppendf(buf, len, used,
                      "ACK seq=%lu code=0x%08lx detail=0x%08lx\r\n",
                      (unsigned long)ctx->reserved[0],
                      (unsigned long)ctx->reserved[1],
                      (unsigned long)ctx->reserved[2]);
    used = prvAppendf(buf, len, used,
                      "MWK rc=%ld sys_magic=0x%08lx tx_w=%lu tx_r=%lu rx_w=%lu rx_r=%lu\r\n",
                      (long)(int32_t)ctx->reserved[3],
                      (unsigned long)ctx->reserved[4],
                      (unsigned long)ctx->reserved[5],
                      (unsigned long)ctx->reserved[6],
                      (unsigned long)ctx->reserved[7],
                      (unsigned long)ctx->reserved[8]);
    used = prvAppendf(buf, len, used,
                      "BNK sys_sp=0x%08lx sys_lr=0x%08lx\r\n",
                      (unsigned long)ctx->saved_r13_sys,
                      (unsigned long)ctx->saved_r14_sys);
    used = prvAppendf(buf, len, used,
                      "BNK irq_sp=0x%08lx irq_lr=0x%08lx irq_spsr=0x%08lx\r\n",
                      (unsigned long)ctx->saved_r13_irq,
                      (unsigned long)ctx->saved_r14_irq,
                      (unsigned long)ctx->saved_spsr_irq);
    used = prvAppendf(buf, len, used,
                      "BNK svc_sp=0x%08lx svc_lr=0x%08lx svc_spsr=0x%08lx\r\n",
                      (unsigned long)ctx->saved_r13_svc,
                      (unsigned long)ctx->saved_r14_svc,
                      (unsigned long)ctx->saved_spsr_svc);
    used = prvAppendf(buf, len, used,
                      "RUN armed=%lu periodic=%lu gate=0x%08lx loop=%lu/%lu\r\n",
                      (unsigned long)g_ap_sleep_runtime.armed,
                      (unsigned long)ap_sleep_runtime_is_periodic(),
                      (unsigned long)g_ap_sleep_runtime.next_cntpct,
                      (unsigned long)g_ap_sleep_runtime.loop_target,
                      (unsigned long)g_ap_sleep_runtime.loops_remaining);
    used = prvAppendf(buf, len, used,
                      "CTL flags=0x%08lx tickless=%d light=%d deep=%d\r\n",
                      (unsigned long)g_ap_sleep_ctrl_flags,
                      ap_sleep_tickless_idle_enabled(),
                      ap_sleep_light_sleep_enabled(),
                      ap_sleep_deep_sleep_enabled());
    used = prvAppendf(buf, len, used,
                      "STP stepind=0x%08lx\r\n",
                      (unsigned long)*(volatile const uint32_t *)(uintptr_t)AP_RET_STEPIND_ADDR);
    used = prvAppendf(buf, len, used,
                      "SNT ctrl=0x%08lx state=0x%08lx hits=%lu\r\n",
                      (unsigned long)*(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_CTRL_ADDR,
                      (unsigned long)*(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_STATE_ADDR,
                      (unsigned long)*(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_HITS_ADDR);
    used = prvAppendf(buf, len, used,
                      "DBG stage=0x%08lx (%s) addr=0x%08lx ready=%lu irq_nest=%lu fpu=%lu\r\n",
                      (unsigned long)ap_debug_stage_get(),
                      ap_debug_stage_name(ap_debug_stage_get()),
                      (unsigned long)AP_RET_STAGE_MARKER_ADDR,
                      (unsigned long)ap2syscore_comm_is_ready(),
                      (unsigned long)ulPortInterruptNesting,
                      (unsigned long)ulPortTaskHasFPUContext);
    return used;
}

void ap_sleep_sentinel_set(uint32_t control)
{
    ap_sleep_sentinel_update_retention(control,
                                    *(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_STATE_ADDR,
                                    *(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_HITS_ADDR);
}

void ap_sleep_sentinel_get(uint32_t *control_out, uint32_t *state_out, uint32_t *hits_out)
{
    if (control_out != NULL) {
        *control_out = *(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_CTRL_ADDR;
    }
    if (state_out != NULL) {
        *state_out = *(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_STATE_ADDR;
    }
    if (hits_out != NULL) {
        *hits_out = *(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_HITS_ADDR;
    }
}

size_t ap_sleep_format_dump(char *buf, size_t len, uint32_t offset_bytes, uint32_t word_count)
{
    const volatile uint32_t *base = (const volatile uint32_t *)(uintptr_t)AP_RET_CTX_ADDR;
    uint32_t total_bytes = (uint32_t)sizeof(ap_retention_ctx_t);
    uint32_t start_word;
    uint32_t max_words;
    uint32_t i;
    size_t used = 0u;

    if ((buf == NULL) || (len == 0u)) {
        return 0u;
    }

    if ((offset_bytes & 0x3u) != 0u) {
        return prvAppendf(buf, len, 0u,
                          "dump_mem offset must be 4-byte aligned: 0x%08lx\r\n",
                          (unsigned long)offset_bytes);
    }
    if (offset_bytes >= total_bytes) {
        return prvAppendf(buf, len, 0u,
                          "dump_mem offset out of range: 0x%08lx size=0x%08lx\r\n",
                          (unsigned long)offset_bytes,
                          (unsigned long)total_bytes);
    }

    start_word = offset_bytes >> 2;
    max_words = (total_bytes - offset_bytes) >> 2;
    if ((word_count == 0u) || (word_count > max_words)) {
        word_count = max_words;
    }

    used = prvAppendf(buf, len, used,
                      "RET base=0x%08lx size=0x%08lx off=0x%08lx words=%lu [cpsr=0x10 pad=0x14 r0=0x1c sys_sp=0x50 irq_sp=0x58 svc_sp=0x64 resume=0x70 dbg=+0x200]\r\n",
                      (unsigned long)AP_RET_CTX_ADDR,
                      (unsigned long)total_bytes,
                      (unsigned long)offset_bytes,
                      (unsigned long)word_count);

    for (i = 0u; i < word_count; i += 4u) {
        uint32_t remaining = word_count - i;

        used = prvAppendf(buf, len, used,
                          "+0x%03lx [0x%08lx]: %08lx %08lx %08lx %08lx\r\n",
                          (unsigned long)(offset_bytes + (i << 2)),
                          (unsigned long)(AP_RET_CTX_ADDR + offset_bytes + (i << 2)),
                          (unsigned long)base[start_word + i + 0u],
                          (unsigned long)((remaining > 1u) ? base[start_word + i + 1u] : 0u),
                          (unsigned long)((remaining > 2u) ? base[start_word + i + 2u] : 0u),
                          (unsigned long)((remaining > 3u) ? base[start_word + i + 3u] : 0u));
        if (used >= (len - 1u)) {
            break;
        }
    }

    return used;
}



