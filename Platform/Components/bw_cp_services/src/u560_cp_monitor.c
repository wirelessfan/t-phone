/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_cp_monitor.c
Description : CP status monitoring and diagnostics.
History:
***************************************************************************/

#include "u560_cp_monitor.h"

#include <ctype.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "basic_io.h"
#include "sys_monitor.h"
#include "u560_vserial.h"
#include "u560_cplog_trace_relay.h"

#define U560_CP_MONITOR_TASK_STACK   3072U
#define U560_CP_MONITOR_TASK_PRIO    7U
#define U560_CP_MONITOR_MAGIC        0x4950u
#define U560_CP_MONITOR_VERSION      0x01u
#define U560_CP_MONITOR_FLAG_CSUM    0x8000u
#define U560_CP_MONITOR_TYPE_ASSERT  0x10u
#define U560_CP_MONITOR_TYPE_PHY_ASSERT 0x11u
#define U560_CP_MONITOR_REASON_SILENT_RESET 0x00000001u
#define U560_CP_MONITOR_MAX_PAYLOAD  2048U
#define U560_CP_MONITOR_STREAM_CAP   4096U
#define U560_CP_MONITOR_EXT_RING_SIZE 512U

#ifndef U560_CP_MONITOR_POLL_FALLBACK_ENABLE
#define U560_CP_MONITOR_POLL_FALLBACK_ENABLE 0
#endif

#ifndef U560_CP_MONITOR_POLL_FALLBACK_MS
#define U560_CP_MONITOR_POLL_FALLBACK_MS 1000U
#endif

typedef struct
{
    uint16_t magic;
    uint8_t version;
    uint8_t type;
    uint16_t flags;
    uint16_t len;
    uint16_t seq;
    uint16_t csum;
} __attribute__((packed)) u560_cp_monitor_ipc_header_t;

typedef struct
{
    uint32_t rtc32k;
    uint32_t reason;
    char text_tail[40];
} __attribute__((packed)) u560_cp_monitor_assert_req_t;

static SemaphoreHandle_t s_cp_monitor_sem = (SemaphoreHandle_t)0;
static TaskHandle_t s_cp_monitor_task = (TaskHandle_t)0;
static uint32_t s_cp_monitor_start_cursor = 0U;
static volatile uint32_t s_cp_monitor_started = 0U;
static volatile uint32_t s_cp_monitor_external_feed = 0U;
static uint8_t s_ext_ring[U560_CP_MONITOR_EXT_RING_SIZE];
static uint32_t s_ext_wr = 0U;
static uint32_t s_ext_rd = 0U;
static volatile uint32_t s_cp_monitor_notify_count = 0U;
static volatile uint32_t s_cp_monitor_wake_count = 0U;
static volatile uint32_t s_cp_monitor_bytes_seen = 0U;
static volatile uint32_t s_cp_monitor_frames_seen = 0U;
static volatile uint32_t s_cp_monitor_assert_seen = 0U;
static volatile uint32_t s_cp_monitor_phy_assert_seen = 0U;
static volatile uint32_t s_cp_monitor_parse_resync = 0U;
static volatile uint32_t s_cp_monitor_bad_csum = 0U;
static volatile uint32_t s_cp_monitor_oversize = 0U;
static volatile uint32_t s_cp_monitor_stream_overflow = 0U;
static volatile uint32_t s_cp_monitor_last_type = 0U;
static volatile uint32_t s_cp_monitor_last_flags = 0U;
static volatile uint32_t s_cp_monitor_last_len = 0U;
static volatile uint32_t s_cp_monitor_last_seq = 0U;
static volatile uint32_t s_cp_monitor_last_rtc32k = 0U;
static volatile uint32_t s_cp_monitor_last_reason = 0U;
static volatile uint32_t s_cp_monitor_last_silent_reset = 0U;
static char s_cp_monitor_last_text_tail[41];

static uint16_t prvReadLe16(const uint8_t *p)
{
    return (uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8);
}

static uint16_t prvCalcCsum16(const uint8_t *header10, const uint8_t *payload, uint16_t payload_len)
{
    uint32_t sum = 0U;
    uint32_t i;

    for (i = 0U; i < 10U; i++)
    {
        sum += header10[i];
    }
    for (i = 0U; i < payload_len; i++)
    {
        sum += payload[i];
    }
    return (uint16_t)(sum & 0xffffU);
}

static void prvSanitizeTextTail(char *dst, const char *src40)
{
    uint32_t i;

    for (i = 0U; i < 40U; i++)
    {
        unsigned char ch = (unsigned char)src40[i];

        if (ch == '\0')
        {
            break;
        }
        dst[i] = (char)(isprint((int)ch) ? ch : '.');
    }
    dst[i] = '\0';
}

static void prvRecordAssertPayload(uint8_t type, uint16_t flags, uint16_t len, uint16_t seq, const uint8_t *payload)
{
    const u560_cp_monitor_assert_req_t *req = (const u560_cp_monitor_assert_req_t *)payload;
    char tail[41];

    s_cp_monitor_last_type = (uint32_t)type;
    s_cp_monitor_last_flags = (uint32_t)flags;
    s_cp_monitor_last_len = (uint32_t)len;
    s_cp_monitor_last_seq = (uint32_t)seq;
    s_cp_monitor_last_rtc32k = req->rtc32k;
    s_cp_monitor_last_reason = req->reason;
    s_cp_monitor_last_silent_reset = ((req->reason & U560_CP_MONITOR_REASON_SILENT_RESET) != 0U) ? 1U : 0U;
    prvSanitizeTextTail(tail, req->text_tail);
    memcpy(s_cp_monitor_last_text_tail, tail, sizeof(s_cp_monitor_last_text_tail));

    if (type == U560_CP_MONITOR_TYPE_ASSERT)
    {
        s_cp_monitor_assert_seen++;
    }
    else if (type == U560_CP_MONITOR_TYPE_PHY_ASSERT)
    {
        s_cp_monitor_phy_assert_seen++;
    }

    io_printf("u560 cpmon: type=0x%02x seq=%u rtc32k=0x%08lx reason=0x%08lx silent_reset=%lu tail=\"%s\"\r\n",
              (unsigned int)type,
              (unsigned int)seq,
              (unsigned long)req->rtc32k,
              (unsigned long)req->reason,
              (unsigned long)s_cp_monitor_last_silent_reset,
              s_cp_monitor_last_text_tail);

    u560_cplog_trace_relay_cache_assert_version();

    if (sys_monitor_modem_crash_recovery_enabled() != 0)
    {
        int ret;

        while (u560_cplog_trace_relay_wait_assert_saved(3000u) != 0)
        {
            /* Reboot would destroy the only retained capture. Keep the
             * console available to recover storage and let cp_dump retry. */
            io_printf("u560 cpmon: CP assert save pending; defer recovery reboot\r\n");
            if (sys_monitor_modem_crash_recovery_enabled() == 0) return;
            vTaskDelay(pdMS_TO_TICKS(1000u));
        }
        io_printf("u560 cpmon: modem crash recovery -> system reboot\r\n");
        ret = sys_monitor_silent_reboot();
        if (ret != 0)
        {
            io_printf("u560 cpmon: reset request failed ret=%ld\r\n", (long)ret);
        }
    }
}

static void prvProcessFrame(uint8_t type, uint16_t flags, uint16_t len, uint16_t seq, const uint8_t *payload)
{
    s_cp_monitor_frames_seen++;

    if ((type == U560_CP_MONITOR_TYPE_ASSERT || type == U560_CP_MONITOR_TYPE_PHY_ASSERT) &&
        (len >= sizeof(u560_cp_monitor_assert_req_t)))
    {
        prvRecordAssertPayload(type, flags, len, seq, payload);
    }
}

static void prvProcessStream(uint8_t *stream, size_t *stream_len)
{
    while (*stream_len >= sizeof(u560_cp_monitor_ipc_header_t))
    {
        u560_cp_monitor_ipc_header_t hdr;
        uint16_t magic;
        uint16_t flags;
        uint16_t len;
        uint16_t seq;
        uint16_t csum;
        size_t frame_len;

        memcpy(&hdr, stream, sizeof(hdr));
        magic = prvReadLe16((const uint8_t *)&hdr.magic);
        flags = prvReadLe16((const uint8_t *)&hdr.flags);
        len = prvReadLe16((const uint8_t *)&hdr.len);
        seq = prvReadLe16((const uint8_t *)&hdr.seq);
        csum = prvReadLe16((const uint8_t *)&hdr.csum);

        if (magic != U560_CP_MONITOR_MAGIC)
        {
            memmove(stream, stream + 1, *stream_len - 1U);
            (*stream_len)--;
            s_cp_monitor_parse_resync++;
            continue;
        }

        if (hdr.version != U560_CP_MONITOR_VERSION)
        {
            memmove(stream, stream + 1, *stream_len - 1U);
            (*stream_len)--;
            s_cp_monitor_parse_resync++;
            continue;
        }

        if (len > U560_CP_MONITOR_MAX_PAYLOAD)
        {
            memmove(stream, stream + 2, *stream_len - 2U);
            (*stream_len) -= 2U;
            s_cp_monitor_oversize++;
            continue;
        }

        frame_len = sizeof(hdr) + (size_t)len;
        if (*stream_len < frame_len)
        {
            return;
        }

        if ((flags & U560_CP_MONITOR_FLAG_CSUM) != 0U)
        {
            if ((csum != 0U) && (prvCalcCsum16(stream, stream + sizeof(hdr), len) != csum))
            {
                memmove(stream, stream + 1, *stream_len - 1U);
                (*stream_len)--;
                s_cp_monitor_bad_csum++;
                continue;
            }
        }

        prvProcessFrame(hdr.type, flags, len, seq, stream + sizeof(hdr));
        memmove(stream, stream + frame_len, *stream_len - frame_len);
        *stream_len -= frame_len;
    }
}

static int prvExtRingRead(uint8_t *dst, size_t max_len)
{
    uint32_t avail;
    uint32_t rd;
    uint32_t wr;
    size_t   chunk;
    size_t   i;

    if ((dst == NULL) || (max_len == 0U))
    {
        return 0;
    }

    taskENTER_CRITICAL();
    wr = s_ext_wr;
    rd = s_ext_rd;
    avail = (wr - rd) & (U560_CP_MONITOR_EXT_RING_SIZE - 1U);
    chunk = (avail < (uint32_t)max_len) ? (size_t)avail : max_len;
    for (i = 0U; i < chunk; i++)
    {
        dst[i] = s_ext_ring[rd];
        rd = (rd + 1U) & (U560_CP_MONITOR_EXT_RING_SIZE - 1U);
    }
    s_ext_rd = rd;
    taskEXIT_CRITICAL();
    return (int)chunk;
}

static BaseType_t prvAuxRxNotify(int line_id, void *arg)
{
    BaseType_t higher_priority_task_woken = pdFALSE;

    (void)line_id;
    (void)arg;

    s_cp_monitor_notify_count++;
    if (s_cp_monitor_sem != (SemaphoreHandle_t)0)
    {
        (void)xSemaphoreGiveFromISR(s_cp_monitor_sem, &higher_priority_task_woken);
    }
    return higher_priority_task_woken;
}

static void prvCpMonitorTask(void *arg)
{
    uint32_t cursor = s_cp_monitor_start_cursor;
    uint32_t last_ext_mode = s_cp_monitor_external_feed;
    uint8_t read_buf[128];
    uint8_t stream[U560_CP_MONITOR_STREAM_CAP];
    size_t stream_len = 0U;
#if (U560_CP_MONITOR_POLL_FALLBACK_ENABLE != 0)
    const TickType_t wait_ticks = pdMS_TO_TICKS(U560_CP_MONITOR_POLL_FALLBACK_MS);
#else
    const TickType_t wait_ticks = portMAX_DELAY;
#endif

    (void)arg;

    for (;;)
    {
        int nread;
        uint32_t ext_mode;

        if (xSemaphoreTake(s_cp_monitor_sem, wait_ticks) == pdTRUE)
        {
            s_cp_monitor_wake_count++;
        }

        ext_mode = s_cp_monitor_external_feed;
        if (ext_mode != last_ext_mode)
        {
            stream_len = 0U;
            last_ext_mode = ext_mode;
        }

        for (;;)
        {
            if (s_cp_monitor_external_feed != 0U)
            {
                nread = prvExtRingRead(read_buf, sizeof(read_buf));
            }
            else
            {
                nread = u560_vserial_tap_read(U560_VSERIAL_LINE_AUX, &cursor, read_buf, sizeof(read_buf));
            }
            if (nread <= 0)
            {
                break;
            }

            s_cp_monitor_bytes_seen += (uint32_t)nread;
            if (stream_len + (size_t)nread > sizeof(stream))
            {
                stream_len = 0U;
                s_cp_monitor_stream_overflow++;
            }

            memcpy(stream + stream_len, read_buf, (size_t)nread);
            stream_len += (size_t)nread;
            prvProcessStream(stream, &stream_len);
        }
    }
}

int u560_cp_monitor_set_external_feed(int enable)
{
    int rc = 0;

    s_cp_monitor_external_feed = (enable != 0) ? 1U : 0U;
    if (enable != 0)
    {
        (void)u560_vserial_register_rx_notify(U560_VSERIAL_LINE_AUX, NULL, NULL);
    }
    else if (s_cp_monitor_started != 0U)
    {
        (void)u560_vserial_tap_seek_tail(U560_VSERIAL_LINE_AUX, &s_cp_monitor_start_cursor);
        rc = u560_vserial_register_rx_notify(U560_VSERIAL_LINE_AUX, prvAuxRxNotify, NULL);
    }
    return rc;
}

int u560_cp_monitor_feed_bytes(const uint8_t *data, size_t len)
{
    uint32_t wr;
    uint32_t rd;
    uint32_t free_space;
    size_t   i;

    if ((data == NULL) || (len == 0U) || (len >= U560_CP_MONITOR_EXT_RING_SIZE))
    {
        return -1;
    }

    taskENTER_CRITICAL();
    wr = s_ext_wr;
    rd = s_ext_rd;
    free_space = (U560_CP_MONITOR_EXT_RING_SIZE - 1U) - ((wr - rd) & (U560_CP_MONITOR_EXT_RING_SIZE - 1U));
    if (len > (size_t)free_space)
    {
        taskEXIT_CRITICAL();
        return -2;
    }
    for (i = 0U; i < len; i++)
    {
        s_ext_ring[wr] = data[i];
        wr = (wr + 1U) & (U560_CP_MONITOR_EXT_RING_SIZE - 1U);
    }
    s_ext_wr = wr;
    s_cp_monitor_notify_count++;
    taskEXIT_CRITICAL();

    if (s_cp_monitor_sem != (SemaphoreHandle_t)0)
    {
        (void)xSemaphoreGive(s_cp_monitor_sem);
    }
    return 0;
}

int u560_cp_monitor_start(void)
{
    if (s_cp_monitor_started != 0U)
    {
        return 0;
    }

    s_cp_monitor_sem = xSemaphoreCreateBinary();
    if (s_cp_monitor_sem == (SemaphoreHandle_t)0)
    {
        return -1;
    }

    if (s_cp_monitor_external_feed == 0U)
    {
        if (u560_vserial_tap_seek_tail(U560_VSERIAL_LINE_AUX, &s_cp_monitor_start_cursor) != 0)
        {
            return -2;
        }

        if (u560_vserial_register_rx_notify(U560_VSERIAL_LINE_AUX, prvAuxRxNotify, NULL) != 0)
        {
            return -3;
        }
    }

    if (xTaskCreate(prvCpMonitorTask,
                    "cp_monitor",
                    U560_CP_MONITOR_TASK_STACK,
                    NULL,
                    U560_CP_MONITOR_TASK_PRIO,
                    &s_cp_monitor_task) != pdPASS)
    {
        return -4;
    }

    s_cp_monitor_started = 1U;
    if ((s_cp_monitor_external_feed != 0U) && (s_ext_wr != s_ext_rd))
    {
        (void)xSemaphoreGive(s_cp_monitor_sem);
    }
    return 0;
}

void u560_cp_monitor_get_diag(u560_cp_monitor_diag_t *diag)
{
    if (diag == NULL)
    {
        return;
    }

    memset(diag, 0, sizeof(*diag));
    diag->started = s_cp_monitor_started;
    diag->notify_count = s_cp_monitor_notify_count;
    diag->wake_count = s_cp_monitor_wake_count;
    diag->bytes_seen = s_cp_monitor_bytes_seen;
    diag->frames_seen = s_cp_monitor_frames_seen;
    diag->assert_seen = s_cp_monitor_assert_seen;
    diag->phy_assert_seen = s_cp_monitor_phy_assert_seen;
    diag->parse_resync = s_cp_monitor_parse_resync;
    diag->bad_csum = s_cp_monitor_bad_csum;
    diag->oversize = s_cp_monitor_oversize;
    diag->stream_overflow = s_cp_monitor_stream_overflow;
    diag->last_type = s_cp_monitor_last_type;
    diag->last_flags = s_cp_monitor_last_flags;
    diag->last_len = s_cp_monitor_last_len;
    diag->last_seq = s_cp_monitor_last_seq;
    diag->last_rtc32k = s_cp_monitor_last_rtc32k;
    diag->last_reason = s_cp_monitor_last_reason;
    diag->last_silent_reset = s_cp_monitor_last_silent_reset;
    memcpy(diag->last_text_tail, s_cp_monitor_last_text_tail, sizeof(diag->last_text_tail));
}
