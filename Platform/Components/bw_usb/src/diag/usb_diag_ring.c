/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_diag_ring.c
Description : Ring buffer for USB diagnostic records.
History:
***************************************************************************/

#include "usb_diag_ring.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "bsp_cache.h"
#include "ap_diag/pagebuf.h"
#include "ap_diag/pools.h"
#include "usb_diag.h"
#include "usb_diag_protocol.h"

static usb_diag_ring_t s_task_timing_ring;

static uint32_t usb_diag_ring_free(const usb_diag_ring_t *ring)
{
    if ((ring == NULL) || (ring->pagebuf == NULL))
    {
        return 0U;
    }

    return ap_diag_pagebuf_free_space(ring->pagebuf);
}

static int usb_diag_ring_should_flush(const usb_diag_ring_t *ring)
{
    return (ring != NULL) && (ring->pagebuf != NULL) &&
           ((ap_diag_pagebuf_current_used(ring->pagebuf) >= AP_DIAG_POOL_BULK_PAGE_SIZE) ||
            (ap_diag_pagebuf_ready_count(ring->pagebuf) != 0U));
}

void usb_diag_ring_init(usb_diag_ring_t *ring,
                        uint8_t *storage,
                        uint32_t size,
                        uint16_t object,
                        uint16_t schema,
                        uint16_t frame_flags)
{
    (void)storage;
    (void)size;

    if (ring == NULL)
    {
        return;
    }

    memset(ring, 0, sizeof(*ring));
    ring->object = object;
    ring->schema = schema;
    ring->frame_flags = frame_flags;
    ring->pagebuf = ap_diag_pool_bulk();
}

int usb_diag_ring_write_tlv(usb_diag_ring_t *ring,
                            uint16_t tag,
                            const void *value,
                            uint16_t len)
{
    usb_diag_v1_tlv_header_t hdr;
    ap_diag_page_meta_t meta;
    uint8_t *dst;
    uint32_t total;
    int should_flush = 0;

    if ((ring == NULL) || ((value == NULL) && (len != 0U)))
    {
        return -1;
    }

    total = (uint32_t)sizeof(hdr) + (uint32_t)len;
    if ((ring->pagebuf == NULL) || (total > ring->pagebuf->cfg.page_size))
    {
        return -2;
    }

    taskENTER_CRITICAL();
    if (total > usb_diag_ring_free(ring))
    {
        ring->drop_count++;
        taskEXIT_CRITICAL();
        usb_diag_kick();
        return -3;
    }

    hdr.tag = tag;
    hdr.len = len;
    meta.domain = AP_DIAG_DOMAIN_BULK;
    meta.schema = ring->schema;
    meta.object = ring->object;
    meta.frame_flags = ring->frame_flags;
    meta.frame_type = USB_DIAG_V1_TYPE_EVENT;
    meta.frame_version = 1U;
    meta.transport_flags = 0U;
    meta.session_id = 0U;
    meta.frame_seq = 0U;

    dst = ap_diag_pagebuf_reserve_ex(ring->pagebuf, &meta, total);
    if (dst == NULL)
    {
        ring->drop_count++;
        taskEXIT_CRITICAL();
        usb_diag_kick();
        return -3;
    }

    memcpy(dst, &hdr, sizeof(hdr));
    if (len != 0U)
    {
        memcpy(dst + sizeof(hdr), value, (uint32_t)len);
    }

    if (ap_diag_pagebuf_commit(ring->pagebuf, total) != 0)
    {
        ring->drop_count++;
        taskEXIT_CRITICAL();
        usb_diag_kick();
        return -4;
    }

    should_flush = usb_diag_ring_should_flush(ring);
    taskEXIT_CRITICAL();

    if (should_flush != 0)
    {
        usb_diag_kick();
    }

    return 0;
}

uint32_t usb_diag_ring_flush(usb_diag_ring_t *ring)
{
    const ap_diag_page_view_t *view;
    const uint8_t *payload;
    uint32_t payload_len;
    int rc;

    if ((ring == NULL) || (ring->pagebuf == NULL))
    {
        return 0U;
    }

    taskENTER_CRITICAL();
    (void)ap_diag_pagebuf_seal(ring->pagebuf);
    rc = ap_diag_pagebuf_peek_ready(ring->pagebuf, &view, &payload, &payload_len);
    taskEXIT_CRITICAL();

    if ((rc != 0) || (payload == NULL) || (payload_len == 0U))
    {
        return 0U;
    }

    bsp_dcache_clean_range((uintptr_t)payload, payload_len);
    if (view->frame_version >= 2U)
    {
        (void)usb_diag_send_frame_v2((uint8_t)view->frame_type,
                                     view->object,
                                     view->schema,
                                     payload,
                                     payload_len);
    }
    else if ((view->session_id != 0U) || (view->frame_seq != 0U))
    {
        (void)usb_diag_send_frame_ex((uint8_t)view->frame_type,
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
        (void)usb_diag_send_frame((uint8_t)view->frame_type,
                                  view->object,
                                  view->schema,
                                  view->frame_flags,
                                  payload,
                                  payload_len);
    }

    taskENTER_CRITICAL();
    ap_diag_pagebuf_pop_ready(ring->pagebuf);
    taskEXIT_CRITICAL();
    return payload_len;
}

void usb_diag_ring_request_flush(usb_diag_ring_t *ring)
{
    int should_kick = 0;

    if (ring == NULL)
    {
        return;
    }

    taskENTER_CRITICAL();
    if ((ring->pagebuf != NULL) && (ap_diag_pagebuf_current_used(ring->pagebuf) != 0U))
    {
        (void)ap_diag_pagebuf_seal(ring->pagebuf);
        should_kick = 1;
    }
    else if ((ring->pagebuf != NULL) && (ap_diag_pagebuf_ready_count(ring->pagebuf) != 0U))
    {
        should_kick = 1;
    }
    taskEXIT_CRITICAL();

    if (should_kick != 0)
    {
        usb_diag_kick();
    }
}

usb_diag_ring_t *usb_diag_ring_peek_task_timing(void)
{
    return &s_task_timing_ring;
}

void usb_diag_ring_consume_task_timing(void)
{
    taskENTER_CRITICAL();
    if (s_task_timing_ring.pagebuf != NULL)
    {
        ap_diag_pagebuf_pop_ready(s_task_timing_ring.pagebuf);
    }
    taskEXIT_CRITICAL();
}

void usb_diag_ring_service_all(void)
{
    while (usb_diag_ring_flush(&s_task_timing_ring) != 0U)
    {
    }
}

int usb_diag_ring_has_pending(void)
{
    int pending;

    taskENTER_CRITICAL();
    pending = ((s_task_timing_ring.pagebuf != NULL) &&
               ((ap_diag_pagebuf_ready_count(s_task_timing_ring.pagebuf) != 0U) ||
                (ap_diag_pagebuf_current_used(s_task_timing_ring.pagebuf) != 0U)))
            ? 1
            : 0;
    taskEXIT_CRITICAL();
    return pending;
}

void usb_diag_ring_init_all(void)
{
    ap_diag_pools_init();
    usb_diag_ring_init(&s_task_timing_ring,
                       NULL,
                       0U,
                       USB_DIAG_V1_OBJ_TASK_TIMING,
                       USB_DIAG_TASK_TIMING_SCHEMA_V2,
                       USB_DIAG_V1_FLAG_NONE);
}

usb_diag_ring_t *usb_diag_ring_task_timing(void)
{
    return &s_task_timing_ring;
}
