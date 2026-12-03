/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : log_backend.c
Description : AP diagnostic log capture and transport.
History:
***************************************************************************/

#include "ap_diag/log_backend.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "usb_cdc_handle.h"
#include "usb_diag.h"
#include "ap_diag/msg_log.h"
#include "ap_diag/pools.h"
#include "usb_diag_protocol.h"

static volatile uint32_t s_aplog_initialized;
/* Written by main before the GIC and scheduler are started. */
static uint8_t s_boot_log[1024];
static size_t s_boot_used;
static uint32_t s_boot_dropped_entries;
static uint32_t s_boot_dropped_bytes;
static uint32_t s_boot_capture;
static volatile uint32_t s_aplog_append_busy;
/* USB backend enable state for draining APLog pages. */
static volatile uint32_t s_aplog_usb_cmd_enabled;
/* Set by the host attach fence while the existing APLog pages retain data. */
static volatile uint32_t s_aplog_usb_drain_paused;
/* While retained pages are fetched, new APLog entries are deliberately dropped. */
static volatile uint32_t s_aplog_fetch_active;
static uint32_t s_aplog_usb_text_total;
static uint32_t s_aplog_usb_queued_text_total;
static uint32_t s_aplog_usb_sent_text_total;
static uint32_t s_aplog_entry_total;
static uint32_t s_aplog_queued_entries;
static uint32_t s_aplog_sent_entries;
static uint32_t s_aplog_drop_entries;
static uint32_t s_aplog_drop_text_total;
static uint32_t s_aplog_usb_sent_payload_total;
static uint32_t s_aplog_usb_sent_frame_total;
static uint32_t s_aplog_usb_sent_frames;
static uint32_t s_aplog_ready_pages_peak;
static uint32_t s_aplog_enqueue_failures;
static uint32_t s_aplog_reentry_drops;
static uint32_t s_aplog_isr_drops;
static uint32_t s_aplog_usb_send_failures;
static uint32_t s_aplog_last_usb_send_fail_ms;
static int32_t s_aplog_last_usb_send_fail_rc;
static uint32_t s_aplog_last_drop_ms;
static uint32_t s_aplog_last_drop_entry;
static ap_diag_log_drop_record_t s_aplog_drop_history[AP_DIAG_LOG_DROP_HISTORY_DEPTH];
static uint32_t s_aplog_drop_history_write_index;
static uint32_t s_aplog_drop_history_count;
static uint32_t s_aplog_drop_history_sequence;

#define AP_DIAG_LOG_ISR_MAX_TEXT_LEN  300U

extern volatile uint32_t ulPortInterruptNesting;

static uint32_t ap_diag_log_backend_usb_route_ready(void)
{
    if (s_aplog_usb_cmd_enabled == 0U)
    {
        return 0U;
    }

    if ((s_aplog_usb_drain_paused != 0U) || (usb_diag_aplog_host_ready() == 0U))
    {
        return 0U;
    }

    if (u560_usb_transport_ready() == 0)
    {
        return 0U;
    }

    return (UsbHandleInfo.xUsbInitState == USB_INIT_DONE) ? 1U : 0U;
}

static uint32_t ap_diag_log_backend_usb_selected(void)
{
    return (s_aplog_usb_cmd_enabled != 0U) ? 1U : 0U;
}

typedef struct
{
    uint32_t text_bytes;
    uint32_t entries;
    uint32_t last_total_entries;
} ap_diag_log_backend_payload_count_t;

typedef struct
{
    uint32_t header_len;
    uint32_t text_len;
    uint32_t total_entry_count;
} ap_diag_log_backend_counted_header_t;

static ap_diag_log_backend_payload_count_t ap_diag_log_backend_count_payload(const void *payload,
                                                                             uint32_t payload_len);

static int ap_diag_log_backend_parse_counted_header(const void *payload,
                                                    uint32_t payload_len,
                                                    ap_diag_log_backend_counted_header_t *counted)
{
    usb_diag_aplog_counted_text_v2_t v2;

    if ((payload == NULL) || (counted == NULL) ||
        (payload_len < (uint32_t)sizeof(v2)))
    {
        return -1;
    }

    memcpy(&v2, payload, sizeof(v2));
    if (v2.magic != USB_DIAG_APLOG_COUNTED_MAGIC)
    {
        return -1;
    }

    if (v2.version == USB_DIAG_APLOG_COUNTED_VERSION_V2)
    {
        if ((v2.header_len < (uint8_t)sizeof(v2)) ||
            ((uint32_t)v2.header_len > payload_len) ||
            ((uint32_t)v2.text_len > (payload_len - (uint32_t)v2.header_len)))
        {
            return -1;
        }
        counted->header_len = v2.header_len;
        counted->text_len = v2.text_len;
        counted->total_entry_count = v2.total_entry_count;
        return 0;
    }

    if (v2.version == USB_DIAG_APLOG_COUNTED_VERSION_V1)
    {
        usb_diag_aplog_counted_text_v1_t v1;

        if (payload_len < (uint32_t)sizeof(v1))
        {
            return -1;
        }
        memcpy(&v1, payload, sizeof(v1));
        if (v1.header_len < (uint16_t)sizeof(v1))
        {
            return -1;
        }
        counted->header_len = v1.header_len;
        counted->text_len = v1.text_len;
        counted->total_entry_count = v1.total_entry_count;
        return 0;
    }

    return -1;
}

static uint32_t ap_diag_log_backend_now_ms(uint32_t in_isr)
{
    TickType_t ticks;

    ticks = (in_isr != 0U) ? xTaskGetTickCountFromISR() : xTaskGetTickCount();
    return (uint32_t)(ticks * (TickType_t)portTICK_PERIOD_MS);
}

static void ap_diag_log_backend_note_drop_history_locked(const void *text,
                                                         uint32_t text_len,
                                                         uint32_t dropped_entries,
                                                         uint32_t now_ms,
                                                         ap_diag_log_drop_reason_t reason)
{
    ap_diag_log_drop_record_t *record;
    uint32_t prefix_len;

    record = &s_aplog_drop_history[s_aplog_drop_history_write_index];
    memset(record, 0, sizeof(*record));
    prefix_len = (text_len > AP_DIAG_LOG_DROP_HISTORY_PREFIX_LEN)
        ? AP_DIAG_LOG_DROP_HISTORY_PREFIX_LEN
        : text_len;
    record->sequence = ++s_aplog_drop_history_sequence;
    record->timestamp_ms = now_ms;
    record->entry = s_aplog_entry_total;
    record->text_len = text_len;
    record->dropped_entries = dropped_entries;
    record->reason = (uint32_t)reason;
    record->prefix_len = prefix_len;
    if ((text != NULL) && (prefix_len != 0U))
    {
        memcpy(record->prefix, text, prefix_len);
    }

    s_aplog_drop_history_write_index =
        (s_aplog_drop_history_write_index + 1U) % AP_DIAG_LOG_DROP_HISTORY_DEPTH;
    if (s_aplog_drop_history_count < AP_DIAG_LOG_DROP_HISTORY_DEPTH)
    {
        s_aplog_drop_history_count++;
    }
}

static void ap_diag_log_backend_note_drop_locked(const void *text,
                                                 uint32_t text_len,
                                                 uint32_t now_ms,
                                                 ap_diag_log_drop_reason_t reason)
{
    s_aplog_drop_entries++;
    s_aplog_drop_text_total += text_len;
    s_aplog_last_drop_ms = now_ms;
    s_aplog_last_drop_entry = s_aplog_entry_total;
    ap_diag_log_backend_note_drop_history_locked(text, text_len, 1U, now_ms, reason);
}

static void ap_diag_log_backend_note_ready_pages_locked(uint32_t ready_pages)
{
    if (ready_pages > s_aplog_ready_pages_peak)
    {
        s_aplog_ready_pages_peak = ready_pages;
    }
}

static void ap_diag_log_backend_note_payload_drop_locked(const void *payload,
                                                         uint32_t payload_len,
                                                         uint32_t now_ms)
{
    ap_diag_log_backend_payload_count_t count;
    const uint8_t *text = (const uint8_t *)payload;
    uint32_t text_len = payload_len;

    count = ap_diag_log_backend_count_payload(payload, payload_len);
    if ((count.entries == 0U) && (payload_len != 0U))
    {
        count.entries = 1U;
        count.text_bytes = payload_len;
    }

    s_aplog_drop_entries += count.entries;
    s_aplog_drop_text_total += count.text_bytes;
    s_aplog_last_drop_ms = now_ms;
    s_aplog_last_drop_entry = (count.last_total_entries != 0U)
                                  ? count.last_total_entries
                                  : s_aplog_entry_total;

    if (payload != NULL)
    {
        ap_diag_log_backend_counted_header_t header;

        if (ap_diag_log_backend_parse_counted_header(payload, payload_len, &header) == 0)
        {
            text = (const uint8_t *)payload + header.header_len;
            text_len = header.text_len;
        }
    }
    ap_diag_log_backend_note_drop_history_locked(text,
                                                 text_len,
                                                 (count.entries != 0U) ? count.entries : 1U,
                                                 now_ms,
                                                 AP_DIAG_LOG_DROP_REASON_PAGEBUF);
}

static ap_diag_log_backend_payload_count_t ap_diag_log_backend_count_payload(const void *payload,
                                                                             uint32_t payload_len)
{
    const uint8_t *bytes = (const uint8_t *)payload;
    uint32_t offset = 0U;
    ap_diag_log_backend_payload_count_t count;

    count.text_bytes = 0U;
    count.entries = 0U;
    count.last_total_entries = 0U;

    if ((bytes == NULL) || (payload_len == 0U))
    {
        return count;
    }

    while (offset < payload_len)
    {
        ap_diag_log_backend_counted_header_t header;
        uint32_t remaining = payload_len - offset;

        if (ap_diag_log_backend_parse_counted_header(bytes + offset, remaining, &header) != 0)
        {
            count.text_bytes = payload_len;
            count.entries = 1U;
            return count;
        }

        count.text_bytes += header.text_len;
        count.entries++;
        count.last_total_entries = header.total_entry_count;
        offset += header.header_len + header.text_len;
    }

    return count;
}

static void ap_diag_log_backend_page_drop_callback(const ap_diag_page_view_t *view,
                                                   const uint8_t *payload,
                                                   uint32_t payload_len,
                                                   void *arg)
{
    UBaseType_t saved_interrupt_mask;

    (void)view;
    (void)arg;

    if (ulPortInterruptNesting != 0UL)
    {
        portASSERT_IF_INTERRUPT_PRIORITY_INVALID();
        saved_interrupt_mask = taskENTER_CRITICAL_FROM_ISR();
        ap_diag_log_backend_note_payload_drop_locked(payload,
                                                     payload_len,
                                                     ap_diag_log_backend_now_ms(1U));
        taskEXIT_CRITICAL_FROM_ISR(saved_interrupt_mask);
        return;
    }

    taskENTER_CRITICAL();
    ap_diag_log_backend_note_payload_drop_locked(payload,
                                                 payload_len,
                                                 ap_diag_log_backend_now_ms(0U));
    taskEXIT_CRITICAL();
}

static void ap_diag_log_backend_drop_consumer(uint32_t consumer_mask)
{
    ap_diag_pagebuf_t *pagebuf;

    pagebuf = ap_diag_pool_ap_log();
    if ((pagebuf == NULL) || (consumer_mask == 0U))
    {
        return;
    }

    taskENTER_CRITICAL();
    for (;;)
    {
        const ap_diag_page_view_t *view;
        const uint8_t *payload;
        uint32_t payload_len;

        if (ap_diag_pagebuf_peek_ready_for(pagebuf,
                                           consumer_mask,
                                           &view,
                                           &payload,
                                           &payload_len) != 0)
        {
            break;
        }

        if ((view == NULL) || (payload == NULL) || (payload_len == 0U))
        {
            break;
        }

        ap_diag_pagebuf_consume_for(pagebuf, consumer_mask);
    }
    taskEXIT_CRITICAL();
}

void ap_diag_log_backend_init(void)
{
    if (s_aplog_initialized != 0U)
    {
        return;
    }

    ap_diag_pools_init();
    ap_diag_pagebuf_set_drop_callback(ap_diag_pool_ap_log(),
                                      ap_diag_log_backend_page_drop_callback,
                                      NULL);
    s_aplog_initialized = 1U;
}

void ap_diag_log_backend_start_boot_capture(void)
{
    s_boot_capture = 1U;
}

void ap_diag_log_backend_set_usb_enabled(uint32_t enabled)
{
    uint32_t usb_enabled = (enabled != 0U) ? 1U : 0U;
    uint32_t was_enabled;

    if (usb_enabled != 0U)
    {
        ap_diag_log_backend_init();
    }

    taskENTER_CRITICAL();
    was_enabled = s_aplog_usb_cmd_enabled;
    s_aplog_usb_cmd_enabled = usb_enabled;
    if (usb_enabled == 0U)
    {
        s_aplog_usb_drain_paused = 0U;
    }
    else if (was_enabled == 0U)
    {
        /* Wait for the host to open AP DIAG. */
        s_aplog_usb_drain_paused = 1U;
    }
    if (s_boot_capture != 0U)
    {
        size_t offset = 0U;
        s_boot_capture = 0U;
        while ((usb_enabled != 0U) && (offset < s_boot_used))
        {
            uint16_t len;
            memcpy(&len, s_boot_log + offset, sizeof(len));
            offset += sizeof(len);
            (void)io_printf_aplog_mirror((const char *)s_boot_log + offset, len);
            offset += len;
        }
        s_aplog_entry_total += s_boot_dropped_entries;
        s_aplog_drop_entries += s_boot_dropped_entries;
        s_aplog_enqueue_failures += s_boot_dropped_entries;
        s_aplog_usb_text_total += s_boot_dropped_bytes;
        s_aplog_drop_text_total += s_boot_dropped_bytes;
        s_boot_used = 0U;
        s_boot_dropped_entries = 0U;
        s_boot_dropped_bytes = 0U;
    }
    taskEXIT_CRITICAL();

    if (usb_enabled != 0U)
    {
        usb_diag_kick();
    }
}

uint32_t ap_diag_log_backend_usb_cmd_enabled(void)
{
    return ap_diag_log_backend_usb_selected();
}

uint32_t ap_diag_log_backend_usb_runtime_enabled(void)
{
    return ap_diag_log_backend_usb_route_ready();
}

void ap_diag_log_backend_set_usb_drain_paused(uint32_t paused)
{
    /* This setter is also called by the USB RX path; aligned 32-bit stores
     * are sufficient here and avoid taking a task critical section in ISR
     * context. */
    s_aplog_usb_drain_paused = (paused != 0U) ? 1U : 0U;
}

uint32_t ap_diag_log_backend_usb_drain_paused(void)
{
    return (s_aplog_usb_drain_paused != 0U) ? 1U : 0U;
}

void ap_diag_log_backend_set_fetch_active(uint32_t active)
{
    s_aplog_fetch_active = (active != 0U) ? 1U : 0U;
}

uint32_t ap_diag_log_backend_fetch_active(void)
{
    return (s_aplog_fetch_active != 0U) ? 1U : 0U;
}

int io_printf_aplog_uart_fallback(void)
{
    /* Host attach and drain pauses do not change the physical route. */
    return (U560_USB_PROFILE != U560_USB_PROFILE_FULL) ||
           (u560_usb_transport_ready() == 0) ||
           (UsbHandleInfo.xUsbInitState != USB_INIT_DONE);
}

int io_printf_aplog_enabled(void)
{
    /* Capture now; only the USB sender needs an open host session. */
    return (s_boot_capture != 0U) || (ap_diag_log_backend_usb_selected() != 0U);
}

uint32_t ap_diag_log_backend_consumer_mask(void)
{
    return ap_diag_log_backend_usb_selected() ? AP_DIAG_LOG_CONSUMER_USB : 0U;
}

void ap_diag_log_backend_drop_usb_consumer(void)
{
    ap_diag_log_backend_drop_consumer(AP_DIAG_LOG_CONSUMER_USB);
}

void ap_diag_log_backend_get_stats(ap_diag_log_backend_stats_t *stats)
{
    ap_diag_pagebuf_t *pagebuf;
    uint32_t ready_pages = 0U;

    if (stats == NULL)
    {
        return;
    }

    taskENTER_CRITICAL();
    pagebuf = ap_diag_pool_ap_log();
    if (pagebuf != NULL)
    {
        ready_pages = ap_diag_pagebuf_ready_count(pagebuf);
        ap_diag_log_backend_note_ready_pages_locked(ready_pages);
    }
    stats->upper_text_bytes = s_aplog_usb_text_total;
    stats->queued_text_bytes = s_aplog_usb_queued_text_total;
    stats->usb_text_bytes = s_aplog_usb_sent_text_total;
    stats->upper_entries = s_aplog_entry_total;
    stats->queued_entries = s_aplog_queued_entries;
    stats->usb_entries = s_aplog_sent_entries;
    stats->drop_entries = s_aplog_drop_entries;
    stats->drop_text_bytes = s_aplog_drop_text_total;
    stats->usb_payload_bytes = s_aplog_usb_sent_payload_total;
    stats->usb_frame_bytes = s_aplog_usb_sent_frame_total;
    stats->usb_frames = s_aplog_usb_sent_frames;
    stats->queued_pages = ready_pages;
    stats->queued_pages_peak = s_aplog_ready_pages_peak;
    stats->enqueue_failures = s_aplog_enqueue_failures;
    stats->reentry_drops = s_aplog_reentry_drops;
    stats->isr_drops = s_aplog_isr_drops;
    stats->usb_send_failures = s_aplog_usb_send_failures;
    stats->last_usb_send_fail_ms = s_aplog_last_usb_send_fail_ms;
    stats->last_usb_send_fail_rc = s_aplog_last_usb_send_fail_rc;
    stats->last_drop_ms = s_aplog_last_drop_ms;
    stats->last_drop_entry = s_aplog_last_drop_entry;
    taskEXIT_CRITICAL();
}

void ap_diag_log_backend_note_usb_sent(const void *payload,
                                       uint32_t payload_len,
                                       uint32_t frame_len)
{
    ap_diag_log_backend_payload_count_t count;

    if ((payload == NULL) || (payload_len == 0U))
    {
        return;
    }

    count = ap_diag_log_backend_count_payload(payload, payload_len);

    taskENTER_CRITICAL();
    s_aplog_usb_sent_text_total += count.text_bytes;
    s_aplog_sent_entries += count.entries;
    s_aplog_usb_sent_payload_total += payload_len;
    s_aplog_usb_sent_frame_total += frame_len;
    s_aplog_usb_sent_frames++;
    taskEXIT_CRITICAL();
}

void ap_diag_log_backend_note_ready_pages(uint32_t ready_pages)
{
    taskENTER_CRITICAL();
    ap_diag_log_backend_note_ready_pages_locked(ready_pages);
    taskEXIT_CRITICAL();
}

uint32_t ap_diag_log_backend_drop_history_count(void)
{
    uint32_t count;

    taskENTER_CRITICAL();
    count = s_aplog_drop_history_count;
    taskEXIT_CRITICAL();

    return count;
}

int ap_diag_log_backend_get_drop_history_record(uint32_t recent_index,
                                                ap_diag_log_drop_record_t *record)
{
    uint32_t index;

    if (record == NULL)
    {
        return -1;
    }

    taskENTER_CRITICAL();
    if (recent_index >= s_aplog_drop_history_count)
    {
        taskEXIT_CRITICAL();
        return -2;
    }
    index = (s_aplog_drop_history_write_index + AP_DIAG_LOG_DROP_HISTORY_DEPTH - 1U - recent_index)
            % AP_DIAG_LOG_DROP_HISTORY_DEPTH;
    *record = s_aplog_drop_history[index];
    taskEXIT_CRITICAL();

    return 0;
}

void ap_diag_log_backend_note_usb_send_failed(int rc)
{
    taskENTER_CRITICAL();
    s_aplog_usb_send_failures++;
    s_aplog_last_usb_send_fail_ms = ap_diag_log_backend_now_ms(0U);
    s_aplog_last_usb_send_fail_rc = (int32_t)rc;
    taskEXIT_CRITICAL();
}

int io_printf_aplog_mirror(const char *text, uint32_t len)
{
    ap_diag_pagebuf_t *pagebuf;
    uint32_t consumer_mask;
    uint32_t total_entry_count;
    uint32_t drop_entry_count;
    int handled = 0;

    if ((text == NULL) || (len == 0U))
    {
        return 0;
    }

    if (s_boot_capture != 0U)
    {
        uint16_t size = (uint16_t)len;
        size_t available = sizeof(s_boot_log) - s_boot_used;
        if ((s_boot_dropped_entries != 0U) || (available < sizeof(size)) ||
            (len > available - sizeof(size)))
        {
            s_boot_dropped_entries++;
            s_boot_dropped_bytes += len;
            return 0;
        }
        memcpy(s_boot_log + s_boot_used, &size, sizeof(size));
        memcpy(s_boot_log + s_boot_used + sizeof(size), text, len);
        s_boot_used += sizeof(size) + len;
        return 1;
    }

    if (ap_diag_log_backend_usb_selected() == 0U)
    {
        return 0;
    }

    ap_diag_log_backend_init();

    if (ap_diag_log_backend_fetch_active() != 0U)
    {
        if (ulPortInterruptNesting != 0UL)
        {
            UBaseType_t saved_interrupt_mask;

            portASSERT_IF_INTERRUPT_PRIORITY_INVALID();
            saved_interrupt_mask = taskENTER_CRITICAL_FROM_ISR();
            s_aplog_usb_text_total += len;
            s_aplog_entry_total++;
            ap_diag_log_backend_note_drop_locked(text,
                                                 len,
                                                 ap_diag_log_backend_now_ms(1U),
                                                 AP_DIAG_LOG_DROP_REASON_FETCH);
            taskEXIT_CRITICAL_FROM_ISR(saved_interrupt_mask);
        }
        else
        {
            taskENTER_CRITICAL();
            s_aplog_usb_text_total += len;
            s_aplog_entry_total++;
            ap_diag_log_backend_note_drop_locked(text,
                                                 len,
                                                 ap_diag_log_backend_now_ms(0U),
                                                 AP_DIAG_LOG_DROP_REASON_FETCH);
            taskEXIT_CRITICAL();
        }
        return 0;
    }

    if (ulPortInterruptNesting != 0UL)
    {
        UBaseType_t saved_interrupt_mask;

        portASSERT_IF_INTERRUPT_PRIORITY_INVALID();
        saved_interrupt_mask = taskENTER_CRITICAL_FROM_ISR();
        s_aplog_usb_text_total += len;
        s_aplog_entry_total++;
        total_entry_count = s_aplog_entry_total;
        drop_entry_count = s_aplog_drop_entries;
        pagebuf = (s_aplog_initialized != 0U) ? ap_diag_pool_ap_log() : NULL;
        consumer_mask = ap_diag_log_backend_consumer_mask();
        if ((pagebuf == NULL) || (consumer_mask == 0U) ||
            (len > AP_DIAG_LOG_ISR_MAX_TEXT_LEN))
        {
            s_aplog_isr_drops++;
            ap_diag_log_backend_note_drop_locked(text,
                                                 len,
                                                 ap_diag_log_backend_now_ms(1U),
                                                 AP_DIAG_LOG_DROP_REASON_ISR);
        }
        else if (s_aplog_append_busy != 0U)
        {
            s_aplog_reentry_drops++;
            ap_diag_log_backend_note_drop_locked(text,
                                                 len,
                                                 ap_diag_log_backend_now_ms(1U),
                                                 AP_DIAG_LOG_DROP_REASON_REENTRY);
        }
        else
        {
            s_aplog_append_busy = 1U;
            ap_diag_pagebuf_set_consumer_mask(pagebuf, consumer_mask);
            if (ap_diag_msg_log_append(pagebuf,
                                       text,
                                       len,
                                       total_entry_count,
                                       drop_entry_count) == 0)
            {
                handled = 1;
                s_aplog_usb_queued_text_total += len;
                s_aplog_queued_entries++;
                ap_diag_log_backend_note_ready_pages_locked(ap_diag_pagebuf_ready_count(pagebuf));
            }
            else
            {
                s_aplog_enqueue_failures++;
                ap_diag_log_backend_note_drop_locked(text,
                                                     len,
                                                     ap_diag_log_backend_now_ms(1U),
                                                     AP_DIAG_LOG_DROP_REASON_ENQUEUE);
            }
            s_aplog_append_busy = 0U;
        }
        taskEXIT_CRITICAL_FROM_ISR(saved_interrupt_mask);

        if ((handled != 0) &&
            (ap_diag_log_backend_usb_route_ready() != 0U) &&
            (ap_diag_pagebuf_ready_count(pagebuf) != 0U))
        {
            /* ISR path only wakes the diag task; DMA remains task-owned. */
            usb_diag_kick();
        }
        return handled;
    }

    ap_diag_log_backend_init();
    consumer_mask = ap_diag_log_backend_consumer_mask();
    if (consumer_mask == 0U)
    {
        return 0;
    }

    pagebuf = ap_diag_pool_ap_log();
    if (pagebuf == NULL)
    {
        taskENTER_CRITICAL();
        s_aplog_usb_text_total += len;
        s_aplog_entry_total++;
        s_aplog_enqueue_failures++;
        ap_diag_log_backend_note_drop_locked(text,
                                             len,
                                             ap_diag_log_backend_now_ms(0U),
                                             AP_DIAG_LOG_DROP_REASON_NO_PAGE);
        taskEXIT_CRITICAL();
        return 0;
    }

    taskENTER_CRITICAL();
    s_aplog_usb_text_total += len;
    s_aplog_entry_total++;
    total_entry_count = s_aplog_entry_total;
    drop_entry_count = s_aplog_drop_entries;
    if (s_aplog_append_busy != 0U)
    {
        s_aplog_reentry_drops++;
        ap_diag_log_backend_note_drop_locked(text,
                                             len,
                                             ap_diag_log_backend_now_ms(0U),
                                             AP_DIAG_LOG_DROP_REASON_REENTRY);
        taskEXIT_CRITICAL();
        return 0;
    }

    s_aplog_append_busy = 1U;
    ap_diag_pagebuf_set_consumer_mask(pagebuf, consumer_mask);
    if (ap_diag_msg_log_append(pagebuf,
                               text,
                               len,
                               total_entry_count,
                               drop_entry_count) == 0)
    {
        handled = 1;
        s_aplog_usb_queued_text_total += len;
        s_aplog_queued_entries++;
        ap_diag_log_backend_note_ready_pages_locked(ap_diag_pagebuf_ready_count(pagebuf));
    }
    else
    {
        s_aplog_enqueue_failures++;
        ap_diag_log_backend_note_drop_locked(text,
                                             len,
                                             ap_diag_log_backend_now_ms(0U),
                                             AP_DIAG_LOG_DROP_REASON_ENQUEUE);
    }
    s_aplog_append_busy = 0U;
    taskEXIT_CRITICAL();

    if ((handled != 0) &&
        (ap_diag_log_backend_usb_route_ready() != 0U) &&
        (ap_diag_pagebuf_ready_count(pagebuf) != 0U))
    {
        usb_diag_kick();
    }

    return handled;
}

