/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : scheduler.c
Description : Scheduling of AP diagnostic USB transfers.
History:
***************************************************************************/

#include "ap_diag/scheduler.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "ap_diag/log_backend.h"
#include "ap_diag/pagebuf.h"
#include "ap_diag/pools.h"
#include "usb_cdc_handle.h"
#include "usb_diag.h"
#include "usb_diag_ring.h"

#define AP_DIAG_SCHEDULER_MSG_IDLE_FLUSH_MS 500U

static ap_diag_scheduler_bulk_producer_t s_bulk_producer;
static void *s_bulk_producer_arg;

typedef struct
{
    uint32_t active;
    uint32_t request_id;
    uint32_t page_count;
    uint32_t payload_bytes;
    uint32_t last_page_seq;
} ap_diag_aplog_fetch_state_t;

static ap_diag_aplog_fetch_state_t s_aplog_fetch;

static int ap_diag_scheduler_transport_ready(void)
{
    if (u560_usb_transport_ready() == 0)
    {
        return 0;
    }

    return (UsbHandleInfo.xUsbInitState == USB_INIT_DONE) ? 1 : 0;
}

static int ap_diag_scheduler_send_view(const ap_diag_page_view_t *view,
                                       const uint8_t *payload,
                                       uint32_t payload_len)
{
    int rc;

    if ((view == NULL) || (payload == NULL) || (payload_len == 0U))
    {
        return -1;
    }

    /* usb_diag_send_* performs cache clean immediately before DMA submit. */
    if (view->frame_version >= 2U)
    {
        rc = usb_diag_send_frame_v2((uint8_t)view->frame_type,
                                    view->object,
                                    view->schema,
                                    payload,
                                    payload_len);
    }
    else if ((view->session_id != 0U) || (view->frame_seq != 0U))
    {
        rc = usb_diag_send_frame_ex((uint8_t)view->frame_type,
                                    view->object,
                                    view->schema,
                                    view->frame_flags,
                                    view->session_id,
                                    view->frame_seq,
                                    payload,
                                    payload_len);
    }
    else
    {
        rc = usb_diag_send_frame((uint8_t)view->frame_type,
                                 view->object,
                                 view->schema,
                                 view->frame_flags,
                                 payload,
                                 payload_len);
    }

    return rc;
}

static int ap_diag_scheduler_send_aplog_view(ap_diag_pagebuf_t *pagebuf,
                                             const ap_diag_page_view_t *view,
                                             const uint8_t *payload,
                                             uint32_t payload_len,
                                             uint16_t extra_flags)
{
    uint8_t *frame;

    if ((pagebuf == NULL) || (view == NULL) || (payload == NULL) || (payload_len == 0U))
    {
        return -1;
    }

    if (view->frame_version < 2U)
    {
        frame = ap_diag_pagebuf_payload_prepend(pagebuf, payload, USB_DIAG_V1_PAGE_HEADER_LEN);
        if (frame != NULL)
        {
            /* APLog payload stays in its page; only the reserved prefix is filled. */
            if ((view->session_id != 0U) || (view->frame_seq != 0U))
            {
                return usb_diag_send_frame_ex_inplace((uint8_t)view->frame_type,
                                                       view->object,
                                                       view->schema,
                                                       (uint16_t)(view->frame_flags | extra_flags),
                                                       view->session_id,
                                                       view->frame_seq,
                                                       frame,
                                                       payload_len);
            }

            return usb_diag_send_frame_inplace((uint8_t)view->frame_type,
                                                view->object,
                                                view->schema,
                                                (uint16_t)(view->frame_flags | extra_flags),
                                                frame,
                                                payload_len);
        }
    }

    /* Non-v1 or pools without headroom retain the generic safe path. */
    return ap_diag_scheduler_send_view(view, payload, payload_len);
}

static int ap_diag_scheduler_service_aplog_fetch(void)
{
    ap_diag_pagebuf_t *pagebuf;
    const ap_diag_page_view_t *view;
    const uint8_t *payload;
    uint32_t payload_len;
    int rc;

    if (s_aplog_fetch.active == 0U)
    {
        return 0;
    }

    pagebuf = ap_diag_pool_ap_log();
    taskENTER_CRITICAL();
    rc = ap_diag_pagebuf_peek_ready_after_seq(pagebuf,
                                              s_aplog_fetch.last_page_seq,
                                              &view,
                                              &payload,
                                              &payload_len);
    taskEXIT_CRITICAL();

    if ((rc == 0) && (view != NULL) && (payload != NULL) && (payload_len != 0U))
    {
        rc = ap_diag_scheduler_send_aplog_view(pagebuf,
                                               view,
                                               payload,
                                               payload_len,
                                               USB_DIAG_V1_FLAG_APLOG_FETCH);
        if (rc != 0)
        {
            ap_diag_log_backend_note_usb_send_failed(rc);
            return 0;
        }

        taskENTER_CRITICAL();
        s_aplog_fetch.last_page_seq = view->seq;
        s_aplog_fetch.page_count++;
        s_aplog_fetch.payload_bytes += payload_len;
        taskEXIT_CRITICAL();
        return 1;
    }

    {
        ap_diag_log_backend_stats_t stats;
        usb_diag_aplog_fetch_rsp_v1_t response;

        ap_diag_log_backend_get_stats(&stats);
        response.command = USB_DIAG_APLOG_FETCH_RSP_DONE;
        response.request_id = s_aplog_fetch.request_id;
        response.page_count = s_aplog_fetch.page_count;
        response.payload_bytes = s_aplog_fetch.payload_bytes;
        response.drop_entries = stats.drop_entries;
        rc = usb_diag_send_frame(USB_DIAG_V1_TYPE_ACK,
                                 USB_DIAG_V1_OBJ_CONTROL,
                                 USB_DIAG_CTRL_APLOG_FETCH_SCHEMA_V1,
                                 USB_DIAG_V1_FLAG_RESPONSE,
                                 &response,
                                 sizeof(response));
        if (rc == 0)
        {
            memset(&s_aplog_fetch, 0, sizeof(s_aplog_fetch));
            ap_diag_log_backend_set_fetch_active(0U);
            return 1;
        }
    }

    return 0;
}

static void ap_diag_scheduler_seal_idle_pagebuf(ap_diag_pagebuf_t *pagebuf)
{
    if ((ap_diag_pagebuf_current_used(pagebuf) != 0U) &&
        (ap_diag_pagebuf_current_age_ms(pagebuf) >= AP_DIAG_SCHEDULER_MSG_IDLE_FLUSH_MS))
    {
        (void)ap_diag_pagebuf_seal(pagebuf);
    }
}

static int ap_diag_scheduler_service_pagebuf(ap_diag_pagebuf_t *pagebuf)
{
    const ap_diag_page_view_t *view;
    const uint8_t *payload;
    uint32_t payload_len;
    int rc;

    if (pagebuf == NULL)
    {
        return 0;
    }

    taskENTER_CRITICAL();
    ap_diag_scheduler_seal_idle_pagebuf(pagebuf);
    rc = ap_diag_pagebuf_peek_ready(pagebuf, &view, &payload, &payload_len);
    taskEXIT_CRITICAL();

    if ((rc != 0) || (view == NULL) || (payload == NULL) || (payload_len == 0U))
    {
        return 0;
    }

    rc = ap_diag_scheduler_send_view(view, payload, payload_len);
    if (rc != 0)
    {
        return 0;
    }

    taskENTER_CRITICAL();
    ap_diag_pagebuf_pop_ready(pagebuf);
    taskEXIT_CRITICAL();
    return 1;
}

static int ap_diag_scheduler_service_aplog(void)
{
    ap_diag_pagebuf_t *pagebuf;
    const ap_diag_page_view_t *view;
    const uint8_t *payload;
    uint32_t payload_len;
    uint32_t sent_end;
    uint32_t attached;
    uint32_t page_seq;
    uint32_t ready_pages;
    int rc;

    pagebuf = ap_diag_pool_ap_log();
    if (pagebuf == NULL)
    {
        return 0;
    }

    taskENTER_CRITICAL();
    if (ap_diag_log_backend_usb_runtime_enabled() == 0U)
    {
        taskEXIT_CRITICAL();
        return 0;
    }

    attached = usb_diag_aplog_host_attached();
    ready_pages = ap_diag_pagebuf_ready_count(pagebuf);
    rc = ap_diag_pagebuf_peek_unsent(pagebuf, attached,
                                     &view,
                                     &payload,
                                     &payload_len,
                                     &sent_end);
    page_seq = (view != NULL) ? view->seq : 0U;
    taskEXIT_CRITICAL();
    ap_diag_log_backend_note_ready_pages(ready_pages);

    if ((rc != 0) || (view == NULL) || (payload == NULL) || (payload_len == 0U))
    {
        return 0;
    }

    rc = ap_diag_scheduler_send_aplog_view(pagebuf, view, payload, payload_len, 0U);
    if (rc != 0)
    {
        ap_diag_log_backend_note_usb_send_failed(rc);
        return 0;
    }

    ap_diag_log_backend_note_usb_sent(payload,
                                      payload_len,
                                      payload_len + ((view->frame_version >= 2U)
                                                         ? USB_DIAG_V2_HEADER_LEN
                                                         : USB_DIAG_V1_PAGE_HEADER_LEN));

    taskENTER_CRITICAL();
    (void)ap_diag_pagebuf_mark_sent(pagebuf, attached, page_seq, sent_end);
    taskEXIT_CRITICAL();
    return 1;
}

static int ap_diag_scheduler_service_bulk(void)
{
    usb_diag_ring_t *ring;
    const ap_diag_page_view_t *view;
    const uint8_t *payload;
    uint32_t payload_len;
    int rc;

    ring = usb_diag_ring_peek_task_timing();
    if (ring == NULL)
    {
        return 0;
    }

    taskENTER_CRITICAL();
    (void)ap_diag_pagebuf_seal(ring->pagebuf);
    rc = ap_diag_pagebuf_peek_ready(ring->pagebuf, &view, &payload, &payload_len);
    taskEXIT_CRITICAL();

    if ((rc != 0) || (view == NULL) || (payload == NULL) || (payload_len == 0U))
    {
        return 0;
    }

    rc = ap_diag_scheduler_send_view(view, payload, payload_len);
    if (rc != 0)
    {
        return 0;
    }

    usb_diag_ring_consume_task_timing();
    return 1;
}

void ap_diag_scheduler_init(void)
{
    memset(&s_aplog_fetch, 0, sizeof(s_aplog_fetch));
    ap_diag_pools_init();
    ap_diag_log_backend_init();
    usb_diag_ring_init_all();
}

int ap_diag_scheduler_start_aplog_fetch(uint32_t request_id)
{
    ap_diag_pagebuf_t *pagebuf;

    if (request_id == 0U)
    {
        return -1;
    }

    taskENTER_CRITICAL();
    if (s_aplog_fetch.active != 0U)
    {
        int result = (s_aplog_fetch.request_id == request_id) ? 0 : -2;
        taskEXIT_CRITICAL();
        return result;
    }
    s_aplog_fetch.active = 1U;
    s_aplog_fetch.request_id = request_id;
    s_aplog_fetch.page_count = 0U;
    s_aplog_fetch.payload_bytes = 0U;
    s_aplog_fetch.last_page_seq = 0U;
    ap_diag_log_backend_set_fetch_active(1U);
    pagebuf = ap_diag_pool_ap_log();
    if (pagebuf != NULL)
    {
        (void)ap_diag_pagebuf_seal(pagebuf);
    }
    taskEXIT_CRITICAL();

    usb_diag_kick();
    return 0;
}

void ap_diag_scheduler_cancel_aplog_fetch(void)
{
    /* USB disconnect can arrive from interrupt context. Aligned word stores
     * cancel the task-owned state without using task critical primitives. */
    s_aplog_fetch.active = 0U;
    s_aplog_fetch.request_id = 0U;
    s_aplog_fetch.page_count = 0U;
    s_aplog_fetch.payload_bytes = 0U;
    s_aplog_fetch.last_page_seq = 0U;
    ap_diag_log_backend_set_fetch_active(0U);
}

uint32_t ap_diag_scheduler_aplog_fetch_active(void)
{
    return (s_aplog_fetch.active != 0U) ? 1U : 0U;
}

int ap_diag_scheduler_register_bulk_producer(ap_diag_scheduler_bulk_producer_t producer,
                                             void *arg)
{
    int rc = 0;

    taskENTER_CRITICAL();
    if ((s_bulk_producer != NULL) && (s_bulk_producer != producer))
    {
        rc = -1;
    }
    else
    {
        s_bulk_producer = producer;
        s_bulk_producer_arg = arg;
    }
    taskEXIT_CRITICAL();
    return rc;
}

int ap_diag_scheduler_has_pending(void)
{
    ap_diag_pagebuf_t *msg_pagebuf = ap_diag_pool_cps_msg();
    ap_diag_pagebuf_t *log_pagebuf = ap_diag_pool_ap_log();
    ap_diag_pagebuf_t *bulk_pagebuf;
    int pending = 0;

    if (ap_diag_scheduler_transport_ready() == 0)
    {
        return 0;
    }

    if (ap_diag_scheduler_aplog_fetch_active() != 0U)
    {
        return 1;
    }

    taskENTER_CRITICAL();
    if ((ap_diag_log_backend_usb_runtime_enabled() != 0U) &&
        (log_pagebuf != NULL) &&
        (ap_diag_pagebuf_has_unsent(log_pagebuf, usb_diag_aplog_host_attached()) != 0U))
    {
        pending = 1;
    }
    else if ((msg_pagebuf != NULL) &&
             ((ap_diag_pagebuf_ready_count(msg_pagebuf) != 0U) ||
              (ap_diag_pagebuf_current_used(msg_pagebuf) != 0U)))
    {
        pending = 1;
    }
    else
    {
        bulk_pagebuf = NULL;
        if (usb_diag_ring_has_pending() != 0)
        {
            usb_diag_ring_t *ring = usb_diag_ring_peek_task_timing();
            bulk_pagebuf = (ring != NULL) ? ring->pagebuf : NULL;
        }
        if (bulk_pagebuf != NULL)
        {
            pending = 1;
        }
    }
    taskEXIT_CRITICAL();

    return pending;
}

int ap_diag_scheduler_service_once(void)
{
    if (ap_diag_scheduler_transport_ready() == 0)
    {
        return 0;
    }

    if (ap_diag_scheduler_service_aplog_fetch() != 0)
    {
        return 1;
    }
    if (ap_diag_scheduler_aplog_fetch_active() != 0U)
    {
        return 0;
    }

    if (ap_diag_scheduler_service_aplog() != 0)
    {
        return 1;
    }

    if ((s_bulk_producer != NULL) && (s_bulk_producer(s_bulk_producer_arg) != 0))
    {
        return 1;
    }

    if (ap_diag_scheduler_service_pagebuf(ap_diag_pool_cps_msg()) != 0)
    {
        return 1;
    }

    if (ap_diag_scheduler_service_bulk() != 0)
    {
        return 1;
    }

    return 0;
}
