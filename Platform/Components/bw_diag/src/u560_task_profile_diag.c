/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_task_profile_diag.c
Description : FreeRTOS task profiling and diagnostics.
History:
***************************************************************************/

#include "u560_task_profile_diag.h"

#include <stdio.h>
#include <stddef.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "usb_diag_protocol.h"
#include "usb_diag_ring.h"

#define U560_TASK_PROFILE_DIAG_TASK_STACK      4096U
#define U560_TASK_PROFILE_DIAG_TASK_PRIO       (tskIDLE_PRIORITY + 1U)
#define U560_TASK_PROFILE_DIAG_SAMPLE_MS       200U
#define U560_TASK_PROFILE_DIAG_BATCH_COUNT     USB_DIAG_TASK_TIMING_BATCH_COUNT_V2
#define U560_TASK_PROFILE_DIAG_MAX_TASKS       32U
#define U560_TASK_PROFILE_DIAG_TOP_COUNT       USB_DIAG_TASK_TIMING_TOP_COUNT_V2
#define U560_TASK_PROFILE_DIAG_MAX_TASK_IDS    64U
#define U560_TASK_PROFILE_DIAG_TASK_NAME_MAX   15U

static TaskHandle_t s_task_profile_diag_task;
static volatile uint32_t s_task_profile_diag_started;
static volatile uint32_t s_task_profile_diag_enabled;
static volatile uint32_t s_task_profile_diag_flush_request;
static volatile uint32_t s_task_profile_diag_reset_request;
static volatile uint32_t s_task_profile_diag_duration_seconds;
static volatile uint32_t s_task_profile_diag_deadline_tick;
static volatile uint32_t s_task_profile_diag_snapshots_taken;
static volatile uint32_t s_task_profile_diag_samples_emitted;
static volatile uint32_t s_task_profile_diag_batches_emitted;
static volatile uint32_t s_task_profile_diag_ring_write_fail;
static volatile uint32_t s_task_profile_diag_truncated_snapshots;
static volatile uint32_t s_task_profile_diag_skipped_no_runtime_delta;
static volatile uint32_t s_task_profile_diag_pending_batch_samples;
static volatile uint32_t s_task_profile_diag_last_task_count;
static volatile uint32_t s_task_profile_diag_last_runtime_total_delta;
static volatile uint32_t s_task_profile_diag_last_top_cpu_permille;
static char s_task_profile_diag_last_top_name[16];

static TaskStatus_t s_prev_tasks[U560_TASK_PROFILE_DIAG_MAX_TASKS];
static TaskStatus_t s_curr_tasks[U560_TASK_PROFILE_DIAG_MAX_TASKS];
static UBaseType_t s_prev_task_count;
static uint32_t s_prev_total_runtime;
static uint8_t s_prev_valid;
static usb_diag_task_timing_top_batch_v2_t s_pending_batch;
static uint8_t s_pending_batch_count;
static uint32_t s_pending_batch_seq;

typedef struct
{
    TaskHandle_t handle;
    uint16_t task_id;
    char name[U560_TASK_PROFILE_DIAG_TASK_NAME_MAX + 1U];
} u560_task_profile_id_entry_t;

static u560_task_profile_id_entry_t s_task_id_map[U560_TASK_PROFILE_DIAG_MAX_TASK_IDS];
static uint16_t s_task_id_count;

static void prvResetCounters(void)
{
    s_task_profile_diag_snapshots_taken = 0U;
    s_task_profile_diag_samples_emitted = 0U;
    s_task_profile_diag_batches_emitted = 0U;
    s_task_profile_diag_ring_write_fail = 0U;
    s_task_profile_diag_truncated_snapshots = 0U;
    s_task_profile_diag_skipped_no_runtime_delta = 0U;
    s_task_profile_diag_pending_batch_samples = 0U;
    s_task_profile_diag_last_task_count = 0U;
    s_task_profile_diag_last_runtime_total_delta = 0U;
    s_task_profile_diag_last_top_cpu_permille = 0U;
    memset(s_task_profile_diag_last_top_name, 0, sizeof(s_task_profile_diag_last_top_name));
    s_pending_batch_seq = 0U;
}

static void prvResetTaskIdMap(void)
{
    memset(s_task_id_map, 0, sizeof(s_task_id_map));
    s_task_id_count = 0U;
}

static uint32_t prvSecondsToTicks(uint32_t seconds)
{
    uint64_t ticks = (uint64_t)seconds * 1000ULL;

    ticks = ticks / (uint64_t)portTICK_PERIOD_MS;
    if (ticks > 0xFFFFFFFFULL)
    {
        ticks = 0xFFFFFFFFULL;
    }
    return (uint32_t)ticks;
}

static uint32_t prvRemainingSeconds(TickType_t now_tick)
{
    uint32_t deadline_tick;
    uint32_t duration_seconds;
    uint32_t remain_ticks;

    if (s_task_profile_diag_enabled == 0U)
    {
        return 0U;
    }

    deadline_tick = s_task_profile_diag_deadline_tick;
    duration_seconds = s_task_profile_diag_duration_seconds;
    if ((duration_seconds == 0U) || (deadline_tick == 0U))
    {
        return 0U;
    }

    if ((uint32_t)now_tick >= deadline_tick)
    {
        return 0U;
    }

    remain_ticks = deadline_tick - (uint32_t)now_tick;
    return (remain_ticks + configTICK_RATE_HZ - 1U) / configTICK_RATE_HZ;
}

static uint8_t prvTaskStateToByte(eTaskState state)
{
    return (uint8_t)state;
}

static void prvCopyTaskName(char *dst, size_t dst_size, const char *src)
{
    if ((dst == NULL) || (dst_size == 0U))
    {
        return;
    }
    if (src == NULL)
    {
        dst[0] = '\0';
        return;
    }
    (void)snprintf(dst, dst_size, "%s", src);
}

static int prvEmitTaskNameTlv(uint16_t task_id, const char *name)
{
    uint8_t payload[sizeof(usb_diag_task_timing_task_name_v2_t) + U560_TASK_PROFILE_DIAG_TASK_NAME_MAX + 1U];
    usb_diag_task_timing_task_name_v2_t hdr;
    size_t name_len;

    if ((task_id == 0U) || (name == NULL))
    {
        return -1;
    }

    name_len = strnlen(name, U560_TASK_PROFILE_DIAG_TASK_NAME_MAX);
    hdr.task_id = task_id;
    hdr.name_len = (uint8_t)name_len;
    hdr.reserved = 0U;
    memcpy(payload, &hdr, sizeof(hdr));
    if (name_len != 0U)
    {
        memcpy(payload + sizeof(hdr), name, name_len);
    }
    return usb_diag_ring_write_tlv(usb_diag_ring_task_timing(),
                                   USB_DIAG_TASK_TIMING_TLV_TASK_NAME,
                                   payload,
                                   (uint16_t)(sizeof(hdr) + name_len));
}

static uint16_t prvGetTaskId(const TaskStatus_t *task)
{
    uint16_t i;
    char task_name[U560_TASK_PROFILE_DIAG_TASK_NAME_MAX + 1U];

    if (task == NULL)
    {
        return 0U;
    }

    for (i = 0U; i < s_task_id_count; i++)
    {
        if (s_task_id_map[i].handle == task->xHandle)
        {
            return s_task_id_map[i].task_id;
        }
    }

    if (s_task_id_count >= U560_TASK_PROFILE_DIAG_MAX_TASK_IDS)
    {
        return 0U;
    }

    prvCopyTaskName(task_name, sizeof(task_name), task->pcTaskName);
    s_task_id_map[s_task_id_count].handle = task->xHandle;
    s_task_id_map[s_task_id_count].task_id = (uint16_t)(s_task_id_count + 1U);
    memcpy(s_task_id_map[s_task_id_count].name, task_name, sizeof(s_task_id_map[s_task_id_count].name));
    if (prvEmitTaskNameTlv(s_task_id_map[s_task_id_count].task_id, task_name) != 0)
    {
        s_task_profile_diag_ring_write_fail++;
    }
    s_task_id_count++;
    return s_task_id_map[s_task_id_count - 1U].task_id;
}

static const char *prvTaskNameById(uint16_t task_id)
{
    uint16_t i;

    if (task_id == 0U)
    {
        return "";
    }

    for (i = 0U; i < s_task_id_count; i++)
    {
        if (s_task_id_map[i].task_id == task_id)
        {
            return s_task_id_map[i].name;
        }
    }
    return "";
}

static const TaskStatus_t *prvFindPrevTask(TaskHandle_t handle)
{
    UBaseType_t i;

    for (i = 0; i < s_prev_task_count; i++)
    {
        if (s_prev_tasks[i].xHandle == handle)
        {
            return &s_prev_tasks[i];
        }
    }
    return NULL;
}

static uint32_t prvTaskRuntimeDelta(const TaskStatus_t *current)
{
    const TaskStatus_t *prev;

    if (current == NULL)
    {
        return 0U;
    }

    prev = prvFindPrevTask(current->xHandle);
    if (prev == NULL)
    {
        return 0U;
    }

    return current->ulRunTimeCounter - prev->ulRunTimeCounter;
}

static void prvFillTopEntry(usb_diag_task_timing_top_entry_v2_t *entry,
                            const TaskStatus_t *task,
                            uint32_t runtime_delta,
                            uint16_t cpu_permille)
{
    uint16_t task_id;

    if ((entry == NULL) || (task == NULL))
    {
        return;
    }

    task_id = prvGetTaskId(task);
    memset(entry, 0, sizeof(*entry));
    entry->task_id = task_id;
    entry->cpu_permille = cpu_permille;
    entry->stack_hwm = (uint16_t)task->usStackHighWaterMark;
    entry->priority = (uint8_t)task->uxCurrentPriority;
    entry->state = prvTaskStateToByte(task->eCurrentState);
    entry->runtime_delta = runtime_delta;
}

static void prvInsertTopTask(usb_diag_task_timing_top_sample_v2_t *sample,
                             const TaskStatus_t *task,
                             uint32_t runtime_delta,
                             uint32_t total_delta)
{
    usb_diag_task_timing_top_entry_v2_t candidate;
    uint16_t cpu_permille;
    uint8_t count;
    uint8_t insert_at;
    uint8_t i;

    if ((sample == NULL) || (task == NULL) || (runtime_delta == 0U))
    {
        return;
    }

    cpu_permille = (total_delta != 0U)
                 ? (uint16_t)((runtime_delta * 1000ULL) / total_delta)
                 : 0U;
    prvFillTopEntry(&candidate, task, runtime_delta, cpu_permille);

    count = sample->top_count;
    insert_at = count;
    for (i = 0; i < count; i++)
    {
        if (candidate.runtime_delta > sample->top[i].runtime_delta)
        {
            insert_at = i;
            break;
        }
    }

    if ((insert_at >= U560_TASK_PROFILE_DIAG_TOP_COUNT) && (count >= U560_TASK_PROFILE_DIAG_TOP_COUNT))
    {
        return;
    }

    if (count < U560_TASK_PROFILE_DIAG_TOP_COUNT)
    {
        count++;
        sample->top_count = count;
    }

    if (insert_at >= count)
    {
        sample->top[count - 1U] = candidate;
        return;
    }

    for (i = count - 1U; i > insert_at; i--)
    {
        sample->top[i] = sample->top[i - 1U];
    }
    sample->top[insert_at] = candidate;
}

static void prvResetBaseline(void)
{
    s_prev_valid = 0U;
    s_prev_task_count = 0U;
    s_prev_total_runtime = 0U;
    memset(s_prev_tasks, 0, sizeof(s_prev_tasks));
}

static void prvResetBatch(void)
{
    memset(&s_pending_batch, 0, sizeof(s_pending_batch));
    s_pending_batch_count = 0U;
    s_task_profile_diag_pending_batch_samples = 0U;
    s_pending_batch.batch_seq = s_pending_batch_seq;
    s_pending_batch.sample_period_ms = U560_TASK_PROFILE_DIAG_SAMPLE_MS;
}

static int prvEmitPendingBatch(void)
{
    uint16_t payload_len;
    int rc;

    if (s_pending_batch_count == 0U)
    {
        return 0;
    }

    s_pending_batch.batch_seq = s_pending_batch_seq++;
    s_pending_batch.sample_period_ms = U560_TASK_PROFILE_DIAG_SAMPLE_MS;
    s_pending_batch.sample_count = s_pending_batch_count;

    payload_len = (uint16_t)(offsetof(usb_diag_task_timing_top_batch_v2_t, samples) +
                             ((size_t)s_pending_batch_count * sizeof(usb_diag_task_timing_top_sample_v2_t)));
    rc = usb_diag_ring_write_tlv(usb_diag_ring_task_timing(),
                                 USB_DIAG_TASK_TIMING_TLV_TOP8_BATCH,
                                 &s_pending_batch,
                                 payload_len);
    if (rc != 0)
    {
        s_task_profile_diag_ring_write_fail++;
        return rc;
    }

    s_task_profile_diag_batches_emitted++;
    s_task_profile_diag_samples_emitted += s_pending_batch_count;
    s_pending_batch_count = 0U;
    s_task_profile_diag_pending_batch_samples = 0U;
    memset(&s_pending_batch.samples, 0, sizeof(s_pending_batch.samples));
    return 0;
}

static void prvPublishSample(void)
{
    UBaseType_t declared_tasks;
    UBaseType_t task_count;
    uint32_t total_runtime;
    uint32_t total_delta;
    usb_diag_task_timing_top_sample_v2_t sample;
    UBaseType_t i;
    int rc;

    s_task_profile_diag_snapshots_taken++;

    declared_tasks = uxTaskGetNumberOfTasks();
    if (declared_tasks > U560_TASK_PROFILE_DIAG_MAX_TASKS)
    {
        s_task_profile_diag_truncated_snapshots++;
    }

    memset(s_curr_tasks, 0, sizeof(s_curr_tasks));
    total_runtime = 0U;
    task_count = uxTaskGetSystemState(s_curr_tasks,
                                      U560_TASK_PROFILE_DIAG_MAX_TASKS,
                                      &total_runtime);
    if (task_count == 0U)
    {
        prvResetBaseline();
        prvResetBatch();
        return;
    }

    if (s_prev_valid == 0U)
    {
        memcpy(s_prev_tasks, s_curr_tasks, task_count * sizeof(TaskStatus_t));
        s_prev_task_count = task_count;
        s_prev_total_runtime = total_runtime;
        s_prev_valid = 1U;
        return;
    }

    total_delta = total_runtime - s_prev_total_runtime;
    if (total_delta == 0U)
    {
        s_task_profile_diag_skipped_no_runtime_delta++;
        memcpy(s_prev_tasks, s_curr_tasks, task_count * sizeof(TaskStatus_t));
        s_prev_task_count = task_count;
        s_prev_total_runtime = total_runtime;
        s_prev_valid = 1U;
        return;
    }

    memset(&sample, 0, sizeof(sample));
    sample.timestamp_ms = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
    sample.runtime_total_delta = total_delta;
    sample.sample_period_ms = U560_TASK_PROFILE_DIAG_SAMPLE_MS;
    sample.total_task_count = (uint8_t)((task_count > 255U) ? 255U : task_count);
    sample.truncated = (declared_tasks > U560_TASK_PROFILE_DIAG_MAX_TASKS) ? 1U : 0U;
    sample.active_sessions = 1U;

    for (i = 0; i < task_count; i++)
    {
        uint32_t runtime_delta = prvTaskRuntimeDelta(&s_curr_tasks[i]);

        prvInsertTopTask(&sample, &s_curr_tasks[i], runtime_delta, total_delta);
    }

    s_task_profile_diag_last_task_count = task_count;
    s_task_profile_diag_last_runtime_total_delta = total_delta;
    if (sample.top_count != 0U)
    {
        s_task_profile_diag_last_top_cpu_permille = sample.top[0].cpu_permille;
        prvCopyTaskName(s_task_profile_diag_last_top_name,
                        sizeof(s_task_profile_diag_last_top_name),
                        prvTaskNameById(sample.top[0].task_id));
    }
    else
    {
        s_task_profile_diag_last_top_cpu_permille = 0U;
        memset(s_task_profile_diag_last_top_name, 0, sizeof(s_task_profile_diag_last_top_name));
    }

    memcpy(s_prev_tasks, s_curr_tasks, task_count * sizeof(TaskStatus_t));
    s_prev_task_count = task_count;
    s_prev_total_runtime = total_runtime;
    s_prev_valid = 1U;

    if (s_pending_batch_count >= U560_TASK_PROFILE_DIAG_BATCH_COUNT)
    {
        (void)prvEmitPendingBatch();
    }
    if (s_pending_batch_count == 0U)
    {
        s_pending_batch.batch_seq = s_pending_batch_seq;
        s_pending_batch.sample_period_ms = U560_TASK_PROFILE_DIAG_SAMPLE_MS;
    }
    s_pending_batch.samples[s_pending_batch_count++] = sample;
    s_task_profile_diag_pending_batch_samples = s_pending_batch_count;
    if (s_pending_batch_count >= U560_TASK_PROFILE_DIAG_BATCH_COUNT)
    {
        rc = prvEmitPendingBatch();
        if (rc == 0)
        {
            usb_diag_ring_request_flush(usb_diag_ring_task_timing());
        }
    }
}

static void prvTaskProfileDiagTask(void *arg)
{
    TickType_t last_wake = xTaskGetTickCount();

    (void)arg;

    for (;;)
    {
        uint32_t enabled;
        uint32_t flush_request;
        uint32_t reset_request;

        taskENTER_CRITICAL();
        enabled = s_task_profile_diag_enabled;
        flush_request = s_task_profile_diag_flush_request;
        reset_request = s_task_profile_diag_reset_request;
        taskEXIT_CRITICAL();

        if ((enabled == 0U) && (flush_request == 0U) && (reset_request == 0U))
        {
            (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            last_wake = xTaskGetTickCount();
            continue;
        }

        if (enabled != 0U)
        {
            vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(U560_TASK_PROFILE_DIAG_SAMPLE_MS));
        }

        taskENTER_CRITICAL();
        enabled = s_task_profile_diag_enabled;
        flush_request = s_task_profile_diag_flush_request;
        s_task_profile_diag_flush_request = 0U;
        reset_request = s_task_profile_diag_reset_request;
        s_task_profile_diag_reset_request = 0U;
        taskEXIT_CRITICAL();

        if (reset_request != 0U)
        {
            prvResetCounters();
            prvResetBatch();
            prvResetBaseline();
            prvResetTaskIdMap();
        }

        if (enabled == 0U)
        {
            if (s_pending_batch_count != 0U)
            {
                if (prvEmitPendingBatch() == 0)
                {
                    usb_diag_ring_request_flush(usb_diag_ring_task_timing());
                }
            }
            else if (flush_request != 0U)
            {
                usb_diag_ring_request_flush(usb_diag_ring_task_timing());
            }
            prvResetBaseline();
            continue;
        }

        if ((s_task_profile_diag_duration_seconds != 0U) &&
            ((uint32_t)last_wake >= s_task_profile_diag_deadline_tick))
        {
            taskENTER_CRITICAL();
            s_task_profile_diag_enabled = 0U;
            s_task_profile_diag_flush_request = 1U;
            s_task_profile_diag_duration_seconds = 0U;
            s_task_profile_diag_deadline_tick = 0U;
            flush_request = 1U;
            taskEXIT_CRITICAL();
            enabled = 0U;
        }

        if (enabled == 0U)
        {
            if (s_pending_batch_count != 0U)
            {
                if (prvEmitPendingBatch() == 0)
                {
                    usb_diag_ring_request_flush(usb_diag_ring_task_timing());
                }
            }
            else if (flush_request != 0U)
            {
                usb_diag_ring_request_flush(usb_diag_ring_task_timing());
            }
            prvResetBaseline();
            continue;
        }

        prvPublishSample();
        if (flush_request != 0U)
        {
            if (s_pending_batch_count != 0U)
            {
                if (prvEmitPendingBatch() == 0)
                {
                    usb_diag_ring_request_flush(usb_diag_ring_task_timing());
                }
            }
            else
            {
                usb_diag_ring_request_flush(usb_diag_ring_task_timing());
            }
        }
    }
}

int u560_task_profile_diag_start(void)
{
    if (s_task_profile_diag_started != 0U)
    {
        return 0;
    }

    s_task_profile_diag_task = (TaskHandle_t)0;
    prvResetCounters();
    prvResetBaseline();
    prvResetBatch();
    prvResetTaskIdMap();

    if (xTaskCreate(prvTaskProfileDiagTask,
                    "task_prof",
                    U560_TASK_PROFILE_DIAG_TASK_STACK,
                    NULL,
                    U560_TASK_PROFILE_DIAG_TASK_PRIO,
                    &s_task_profile_diag_task) != pdPASS)
    {
        return -1;
    }

    s_task_profile_diag_started = 1U;
    return 0;
}

int u560_task_profile_diag_ensure_started(void)
{
    return u560_task_profile_diag_start();
}

void u560_task_profile_diag_set_enabled(int enable)
{
    if ((enable != 0) && (u560_task_profile_diag_ensure_started() != 0))
    {
        return;
    }

    taskENTER_CRITICAL();
    s_task_profile_diag_enabled = (enable != 0) ? 1U : 0U;
    if (enable == 0)
    {
        s_task_profile_diag_flush_request = 1U;
        s_task_profile_diag_duration_seconds = 0U;
        s_task_profile_diag_deadline_tick = 0U;
    }
    taskEXIT_CRITICAL();

    if (enable != 0)
    {
        prvResetBaseline();
        prvResetBatch();
        prvResetTaskIdMap();
    }

    if (s_task_profile_diag_task != (TaskHandle_t)0)
    {
        xTaskNotifyGive(s_task_profile_diag_task);
    }
}

void u560_task_profile_diag_start_for_seconds(uint32_t duration_seconds)
{
    TickType_t now_tick = xTaskGetTickCount();
    uint32_t delta_ticks = prvSecondsToTicks(duration_seconds);

    if (u560_task_profile_diag_ensure_started() != 0)
    {
        return;
    }

    if (duration_seconds == 0U)
    {
        u560_task_profile_diag_set_enabled(1);
        return;
    }

    taskENTER_CRITICAL();
    s_task_profile_diag_enabled = 1U;
    s_task_profile_diag_duration_seconds = duration_seconds;
    s_task_profile_diag_deadline_tick = (uint32_t)now_tick + delta_ticks;
    taskEXIT_CRITICAL();

    prvResetBaseline();
    prvResetBatch();
    prvResetTaskIdMap();

    if (s_task_profile_diag_task != (TaskHandle_t)0)
    {
        xTaskNotifyGive(s_task_profile_diag_task);
    }
}

void u560_task_profile_diag_reset(void)
{
    taskENTER_CRITICAL();
    s_task_profile_diag_reset_request = 1U;
    taskEXIT_CRITICAL();

    if (s_task_profile_diag_task != (TaskHandle_t)0)
    {
        xTaskNotifyGive(s_task_profile_diag_task);
    }
}

void u560_task_profile_diag_flush(void)
{
    taskENTER_CRITICAL();
    s_task_profile_diag_flush_request = 1U;
    taskEXIT_CRITICAL();

    if (s_task_profile_diag_task != (TaskHandle_t)0)
    {
        xTaskNotifyGive(s_task_profile_diag_task);
    }
}

void u560_task_profile_diag_iperf_session_event(int active)
{
    (void)active;
}

void u560_task_profile_diag_get_diag(u560_task_profile_diag_diag_t *diag)
{
    if (diag == NULL)
    {
        return;
    }

    memset(diag, 0, sizeof(*diag));
    diag->started = s_task_profile_diag_started;
    diag->enabled = s_task_profile_diag_enabled;
    diag->sample_period_ms = U560_TASK_PROFILE_DIAG_SAMPLE_MS;
    diag->batch_sample_count = U560_TASK_PROFILE_DIAG_BATCH_COUNT;
    diag->duration_seconds = s_task_profile_diag_duration_seconds;
    diag->remaining_seconds = prvRemainingSeconds(xTaskGetTickCount());
    diag->snapshots_taken = s_task_profile_diag_snapshots_taken;
    diag->samples_emitted = s_task_profile_diag_samples_emitted;
    diag->batches_emitted = s_task_profile_diag_batches_emitted;
    diag->ring_write_fail = s_task_profile_diag_ring_write_fail;
    diag->truncated_snapshots = s_task_profile_diag_truncated_snapshots;
    diag->skipped_no_runtime_delta = s_task_profile_diag_skipped_no_runtime_delta;
    diag->pending_batch_samples = s_task_profile_diag_pending_batch_samples;
    diag->last_task_count = s_task_profile_diag_last_task_count;
    diag->last_runtime_total_delta = s_task_profile_diag_last_runtime_total_delta;
    diag->last_top_cpu_permille = (uint16_t)s_task_profile_diag_last_top_cpu_permille;
    memcpy(diag->last_top_name, s_task_profile_diag_last_top_name, sizeof(diag->last_top_name));
}

void lwiperf_profile_session_event(int active,
                                   int server,
                                   const void *local_addr,
                                   uint16_t local_port,
                                   const void *remote_addr,
                                   uint16_t remote_port)
{
    (void)server;
    (void)local_addr;
    (void)local_port;
    (void)remote_addr;
    (void)remote_port;
    (void)active;
}
