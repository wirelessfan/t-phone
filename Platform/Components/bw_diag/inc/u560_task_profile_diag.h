/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_task_profile_diag.h
Description : FreeRTOS task profiling and diagnostics.
History:
***************************************************************************/

#ifndef U560_TASK_PROFILE_DIAG_H
#define U560_TASK_PROFILE_DIAG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
    uint32_t started;
    uint32_t enabled;
    uint32_t sample_period_ms;
    uint32_t batch_sample_count;
    uint32_t duration_seconds;
    uint32_t remaining_seconds;
    uint32_t snapshots_taken;
    uint32_t samples_emitted;
    uint32_t batches_emitted;
    uint32_t ring_write_fail;
    uint32_t truncated_snapshots;
    uint32_t skipped_no_runtime_delta;
    uint32_t pending_batch_samples;
    uint32_t last_task_count;
    uint32_t last_runtime_total_delta;
    uint16_t last_top_cpu_permille;
    char last_top_name[16];
} u560_task_profile_diag_diag_t;

int u560_task_profile_diag_start(void);
int u560_task_profile_diag_ensure_started(void);
void u560_task_profile_diag_set_enabled(int enable);
void u560_task_profile_diag_start_for_seconds(uint32_t duration_seconds);
void u560_task_profile_diag_reset(void);
void u560_task_profile_diag_flush(void);
void u560_task_profile_diag_iperf_session_event(int active);
void u560_task_profile_diag_get_diag(u560_task_profile_diag_diag_t *diag);

#ifdef __cplusplus
}
#endif

#endif /* U560_TASK_PROFILE_DIAG_H */
