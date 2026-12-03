/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_diag.h
Description : USB diagnostic channels and command handling.
History:
***************************************************************************/

#ifndef __DIALOG_COM_H__
#define __DIALOG_COM_H__

#include <stddef.h>
#include <stdint.h>

#include "usb_diag_protocol.h"

#define USB_DIAG_TX_HISTORY_DEPTH  16U
/* Keep a full-speed bulk transfer below the DWC2 10-bit packet-count limit:
 * 60 KiB is 960 packets at a 64-byte max packet size. */
#define USB_DIAG_TX_MAX_TRANSFER    (60U * 1024U)

typedef struct
{
    uint32_t sequence;
    uint32_t submit_ms;
    uint32_t complete_ms;
    uint32_t length;
    int32_t result;
} usb_diag_tx_history_record_t;

typedef struct
{
    uint32_t submit_count;
    uint32_t complete_count;
    uint32_t short_completions;
    uint32_t submit_failures;
    uint32_t transport_aborts;
    uint32_t submitted_bytes;
    uint32_t max_transfer_bytes;
    uint32_t max_completion_ms;
    uint32_t last_completion_ms;
    uint32_t max_completion_interval_ms;
    uint32_t last_completion_interval_ms;
    uint32_t history_count;
} usb_diag_tx_stats_t;

typedef struct
{
    uint32_t usb_cmd_enabled;
    uint32_t usb_runtime_enabled;
    uint32_t usb_drain_paused;
    uint32_t ack_pending;
    uint32_t nonce;
    uint32_t session;
    uint32_t prepared;
    uint32_t host_ready;
    uint32_t deadline_ms;
    uint32_t timed_out;
    uint32_t timeout_count;
    uint32_t last_timeout_ms;
    uint32_t legacy_deadline_ms;
    uint32_t legacy_count;
    uint32_t last_legacy_ms;
} usb_diag_aplog_attach_stats_t;

void comDiagVcpInit(void);
void comAtVcpInit(void);
void usb_diag_on_rx(const uint8_t *data, size_t len);
/* 任意任务上下文安全：AT 响应入 ring，由 diag 任务排空发往 diag 口 */
int usb_diag_at_response_write(uint32_t session, const uint8_t *data, size_t len);
int usb_diag_legacy_at_response_write(uint32_t token,
                                      const uint8_t *data,
                                      size_t len);
void usb_diag_legacy_at_response_complete(uint32_t token);
void usb_diag_on_tx_done(uint32_t requested_bytes, uint32_t bytes_txed);
void usb_diag_set_port_open(uint32_t open);
void usb_diag_port_reset(int from_isr);
void usb_diag_on_transport_down(void);
void usb_diag_poll_service(void);
void usb_diag_request_aplog_stats(void);
void usb_diag_get_tx_stats(usb_diag_tx_stats_t *stats);
void usb_diag_get_aplog_attach_stats(usb_diag_aplog_attach_stats_t *stats);
uint32_t usb_diag_aplog_host_ready(void);
uint32_t usb_diag_aplog_host_attached(void);
/* Task-context query: a live APLog attach on a configured USB link. */
uint32_t usb_diag_aplog_attach_pending(void);
uint32_t usb_diag_tx_history_count(void);
int usb_diag_get_tx_history_record(uint32_t recent_index,
                                   usb_diag_tx_history_record_t *record);
int usb_diag_send_frame(uint8_t type,
                        uint16_t object,
                        uint16_t schema,
                        uint16_t flags,
                        const void *payload,
                        size_t payload_len);
void usb_diag_test_init(void);
int usb_diag_test_handle_cmd(const uint8_t *payload, size_t payload_len);

/**
 * Send a USB diag v1 frame with caller supplied session and sequence fields.
 */
int usb_diag_send_frame_ex(uint8_t type,
                           uint16_t object,
                           uint16_t schema,
                           uint16_t flags,
                           uint32_t session_id,
                           uint32_t seq,
                           const void *payload,
                           size_t payload_len);

/**
 * Send a v1 frame in one DMA transfer.  frame must point to writable storage
 * of USB_DIAG_V1_PAGE_HEADER_LEN + payload_len bytes; payload starts after
 * the aligned page header and remains valid until TX completion.
 */
int usb_diag_send_frame_inplace(uint8_t type,
                                uint16_t object,
                                uint16_t schema,
                                uint16_t flags,
                                uint8_t *frame,
                                size_t payload_len);
int usb_diag_send_frame_ex_inplace(uint8_t type,
                                   uint16_t object,
                                   uint16_t schema,
                                   uint16_t flags,
                                   uint32_t session_id,
                                   uint32_t seq,
                                   uint8_t *frame,
                                   size_t payload_len);

/**
 * Send a USB diag v2 frame (12-byte header, no CRC, no session/seq/flags).
 * Preferred for simple fixed records registered with AP_DIAG_SCHEMA_V2.
 */
int usb_diag_send_frame_v2(uint8_t type,
                           uint16_t object,
                           uint16_t schema,
                           const void *payload,
                           size_t payload_len);
int usb_diag_send_prebuilt_frame(const void *frame, size_t frame_len);
void usb_diag_kick(void);

#endif /* __DIALOG_COM_H__ */
