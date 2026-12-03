/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : msg_wifi_sdio.c
Description : Wi-Fi SDIO diagnostic messages.
History:
***************************************************************************/

#include "ap_diag/msg_wifi_sdio.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "glo_timer.h"
#include "ap_diag/log_src_filter.h"
#include "ap_diag/pools.h"
#include "usb_diag.h"
#include "usb_diag_protocol.h"

/* Default OFF: SDIO hot path (CMD52/CMD53) must not pay diag cost unless
 * explicitly enabled for capture (u560_sdio_trace_set_enabled / host tool). */
static volatile uint32_t s_wifi_sdio_trace_enabled = 0U;
static uint32_t s_wifi_sdio_trace_seq;

#define AP_DIAG_MSG_WIFI_SDIO_SCHEMA_V1 1U
#define AP_DIAG_MSG_WIFI_SDIO_SCHEMA_V2 2U
#define AP_DIAG_MSG_WIFI_SDIO_FLUSH_THRESHOLD 1024U
#define AP_DIAG_WIFI_SDIO_PENDING_COUNT 4U
#define AP_DIAG_WIFI_SDIO_PENDING_NONE AP_DIAG_WIFI_SDIO_PENDING_COUNT

typedef struct
{
    uint32_t valid;
    uint16_t event_id;
    uint16_t flags;
    uint32_t arg0;
    uint32_t arg1;
    uint32_t arg2;
    uint32_t timestamp_ms;
    GTime timestamp_cnt;
} ap_diag_wifi_sdio_pending_t;

static ap_diag_wifi_sdio_pending_t s_wifi_sdio_pending[AP_DIAG_WIFI_SDIO_PENDING_COUNT];
static uint32_t s_wifi_sdio_suppress_done[AP_DIAG_WIFI_SDIO_PENDING_COUNT];

static uint32_t ap_diag_wifi_sdio_pending_index(uint16_t event_id)
{
    switch (event_id)
    {
        case AP_DIAG_WIFI_SDIO_EVT_CMD52_BEGIN:
        case AP_DIAG_WIFI_SDIO_EVT_CMD52_DONE:
            return 0U;

        case AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_BEGIN:
        case AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_DONE:
            return 1U;

        case AP_DIAG_WIFI_SDIO_EVT_CMD53_BEGIN:
        case AP_DIAG_WIFI_SDIO_EVT_CMD53_DONE:
        case AP_DIAG_WIFI_SDIO_EVT_CMD53_CMD_FAIL:
        case AP_DIAG_WIFI_SDIO_EVT_CMD53_XFER_FAIL:
            return 2U;

        case AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_SG_BEGIN:
        case AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_SG_DONE:
            return 3U;

        default:
            return AP_DIAG_WIFI_SDIO_PENDING_NONE;
    }
}

static uint32_t ap_diag_wifi_sdio_is_begin_event(uint16_t event_id)
{
    return ((event_id == AP_DIAG_WIFI_SDIO_EVT_CMD52_BEGIN) ||
            (event_id == AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_BEGIN) ||
            (event_id == AP_DIAG_WIFI_SDIO_EVT_CMD53_BEGIN) ||
            (event_id == AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_SG_BEGIN)) ? 1U : 0U;
}

static uint32_t ap_diag_wifi_sdio_is_cmd53_fail_event(uint16_t event_id)
{
    return ((event_id == AP_DIAG_WIFI_SDIO_EVT_CMD53_CMD_FAIL) ||
            (event_id == AP_DIAG_WIFI_SDIO_EVT_CMD53_XFER_FAIL)) ? 1U : 0U;
}

static uint32_t ap_diag_wifi_sdio_is_suppressed_done(uint16_t event_id, uint32_t pending_index)
{
    return ((event_id == AP_DIAG_WIFI_SDIO_EVT_CMD53_DONE) &&
            (pending_index < AP_DIAG_WIFI_SDIO_PENDING_COUNT) &&
            (s_wifi_sdio_suppress_done[pending_index] != 0U)) ? 1U : 0U;
}

static int ap_diag_msg_write_blob(ap_diag_pagebuf_t *pagebuf,
                                  const ap_diag_page_meta_t *meta,
                                  const void *blob,
                                  uint32_t blob_len)
{
    uint8_t *dst;

    if ((pagebuf == NULL) || ((blob == NULL) && (blob_len != 0U)))
    {
        return -1;
    }

    dst = ap_diag_pagebuf_reserve_ex(pagebuf, meta, blob_len);
    if (dst == NULL)
    {
        return -2;
    }

    if (blob_len != 0U)
    {
        memcpy(dst, blob, blob_len);
    }

    return ap_diag_pagebuf_commit(pagebuf, blob_len);
}

int ap_diag_msg_wifi_sdio_emit(ap_diag_pagebuf_t *pagebuf, const ap_diag_wifi_sdio_msg_t *msg)
{
    ap_diag_page_meta_t meta = ap_diag_msg_page_meta(AP_DIAG_MSG_KIND_WIFI_SDIO,
                                                     AP_DIAG_MSG_WIFI_SDIO_SCHEMA_V1,
                                                     USB_DIAG_V1_OBJ_WIFI,
                                                     USB_DIAG_V1_FLAG_NONE);

    return ap_diag_msg_write_blob(pagebuf, &meta, msg, (uint32_t)sizeof(*msg));
}

static int ap_diag_msg_wifi_sdio_emit_v2(ap_diag_pagebuf_t *pagebuf,
                                         const ap_diag_wifi_sdio_msg_v2_t *msg)
{
    ap_diag_page_meta_t meta = ap_diag_msg_page_meta(AP_DIAG_MSG_KIND_WIFI_SDIO,
                                                     AP_DIAG_MSG_WIFI_SDIO_SCHEMA_V2,
                                                     USB_DIAG_V1_OBJ_WIFI,
                                                     USB_DIAG_V1_FLAG_NONE);

    meta.frame_version = 2U;
    return ap_diag_msg_write_blob(pagebuf, &meta, msg, (uint32_t)sizeof(*msg));
}

int ap_diag_msg_wifi_sdio_trace(uint16_t event_id,
                                uint16_t flags,
                                uint32_t arg0,
                                uint32_t arg1,
                                uint32_t arg2)
{
    ap_diag_pagebuf_t *pagebuf;
    ap_diag_wifi_sdio_msg_v2_t msg;
    ap_diag_wifi_sdio_pending_t *pending = NULL;
    GTime now = 0U;
    uint32_t now_ms;
    uint32_t pending_index;
    int rc;
    uint32_t ready_after = 0U;
    int should_kick = 0;

    if ((s_wifi_sdio_trace_enabled == 0U) ||
        (ap_diag_log_src_filter_sdio_event_enabled(event_id, flags) == 0U))
    {
        return 0;
    }

    ap_diag_pools_init();
    pagebuf = ap_diag_pool_cps_msg();
    if (pagebuf == NULL)
    {
        return -1;
    }

    GTime_GetTime(&now);
    now_ms = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
    pending_index = ap_diag_wifi_sdio_pending_index(event_id);

    taskENTER_CRITICAL();
    if ((pending_index < AP_DIAG_WIFI_SDIO_PENDING_COUNT) &&
        (ap_diag_wifi_sdio_is_begin_event(event_id) != 0U))
    {
        pending = &s_wifi_sdio_pending[pending_index];
        pending->valid = 1U;
        pending->event_id = event_id;
        pending->flags = flags;
        pending->arg0 = arg0;
        pending->arg1 = arg1;
        pending->arg2 = arg2;
        pending->timestamp_ms = now_ms;
        pending->timestamp_cnt = now;
        s_wifi_sdio_suppress_done[pending_index] = 0U;
        rc = 0;
    }
    else if (ap_diag_wifi_sdio_is_suppressed_done(event_id, pending_index) != 0U)
    {
        s_wifi_sdio_suppress_done[pending_index] = 0U;
        rc = 0;
    }
    else
    {
        if ((pending_index < AP_DIAG_WIFI_SDIO_PENDING_COUNT) &&
            (s_wifi_sdio_pending[pending_index].valid != 0U))
        {
            pending = &s_wifi_sdio_pending[pending_index];
            msg.begin_timestamp_ms = pending->timestamp_ms;
            msg.begin_timestamp_cnt_lo = (uint32_t)pending->timestamp_cnt;
            msg.begin_timestamp_cnt_hi = (uint32_t)(pending->timestamp_cnt >> 32);
            msg.flags = (uint16_t)(flags | pending->flags);
            msg.arg0 = pending->arg0;
            msg.arg1 = pending->arg1;
            msg.begin_arg2 = pending->arg2;
            pending->valid = 0U;
        }
        else
        {
            msg.begin_timestamp_ms = now_ms;
            msg.begin_timestamp_cnt_lo = (uint32_t)now;
            msg.begin_timestamp_cnt_hi = (uint32_t)(now >> 32);
            msg.flags = flags;
            msg.arg0 = arg0;
            msg.arg1 = arg1;
            msg.begin_arg2 = arg2;
        }

        msg.end_timestamp_ms = now_ms;
        msg.end_timestamp_cnt_lo = (uint32_t)now;
        msg.end_timestamp_cnt_hi = (uint32_t)(now >> 32);
        msg.seq = ++s_wifi_sdio_trace_seq;
        msg.event_id = event_id;
        msg.end_arg2 = arg2;

        rc = ap_diag_msg_wifi_sdio_emit_v2(pagebuf, &msg);
        if ((rc == 0) &&
            (ap_diag_pagebuf_current_used(pagebuf) >= AP_DIAG_MSG_WIFI_SDIO_FLUSH_THRESHOLD))
        {
            (void)ap_diag_pagebuf_seal(pagebuf);
        }

        if ((rc == 0) &&
            (pending_index < AP_DIAG_WIFI_SDIO_PENDING_COUNT) &&
            (ap_diag_wifi_sdio_is_cmd53_fail_event(event_id) != 0U))
        {
            s_wifi_sdio_suppress_done[pending_index] = 1U;
        }

        ready_after = ap_diag_pagebuf_ready_count(pagebuf);
        if ((rc == 0) && (ready_after != 0U))
        {
            should_kick = 1;
        }
    }
    taskEXIT_CRITICAL();

    if (should_kick != 0)
    {
        usb_diag_kick();
    }

    return rc;
}

void ap_diag_msg_wifi_sdio_trace_set_enabled(uint32_t enabled)
{
    s_wifi_sdio_trace_enabled = (enabled != 0U) ? 1U : 0U;
}

uint32_t ap_diag_msg_wifi_sdio_trace_enabled(void)
{
    return (s_wifi_sdio_trace_enabled != 0U) ? 1U : 0U;
}
