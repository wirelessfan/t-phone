/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ap_deepsleep.c
Description : AP deep sleep entry and wakeup handling.
History:
***************************************************************************/

#include "ap_deepsleep.h"

#include "FreeRTOS.h"
#include "task.h"

#include "ap2syscore_comm.h"
#include "ap_sleep_ctrl.h"
#include "ap_sleep_internal.h"
#include "basic_io.h"
#include "bsp_cache.h"
#include "bsp_gic.h"
#include "bsp_mmu.h"
#include "bsp_uart.h"
#include "core_ca.h"

extern void SystemInit(void);
extern void vConfigureTickInterrupt(void);
extern volatile uint32_t ulPortTaskHasFPUContext;

static void prvHandlePostWakeup(void)
{
    volatile ap_retention_ctx_t *ctx = ap_retention_ctx();

    ctx->sleep_flags &= ~(AP_SLEEP_META_FLAG_REQUESTED | AP_SLEEP_META_FLAG_ACKED);

    if (ctx->resume_reason == AP_WAKE_REASON_PERIODIC) {
        uint32_t now_cnt = ap_arch_cntpct();
        uint32_t now_rtc = ap_rtc_current();
        uint32_t next_cnt = now_cnt + ap_ms_to_arch_ticks(g_ap_sleep_runtime.period_ms);
        uint32_t next_rtc = now_rtc + ap_ms_to_rtc_ticks(g_ap_sleep_runtime.period_ms);

        ap_debug_stage_set(AP_STAGE_WAKE_POST_PERIODIC);
        g_ap_sleep_runtime.armed = 1u;
        g_ap_sleep_runtime.next_cntpct = next_cnt;

        if (g_ap_sleep_runtime.loop_target != 0u) {
            if (g_ap_sleep_runtime.loops_remaining != 0u) {
                g_ap_sleep_runtime.loops_remaining--;
            }
            ctx->reserved[AP_RET_RESERVED_LOOPS_REMAINING] = g_ap_sleep_runtime.loops_remaining;
        }

        ctx->sleep_flags = AP_SLEEP_META_FLAG_ARMED | AP_SLEEP_META_FLAG_PERIODIC;
        ctx->sleep_next_cntpct = next_cnt;
        ctx->sleep_exp_rtc = next_rtc;

        if (g_ap_sleep_runtime.loop_target != 0u) {
            io_printf("period wakeup resume=%lu seq=%lu next=0x%08lx left=%lu\r\n",
                      (unsigned long)ctx->resume_count,
                      (unsigned long)ctx->sleep_seq,
                      (unsigned long)ctx->sleep_next_cntpct,
                      (unsigned long)g_ap_sleep_runtime.loops_remaining);
            if (g_ap_sleep_runtime.loops_remaining == 0u) {
                ap_period_sleep_disable();
                io_printf("period sleep completed\r\n");
            }
        } else {
            io_printf("period wakeup resume=%lu seq=%lu next=0x%08lx\r\n",
                      (unsigned long)ctx->resume_count,
                      (unsigned long)ctx->sleep_seq,
                      (unsigned long)ctx->sleep_next_cntpct);
        }
        return;
    }

    ap_debug_stage_set(AP_STAGE_WAKE_POST_ONESHOT);
    ap_sleep_runtime_reset();
    ctx->sleep_flags = 0u;
    io_printf("deep wakeup resume=%lu cpu=0x%08lx status=0x%08lx\r\n",
              (unsigned long)ctx->resume_count,
              (unsigned long)ctx->cpu_flags,
              (unsigned long)ctx->last_status);
}

static void prvPeriodRuntimeRestoreFromRetention(volatile const ap_retention_ctx_t *ctx)
{
    if ((ctx->sleep_mode != AP_SLEEP_MODE_PERIODIC) || (ctx->sleep_period_ms == 0u)) {
        return;
    }

    g_ap_sleep_runtime.period_ms = ctx->sleep_period_ms;
    g_ap_sleep_runtime.armed = 1u;
    g_ap_sleep_runtime.loop_target = ctx->reserved[AP_RET_RESERVED_LOOP_TARGET];
    g_ap_sleep_runtime.loops_remaining = ctx->reserved[AP_RET_RESERVED_LOOPS_REMAINING];
    g_ap_sleep_runtime.next_cntpct = ctx->sleep_next_cntpct;
}

static void prvDeepSleepPreProcess(uint32_t wake_rtc,
                               uint32_t expect_ms,
                               uint32_t reason,
                               uint32_t flags)
{
    volatile ap_retention_ctx_t *ctx = ap_retention_ctx();
    uint32_t curr_cnt = ap_arch_cntpct();
    uint32_t curr_rtc = ap_rtc_current();
    uint32_t periodic = (reason == AP_DEEP_SLEEP_REASON_PERIODIC) ? 1u : 0u;
    uint32_t target_rtc = wake_rtc;

    if (target_rtc == 0u) {
        target_rtc = curr_rtc + ap_ms_to_rtc_ticks(expect_ms);
    }

    ctx->magic = AP_RET_MAGIC;
    ctx->version = AP_RET_VERSION;
    ctx->resume_reason = periodic ? AP_WAKE_REASON_PERIODIC : AP_WAKE_REASON_ONESHOT;
    ctx->cpu_flags = ap_sleep_capture_flags();
    ctx->sleep_mode = periodic ? AP_SLEEP_MODE_PERIODIC : AP_SLEEP_MODE_ONESHOT;
    ctx->sleep_period_ms = expect_ms;
    ctx->sleep_last_cntpct = curr_cnt;
    ctx->sleep_last_rtc = curr_rtc;
    ctx->sleep_next_cntpct = curr_cnt + ap_ms_to_arch_ticks(expect_ms);
    ctx->sleep_exp_rtc = target_rtc;
    ctx->sleep_seq++;
    ctx->sleep_flags = periodic ? (AP_SLEEP_META_FLAG_ARMED | AP_SLEEP_META_FLAG_PERIODIC) : 0u;
    ctx->request_reason = reason;
    ctx->request_flags = flags;
    ctx->request_wake_rtc = target_rtc;
    ctx->request_expected_ms = expect_ms;
    ctx->cm3_ack_status = 0u;
    ctx->cm3_ack_detail = 0u;
    ctx->last_error = 0u;
    ctx->last_status = AP_SLEEP_STATUS_PREPARED;
    ctx->reserved[0] = 0u;
    ctx->reserved[1] = 0u;
    ctx->reserved[2] = 0u;
    ctx->reserved[3] = 0u;
    ctx->reserved[4] = 0u;
    ctx->reserved[5] = 0u;
    ctx->reserved[6] = 0u;
    ctx->reserved[7] = 0u;
    ctx->reserved[8] = 0u;
    ctx->reserved[AP_RET_RESERVED_LOOP_TARGET] = periodic ? g_ap_sleep_runtime.loop_target : 0u;
    ctx->reserved[AP_RET_RESERVED_LOOPS_REMAINING] = periodic ? g_ap_sleep_runtime.loops_remaining : 0u;
    ap_sleep_sentinel_update_retention(*(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_CTRL_ADDR,
                                       *(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_STATE_ADDR,
                                       *(volatile const uint32_t *)(uintptr_t)AP_RET_SENTINEL_HITS_ADDR);

    ap_debug_stage_set((periodic != 0u) ? AP_STAGE_SLEEP_REQ_PERIODIC
                                        : AP_STAGE_SLEEP_REQ_ONESHOT);
}

static int prvDeepSleepProcess(uint32_t wake_rtc,
                               uint32_t expect_ms,
                               uint32_t reason,
                               uint32_t flags)
{
    volatile ap_retention_ctx_t *ctx = ap_retention_ctx();
    int request_rc;

    ap_sleep_stepind_set(AP_STEPIND_PROC_ENTER);
    ap_sleep_sentinel_poll(AP_SENTINEL_SLEEP_ENTRY);

    if (ulPortTaskHasFPUContext != 0u) {
        ctx->reserved[AP_RET_RESERVED_FPU_CONTEXT] = ulPortTaskHasFPUContext;
        return -102;
    }
    ctx->reserved[AP_RET_RESERVED_FPU_CONTEXT] = 0u;
    ap_sleep_stepind_set(AP_STEPIND_PROC_FPU_CLEAR);

    prvDeepSleepPreProcess(wake_rtc, expect_ms, reason, flags);
    ap_sleep_stepind_set(AP_STEPIND_PRE_DONE);
    ap_sleep_sentinel_poll(AP_SENTINEL_SLEEP_PREPARED);
    request_rc = ap_sleep_request_cm3_sleep(ctx->sleep_exp_rtc,
                                            BW_M3A7_SLEEP_SEQ_PACK(BW_M3A7_SLEEP_SUBCMD_DEEP,
                                                                   ctx->sleep_seq),
                                            ctx->sleep_period_ms);
    if (request_rc != 0) {
        ctx->last_status = AP_SLEEP_STATUS_IDLE;
        ctx->last_error = (uint32_t)request_rc;
        return request_rc;
    }

    ctx->sleep_flags |= AP_SLEEP_META_FLAG_REQUESTED;
    ap_sleep_stepind_set(AP_STEPIND_REQ_DONE);
    ap_sleep_sentinel_poll(AP_SENTINEL_SLEEP_REQUESTED);

    ap_sleep_cpu_critical_enter();
    ap_sleep_stepind_set(AP_STEPIND_DEEP_CALL);
    ap_sleep_sentinel_poll(AP_SENTINEL_SLEEP_DEEP);
    ap_deep_sleep();
    ap_sleep_stepind_set(AP_STEPIND_POST_WAKE);
    prvHandlePostWakeup();
    if ((flags & AP_DEEP_SLEEP_FLAG_KEEP_CPU_IRQ_DISABLED) == 0u) {
        ap_sleep_cpu_critical_exit();
    }
    return 0;
}

int ap_deep_sleep_request(uint32_t wake_rtc,
                          uint32_t expected_sleep_ms,
                          uint32_t reason,
                          uint32_t flags)
{
    if (expected_sleep_ms == 0u) {
        return -22;
    }

    return prvDeepSleepProcess(wake_rtc, expected_sleep_ms, reason, flags);
}

void ap_deep_sleep_prepare(void)
{
    volatile ap_retention_ctx_t *ctx = ap_retention_ctx();

    ctx->cpu_flags = ap_sleep_capture_flags();
    ctx->last_status = AP_SLEEP_STATUS_SLEEPING;

    bsp_cache_disable();
    bsp_mmu_disable();
    __DSB();
    __ISB();
}

void ap_wakeup_reinit(void)
{
    volatile ap_retention_ctx_t *ctx = ap_retention_ctx();
    uint32_t saved_flags = ctx->cpu_flags;

    /*
     * Warm resume may arrive here with CPSR.I clear even though the normal
     * deep-sleep caller expects to own the IRQ-disabled window until post-wake
     * recovery is complete. Keep IRQs masked while clocks, GIC, tick and IPC
     * transport are rebuilt; individual wake IRQs are re-armed at the end.
     */
    ap_sleep_cpu_critical_enter();

    ap_debug_stage_set(AP_STAGE_WAKE_C_ENTRY);
    SystemInit();
    ap_debug_stage_set(AP_STAGE_WAKE_C_AFTER_SYSTEM);

    bsp_uart_init();
    ap_debug_stage_set(AP_STAGE_WAKE_C_AFTER_UART);

    bsp_gic_init();
    ap_debug_stage_set(AP_STAGE_WAKE_C_AFTER_GIC);

    vConfigureTickInterrupt();
    ap_debug_stage_set(AP_STAGE_WAKE_C_AFTER_TICK);

    ap2syscore_comm_reinit();
    ap_debug_stage_set(AP_STAGE_WAKE_C_AFTER_CP);

    ap_sleep_restore_runtime_flags(saved_flags);
    ap_debug_stage_set(AP_STAGE_WAKE_C_AFTER_FLAGS);

    prvPeriodRuntimeRestoreFromRetention(ctx);
    ctx->last_status = AP_SLEEP_STATUS_WOKE;
    ctx->sleep_flags &= ~(AP_SLEEP_META_FLAG_REQUESTED | AP_SLEEP_META_FLAG_ACKED);
    bsp_uart_rx_irq_rearm();
    ap_debug_stage_set(AP_STAGE_WAKE_C_DONE);
}
