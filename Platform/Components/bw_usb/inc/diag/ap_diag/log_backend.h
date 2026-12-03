/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : log_backend.h
Description : AP diagnostic log capture and transport.
History:
***************************************************************************/

#ifndef U560_AP_DIAG_LOG_BACKEND_H
#define U560_AP_DIAG_LOG_BACKEND_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AP_DIAG_LOG_CONSUMER_USB (1U << 0)
#define AP_DIAG_LOG_DROP_HISTORY_DEPTH       16U
#define AP_DIAG_LOG_DROP_HISTORY_PREFIX_LEN  128U

typedef enum
{
    AP_DIAG_LOG_DROP_REASON_ISR = 1U,
    AP_DIAG_LOG_DROP_REASON_NO_PAGE = 2U,
    AP_DIAG_LOG_DROP_REASON_REENTRY = 3U,
    AP_DIAG_LOG_DROP_REASON_ENQUEUE = 4U,
    AP_DIAG_LOG_DROP_REASON_PAGEBUF = 5U,
    AP_DIAG_LOG_DROP_REASON_FETCH = 6U
} ap_diag_log_drop_reason_t;

typedef struct
{
    uint32_t sequence;
    uint32_t timestamp_ms;
    uint32_t entry;
    uint32_t text_len;
    uint32_t dropped_entries;
    uint32_t reason;
    uint32_t prefix_len;
    uint8_t prefix[AP_DIAG_LOG_DROP_HISTORY_PREFIX_LEN];
} ap_diag_log_drop_record_t;

typedef struct
{
    uint32_t upper_text_bytes;
    uint32_t queued_text_bytes;
    uint32_t usb_text_bytes;
    uint32_t upper_entries;
    uint32_t queued_entries;
    uint32_t usb_entries;
    uint32_t drop_entries;
    uint32_t drop_text_bytes;
    uint32_t usb_payload_bytes;
    uint32_t usb_frame_bytes;
    uint32_t usb_frames;
    uint32_t queued_pages;
    uint32_t queued_pages_peak;
    uint32_t enqueue_failures;
    uint32_t reentry_drops;
    uint32_t isr_drops;
    uint32_t usb_send_failures;
    uint32_t last_usb_send_fail_ms;
    int32_t last_usb_send_fail_rc;
    uint32_t last_drop_ms;
    uint32_t last_drop_entry;
} ap_diag_log_backend_stats_t;

void ap_diag_log_backend_init(void);
void ap_diag_log_backend_start_boot_capture(void);
void ap_diag_log_backend_set_usb_enabled(uint32_t enabled);
uint32_t ap_diag_log_backend_usb_cmd_enabled(void);
uint32_t ap_diag_log_backend_usb_runtime_enabled(void);
/* Temporarily retain APLog in the existing page pool without USB draining. */
void ap_diag_log_backend_set_usb_drain_paused(uint32_t paused);
uint32_t ap_diag_log_backend_usb_drain_paused(void);
void ap_diag_log_backend_set_fetch_active(uint32_t active);
uint32_t ap_diag_log_backend_fetch_active(void);
uint32_t ap_diag_log_backend_consumer_mask(void);
void ap_diag_log_backend_drop_usb_consumer(void);
void ap_diag_log_backend_get_stats(ap_diag_log_backend_stats_t *stats);
void ap_diag_log_backend_note_usb_sent(const void *payload,
                                       uint32_t payload_len,
                                       uint32_t frame_len);
void ap_diag_log_backend_note_usb_send_failed(int rc);
void ap_diag_log_backend_note_ready_pages(uint32_t ready_pages);
uint32_t ap_diag_log_backend_drop_history_count(void);
int ap_diag_log_backend_get_drop_history_record(uint32_t recent_index,
                                                ap_diag_log_drop_record_t *record);

/* io_printf route query. Nonzero means APLog captures text. */
int io_printf_aplog_enabled(void);
int io_printf_aplog_uart_fallback(void);
int io_printf_aplog_mirror(const char *text, uint32_t len);

#ifdef __cplusplus
}
#endif

#endif /* U560_AP_DIAG_LOG_BACKEND_H */
