/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ap_sleep_common.h
Description : Shared AP sleep context and timing definitions.
History:
***************************************************************************/

#ifndef AP_SLEEP_COMMON_H
#define AP_SLEEP_COMMON_H

#include <stddef.h>
#include <stdint.h>

#include "u560_addr.h"

#define AP_RET_CTX_ADDR             U560_CA7_RET_CTX_ADDR
#define AP_WAKE_STACK_TOP           U560_CA7_WAKE_STACK_TOP
#define AP_RET_VERSION              0x00070000u
#define AP_RET_MAGIC                0x43574137u
#define AP_RET_DEBUG_BASE           (AP_RET_CTX_ADDR + U560_CA7_RET_CTX_SIZE)
#define AP_RET_DEBUG_SIZE           0x20u
#define AP_RET_STAGE_MARKER_ADDR    (AP_RET_DEBUG_BASE + 0x00u)
#define AP_RET_STEPIND_ADDR         (AP_RET_DEBUG_BASE + 0x04u)
#define AP_RET_SENTINEL_CTRL_ADDR   (AP_RET_DEBUG_BASE + 0x08u)
#define AP_RET_SENTINEL_STATE_ADDR  (AP_RET_DEBUG_BASE + 0x0Cu)
#define AP_RET_SENTINEL_HITS_ADDR   (AP_RET_DEBUG_BASE + 0x10u)

#define AP_STAGE_NONE                    0x00000000u
#define AP_STAGE_RESET_HANDLER           0xA7010001u
#define AP_STAGE_WARM_DETECTED           0xA7010002u
#define AP_STAGE_WAKE_REINIT_CALL        0xA7010003u
#define AP_STAGE_WAKE_REINIT_RETURN      0xA7010004u
#define AP_STAGE_WAKE_ENTRY              0xA7010005u
#define AP_STAGE_WAKE_MODE_RESTORE       0xA7010006u
#define AP_STAGE_WAKE_GPR_RESTORE        0xA7010007u
#define AP_STAGE_WAKE_RETURN_TO_CALLER   0xA7010008u

#define AP_STAGE_WAKE_C_ENTRY            0xA7020001u
#define AP_STAGE_WAKE_C_AFTER_SYSTEM     0xA7020002u
#define AP_STAGE_WAKE_C_AFTER_UART       0xA7020003u
#define AP_STAGE_WAKE_C_AFTER_GIC        0xA7020004u
#define AP_STAGE_WAKE_C_AFTER_TICK       0xA7020005u
#define AP_STAGE_WAKE_C_AFTER_CP         0xA7020006u
#define AP_STAGE_WAKE_C_AFTER_FLAGS      0xA7020007u
#define AP_STAGE_WAKE_C_DONE             0xA7020008u

#define AP_STAGE_SLEEP_REQ_ONESHOT       0xA7030001u
#define AP_STAGE_SLEEP_REQ_PERIODIC      0xA7030002u
#define AP_STAGE_SLEEP_WFI               0xA7030003u

#define AP_STAGE_WAKE_POST_ONESHOT       0xA7040001u
#define AP_STAGE_WAKE_POST_PERIODIC      0xA7040002u

#define AP_WAKE_REASON_NONE              0x00000000u
#define AP_WAKE_REASON_ONESHOT           0x00000001u
#define AP_WAKE_REASON_PERIODIC          0x00000002u

#define AP_SLEEP_MODE_IDLE               0x00000000u
#define AP_SLEEP_MODE_ONESHOT            0x00000001u
#define AP_SLEEP_MODE_PERIODIC           0x00000002u

#define AP_SLEEP_STATUS_IDLE             0x49444C45u
#define AP_SLEEP_STATUS_PREPARED         0x53504C50u
#define AP_SLEEP_STATUS_SLEEPING         0x534C4550u
#define AP_SLEEP_STATUS_WOKE             0x57414B45u

#define AP_SLEEP_META_FLAG_ARMED         (1u << 0)
#define AP_SLEEP_META_FLAG_PERIODIC      (1u << 1)
#define AP_SLEEP_META_FLAG_REQUESTED     (1u << 2)
#define AP_SLEEP_META_FLAG_ACKED         (1u << 3)

#define AP_CPU_FLAG_MMU                  (1u << 0)
#define AP_CPU_FLAG_ICACHE               (1u << 1)
#define AP_CPU_FLAG_DCACHE               (1u << 2)
#define AP_CPU_FLAG_BP                   (1u << 3)

#define AP_SENTINEL_NONE                 0x00000000u
#define AP_SENTINEL_IDLE_SERVICE         0xCA700101u
#define AP_SENTINEL_SLEEP_ENTRY          0xCA700201u
#define AP_SENTINEL_SLEEP_PREPARED       0xCA700202u
#define AP_SENTINEL_SLEEP_REQUESTED      0xCA700203u
#define AP_SENTINEL_SLEEP_DEEP           0xCA700204u

#define AP_STEPIND_NONE                  0x00000000u
#define AP_STEPIND_IDLE_ENTER            0xCA701001u
#define AP_STEPIND_SLEEP_DUE             0xCA701002u
#define AP_STEPIND_PROC_ENTER            0xCA701101u
#define AP_STEPIND_PROC_FPU_CLEAR        0xCA701102u
#define AP_STEPIND_PRE_DONE              0xCA701103u
#define AP_STEPIND_REQ_DONE              0xCA701104u
#define AP_STEPIND_DEEP_CALL             0xCA701105u
#define AP_STEPIND_POST_WAKE             0xCA701106u
#define AP_STEPIND_ASM_WARM_DETECTED     0xCA701201u
#define AP_STEPIND_ASM_WAKE_REINIT_CALL  0xCA701202u
#define AP_STEPIND_ASM_WAKE_REINIT_RET   0xCA701203u
#define AP_STEPIND_ASM_WAKE_ENTRY        0xCA701204u
#define AP_STEPIND_ASM_WAKE_GPR_RESTORE  0xCA701205u
#define AP_STEPIND_ASM_WAKE_RETURN       0xCA701206u
#define AP_STEPIND_ASM_DEEP_ENTER        0xCA701301u
#define AP_STEPIND_ASM_DEEP_SAVED        0xCA701302u
#define AP_STEPIND_ASM_DEEP_PREPARE      0xCA701303u
#define AP_STEPIND_ASM_DEEP_WFI          0xCA701304u

typedef struct
{
    uint32_t magic;
    uint32_t version;
    uint32_t resume_reason;
    uint32_t cpu_flags;
    uint32_t saved_cpsr;
    /*
     * The real FreeRTOS project is built with hardware VFP enabled and
     * configUSE_TASK_FPU_SUPPORT=1.  For the first integration pass we keep
     * the retained layout compatible with the mini prototype but do not save a
     * global D0-D31 snapshot here, because deep sleep currently enters through
     * the idle task path only.
     */
    uint32_t reserved_vfp_compat0;
    uint32_t reserved_vfp_compat1;
    uint32_t saved_r0;
    uint32_t saved_r1;
    uint32_t saved_r2;
    uint32_t saved_r3;
    uint32_t saved_r4;
    uint32_t saved_r5;
    uint32_t saved_r6;
    uint32_t saved_r7;
    uint32_t saved_r8;
    uint32_t saved_r9;
    uint32_t saved_r10;
    uint32_t saved_r11;
    uint32_t saved_r12;
    uint32_t saved_r13_sys;
    uint32_t saved_r14_sys;
    uint32_t saved_r13_irq;
    uint32_t saved_r14_irq;
    uint32_t saved_spsr_irq;
    uint32_t saved_r13_svc;
    uint32_t saved_r14_svc;
    uint32_t saved_spsr_svc;
    uint32_t resume_count;
    uint32_t last_status;
    uint32_t sleep_mode;
    uint32_t sleep_period_ms;
    uint32_t sleep_next_cntpct;
    uint32_t sleep_exp_rtc;
    uint32_t sleep_seq;
    uint32_t sleep_flags;
    uint32_t sleep_last_cntpct;
    uint32_t sleep_last_rtc;
    uint32_t request_reason;
    uint32_t request_flags;
    uint32_t request_wake_rtc;
    uint32_t request_expected_ms;
    uint32_t cm3_ack_status;
    uint32_t cm3_ack_detail;
    uint32_t last_error;
    uint32_t reserved_vfp_pad[64];
    uint32_t reserved[16];
} ap_retention_ctx_t;

volatile ap_retention_ctx_t *ap_retention_ctx(void);

uint32_t ap_rtc_current(void);
uint32_t ap_arch_cntfrq_effective(void);
uint32_t ap_arch_cntpct(void);
void ap_arch_counter_calibration_start(void);
int ap_arch_counter_calibration_stop_and_fill(void);
void ap_arch_counter_calibration_service(void);
void ap_arch_counter_calibration_before_light_sleep(void);
/* Largest millisecond interval whose RTC delta remains below 2^31 ticks. */
#define AP_ARCH_COUNTER_RECAL_INTERVAL_MS_MAX 65535999u
/* Returns -1 for an out-of-range interval without changing the schedule. */
int ap_arch_counter_calibration_set_interval_ms(uint32_t interval_ms);
uint32_t ap_arch_counter_calibration_get_interval_ms(void);
uint32_t ap_ms_to_arch_ticks(uint32_t ms);
uint32_t ap_ms_to_rtc_ticks(uint32_t ms);

void ap_debug_stage_set(uint32_t stage);
uint32_t ap_debug_stage_get(void);
const char *ap_debug_stage_name(uint32_t stage);

#endif /* AP_SLEEP_COMMON_H */


