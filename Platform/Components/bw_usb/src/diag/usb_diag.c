/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_diag.c
Description : USB diagnostic channels and command handling.
History:
***************************************************************************/

#include "usb_diag.h"
#include "u560_mod.h"
#if ENABLE_U560_UART_AT
#include "uart_at.h"
#endif

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "ap_diag/log_src_filter.h"
#include "ap_diag/scheduler.h"
#include "ap_diag/log_backend.h"
#include "basic_io.h"
#include "basic_state.h"
#include "bsp_cache.h"
#include "bsp_uart.h"
#include "cli_app.h"
#include "usb_cdc_handle.h"
#include "ap_diag/pools.h"
#include "usb_ch9.h"
#include "usb_diag_ring.h"
#include "usb_diag_test.h"
#include "usb_rndis_netif.h"
#include "u560_cplog_trace_relay.h"
#include "u560_crashdump.h"
#include "u560_addr.h"

#if ENABLE_U560_AMP
#define USB_DIAG_APDIAG_RELAY_ENABLED 1
#include "u560_apdiag_bridge.h"
#else
#define USB_DIAG_APDIAG_RELAY_ENABLED 0
#endif

#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
#include "u560_at_broker.h"
#include "u560_vserial.h"
#endif


#define USB_DIAG_CMD_MAX        256U
#define USB_DIAG_TEXT_BUF_SIZE    512U
#define USB_DIAG_RX_FRAME_MAX   2048U
#define USB_DIAG_QUEUE_DEPTH     8U
/* 4KB overflowed into the adjacent heap block during deep cli cp/fs chains:
 * the smashed block was the g_lfs_data mutex (fatal queue.c:747). CLI
 * passthrough commands (cp, wg start) run on this stack. */
#define USB_DIAG_TASK_STACK      (configMINIMAL_STACK_SIZE * 8U)
/* Start with the controller's minimum word alignment; raise only if needed. */
#define USB_DIAG_TX_ALIGN         4U
/* Keep diagnostic/log processing below the network protocol workers. */
#define USB_DIAG_TASK_PRIO       8U
#define USB_DIAG_BACKGROUND_DRAIN_MS 1280U
#define USB_DIAG_APLOG_ATTACH_TIMEOUT_MS 2000U
#define USB_DIAG_PROMPT          "cli> "
/* cli_useusb: cross-task bsp_uart_write bursts land here before the diag
 * task drains them as framed CLI text. */
#define USB_DIAG_CLI_MIRROR_RING_SIZE 1024U
/* diag 源 AT 命令的响应 ring：uart_at 任务写入，diag 任务排空发送。
 * 写满时写入方短暂等待排空，超时才丢弃（AT 响应不允许静默丢）。 */
#define USB_DIAG_AT_RSP_RING_SIZE   1024U
#define USB_DIAG_AT_RSP_WAIT_TICKS  pdMS_TO_TICKS(500U)
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
#define USB_DIAG_AT_LOG_MAX      96U
#endif
typedef struct
{
    uint16_t len;
    char text[USB_DIAG_CMD_MAX];
} usb_diag_cmd_t;

#if (USB_DIAG_APDIAG_RELAY_ENABLED == 1)
typedef enum
{
    USB_DIAG_LEGACY_IDLE = 0U,
    USB_DIAG_LEGACY_REQUEST_PENDING,
    USB_DIAG_LEGACY_SENDING,
    USB_DIAG_LEGACY_WAITING_CP,
    USB_DIAG_LEGACY_WAITING_AT,
    USB_DIAG_LEGACY_RESPONSE_PENDING,
    USB_DIAG_LEGACY_RESPONSE_SENDING
} usb_diag_legacy_state_t;

_Static_assert(sizeof(usb_diag_legacy_msg_header_t) == 24U,
               "CP diag legacy message header ABI changed");
_Static_assert(sizeof(usb_diag_legacy_bll_header_t) == 12U,
               "CP diag legacy BLL header ABI changed");
#endif

static volatile uint32_t s_diag_queue_head;
static volatile uint32_t s_diag_queue_tail;
static usb_diag_cmd_t s_diag_queue[USB_DIAG_QUEUE_DEPTH];
static uint8_t s_diag_rx_line[USB_DIAG_CMD_MAX];
static size_t s_diag_rx_len;
static uint8_t s_diag_rx_frame[USB_DIAG_RX_FRAME_MAX];
static size_t s_diag_rx_frame_len;
static size_t s_diag_rx_frame_expect;
static uint32_t s_diag_binary_active;
/*
 * APLog's realtime cursor can start inside a page.  Send only the leading
 * unaligned bytes through this transport scratch, then DMA the page tail
 * directly.  This is not a second log/history buffer.
 */
static uint8_t s_diag_tx_align_prefix[USB_DIAG_TX_ALIGN]
    __attribute__((aligned(USB_DIAG_TX_ALIGN)));
#if (USB_DIAG_APDIAG_RELAY_ENABLED == 1)
/*
 * CP's legacy V1 diagnostic stream permits 128 KiB packets.  These buffers
 * stay separate from the 2 KiB BWDG parser so APLog's protocol and memory
 * footprint are unchanged.  They are cache-cleaned by usb_diag_send_buffer
 * before USB DMA reads the response.
 */
/* Normal T4 uses the idle NC tail; lengths gate all reads until written. */
#if (U560_AP_DRAM_BASE == U560_AP_T4_DRAM_BASE) && !defined(U560_RECOVERY_FULL_HYPERRAM)
#define USB_DIAG_LEGACY_STORAGE __attribute__((section(".usb_diag_uncached"), aligned(64)))
#else
#define USB_DIAG_LEGACY_STORAGE __attribute__((aligned(64)))
#endif
static uint8_t s_diag_legacy_request[U560_APDIAG_MAX_PACKET] USB_DIAG_LEGACY_STORAGE;
static uint8_t s_diag_legacy_response[U560_APDIAG_MAX_PACKET] USB_DIAG_LEGACY_STORAGE;
static size_t s_diag_legacy_rx_len;
static size_t s_diag_legacy_rx_expect;
static volatile size_t s_diag_legacy_request_len;
static uint32_t s_diag_legacy_rx_active;
static volatile uint32_t s_diag_legacy_state;
static volatile uint32_t s_diag_legacy_expected_seq;
static volatile size_t s_diag_legacy_response_len;
static uint32_t s_diag_legacy_at_next_token;
static volatile uint32_t s_diag_legacy_at_token;
static size_t s_diag_legacy_at_payload_len;
static uint32_t s_diag_legacy_at_overflow;
/* A busy frame must not overwrite the active request or enter the text parser. */
static usb_diag_legacy_msg_header_t s_diag_legacy_busy_header;
static uint32_t s_diag_legacy_rx_discard;
#endif
static volatile uint32_t s_diag_hello_pending;
static volatile uint32_t s_diag_nack_pending;
static volatile uint32_t s_diag_aplog_stats_pending;
static volatile uint32_t s_diag_aplog_fetch_request_pending;
static volatile uint32_t s_diag_aplog_fetch_request_id;
static volatile uint32_t s_diag_aplog_attach_ack_pending;
static volatile uint32_t s_diag_aplog_attach_nonce;
static volatile uint32_t s_diag_aplog_attach_session;
static volatile uint32_t s_diag_aplog_attach_prepared;
enum { APLOG_HOST_CLOSED, APLOG_HOST_DTR, APLOG_HOST_ATTACHED };
static volatile uint32_t s_diag_aplog_host_state;
static volatile uint32_t s_diag_aplog_attach_prepare_ms;
static volatile uint32_t s_diag_aplog_attach_deadline_ms;
static volatile uint32_t s_diag_aplog_attach_timed_out;
static volatile uint32_t s_diag_aplog_attach_legacy_deadline_ms;
static uint32_t s_diag_aplog_attach_timeout_count;
static uint32_t s_diag_aplog_attach_last_timeout_ms;
static uint32_t s_diag_aplog_attach_legacy_count;
static uint32_t s_diag_aplog_attach_last_legacy_ms;
static volatile uint32_t s_diag_tx_busy;
static volatile int32_t s_diag_tx_result;
static uint32_t s_diag_tx_submit_count;
static uint32_t s_diag_tx_complete_count;
static uint32_t s_diag_tx_short_completions;
static uint32_t s_diag_tx_submit_failures;
static uint32_t s_diag_tx_transport_aborts;
static uint32_t s_diag_tx_submitted_bytes;
static uint32_t s_diag_tx_max_transfer_bytes;
static uint32_t s_diag_tx_max_completion_ms;
static uint32_t s_diag_tx_last_completion_ms;
static uint32_t s_diag_tx_max_completion_interval_ms;
static uint32_t s_diag_tx_last_completion_interval_ms;
static uint32_t s_diag_tx_last_complete_at_ms;
static uint32_t s_diag_tx_active_sequence;
static uint32_t s_diag_tx_active_submit_ms;
static uint32_t s_diag_tx_active_length;
static uint32_t s_diag_tx_history_write_index;
static uint32_t s_diag_tx_history_count;
static usb_diag_tx_history_record_t s_diag_tx_history[USB_DIAG_TX_HISTORY_DEPTH];
static usb_diag_tx_history_record_t s_diag_aplog_report_tx_history[USB_DIAG_TX_HISTORY_DEPTH];
static uint32_t s_diag_session_id = 1U;
static uint32_t s_diag_tx_seq;
static TickType_t s_diag_next_drain_tick;
static TaskHandle_t s_diag_task;
static volatile uint32_t s_diag_drain_requested;
static int s_diag_initialized;
static volatile uint32_t s_cli_useusb;
static uint8_t s_cli_mirror_ring[USB_DIAG_CLI_MIRROR_RING_SIZE];
static volatile uint32_t s_cli_mirror_head;
static volatile uint32_t s_cli_mirror_tail;
static volatile uint32_t s_cli_mirror_dropped;
/* diag 源 AT 响应 ring：写入方为 uart_at 任务，排空方为 diag 任务 */
static uint8_t s_diag_at_rsp_ring[USB_DIAG_AT_RSP_RING_SIZE];
static volatile uint32_t s_diag_at_rsp_head;
static volatile uint32_t s_diag_at_rsp_tail;
static volatile uint32_t s_diag_at_rsp_dropped;
/* Rx-side drop counters: the usb rx path only bumps these and raises the
 * pending flag; the diag task emits the notice (rx context must not block). */
static volatile uint32_t s_diag_rx_line_overflow;
static volatile uint32_t s_diag_rx_overflow_dropped;
static volatile uint32_t s_diag_push_dropped;
static volatile uint32_t s_diag_rx_notice_pending;

extern volatile uint32_t ulPortInterruptNesting;

static void usb_diag_task(void *arg);
static void usb_diag_process_line(const char *line);
static void usb_diag_send_text(const char *text);
static void usb_diag_cli_write(void *ctx, const char *data, unsigned long len);
static void usb_diag_send_textf(const char *fmt, ...);
static void usb_diag_send_prompt(void);
static void usb_diag_cli_write_framed(void *ctx, const char *data, unsigned long len);
static void usb_diag_send_prompt_framed(void);
static void usb_diag_cli_mirror_uart_write(const char *buf, int len);
static uint32_t usb_diag_cli_mirror_drain(void);
static uint32_t usb_diag_at_rsp_drain(void);
static int usb_diag_send_buffer(const uint8_t *buf, size_t len);
static int usb_diag_send_transfer(const uint8_t *buf, size_t len);
static void usb_diag_send_status(void);
static void usb_diag_send_cplog_status(void);
static void usb_diag_send_help(void);
static uint8_t usb_diag_in_ep(void);
static const char *usb_diag_skip_ws(const char *s);
static void usb_diag_rstrip(char *s);
static int usb_diag_streq_ci(const char *a, const char *b);
static int usb_diag_starts_with_ci(const char *s, const char *prefix);
static int usb_diag_push_line(const char *line, size_t len);
static void usb_diag_on_binary_byte(uint8_t ch);
static void usb_diag_flush_binary_candidate_to_text(void);
static void usb_diag_process_frame(const usb_diag_v1_frame_header_t *header,
                                   const uint8_t *payload);
static int usb_diag_service_once(void);
static void usb_diag_send_aplog_status(void);
static void usb_diag_send_aplog_drops(void);
static uint32_t usb_diag_snapshot_tx_history(void);
static void usb_diag_send_aplog_tx_history(const usb_diag_tx_history_record_t *records,
                                           uint32_t count);
static void usb_diag_send_logsrc_status(void);
static void usb_diag_handle_logsrc_command(const char *cmd);
static int usb_diag_handle_logsrc_filter_cmd(const uint8_t *payload, size_t payload_len);
static int usb_diag_handle_aplog_attach_cmd(const uint8_t *payload,
                                            size_t payload_len);
static int usb_diag_handle_aplog_fetch_cmd(const uint8_t *payload, size_t payload_len);
static int usb_diag_send_aplog_attach_ack(void);
static int usb_diag_check_aplog_attach_timeout(void);
static void usb_diag_wake_task(void);
static int usb_diag_background_drain_due(void);
static TickType_t usb_diag_background_wait_ticks(void);
static void usb_diag_note_background_drain(void);
static void usb_diag_record_tx_complete(int32_t result);
#if (USB_DIAG_APDIAG_RELAY_ENABLED == 1)
static void usb_diag_on_legacy_byte(uint8_t ch);
static int usb_diag_legacy_service_once(void);
static void usb_diag_legacy_response_callback(const void *packet,
                                              size_t packet_len,
                                              uint32_t seq,
                                              uint32_t status,
                                              void *ctx);
static void usb_diag_legacy_abort(void);
#endif

static int usb_diag_in_poll_mode(void)
{
    return ((UsbHandleInfo.xUsbInitState == USB_POLL_MODE) ||
            (u560_crashdump_usb_poll_enabled() != 0)) ? 1 : 0;
}


static void usb_diag_barrier(void)
{
    __asm volatile("dmb sy" : : : "memory");
}

static TickType_t usb_diag_background_period_ticks(void)
{
    TickType_t ticks = pdMS_TO_TICKS(USB_DIAG_BACKGROUND_DRAIN_MS);

    return (ticks != 0U) ? ticks : 1U;
}

static TickType_t usb_diag_now_ticks(void)
{
    return (ulPortInterruptNesting != 0UL)
        ? xTaskGetTickCountFromISR()
        : xTaskGetTickCount();
}

static int usb_diag_tick_reached(TickType_t now, TickType_t due)
{
    return ((int32_t)((uint32_t)now - (uint32_t)due) >= 0) ? 1 : 0;
}

static int usb_diag_transport_configured(void)
{
    if (u560_usb_transport_ready() == 0)
    {
        return 0;
    }

    return (UsbHandleInfo.xUsbInitState == USB_INIT_DONE) ? 1 : 0;
}

static void usb_diag_wake_task(void)
{
    /* Fatal polling consumes the work itself; the scheduler is stopped. */
    if (usb_diag_in_poll_mode() != 0)
    {
        return;
    }
    if (s_diag_task != (TaskHandle_t)0)
    {
        if (ulPortInterruptNesting != 0UL)
        {
            BaseType_t higher_priority_task_woken = pdFALSE;

            vTaskNotifyGiveFromISR(s_diag_task, &higher_priority_task_woken);
            portYIELD_FROM_ISR(higher_priority_task_woken);
        }
        else
        {
            xTaskNotifyGive(s_diag_task);
        }
    }
}

static int usb_diag_background_drain_due(void)
{
    if (usb_diag_transport_configured() == 0)
    {
        return 0;
    }

    return usb_diag_tick_reached(usb_diag_now_ticks(), s_diag_next_drain_tick);
}

static void usb_diag_note_background_drain(void)
{
    s_diag_next_drain_tick = usb_diag_now_ticks() + usb_diag_background_period_ticks();
}

static TickType_t usb_diag_background_wait_ticks(void)
{
    TickType_t now = usb_diag_now_ticks();

    if (usb_diag_transport_configured() == 0)
    {
        return usb_diag_background_period_ticks();
    }

    if (usb_diag_tick_reached(now, s_diag_next_drain_tick) != 0)
    {
        return 0U;
    }

    return s_diag_next_drain_tick - now;
}

void usb_diag_kick(void)
{
    /* Keep the idle-flush deadline intact while allowing sealed pages to drain. */
    s_diag_drain_requested = 1U;
    usb_diag_wake_task();
}

static uint32_t usb_diag_queue_count(void)
{
    return (s_diag_queue_head >= s_diag_queue_tail)
        ? (s_diag_queue_head - s_diag_queue_tail)
        : (USB_DIAG_QUEUE_DEPTH - s_diag_queue_tail + s_diag_queue_head);
}

static int usb_diag_push_line(const char *line, size_t len)
{
    uint32_t next_head;
    usb_diag_cmd_t *slot;

    if ((line == (const char *)0) || (len == 0U))
    {
        return -1;
    }

    if (len >= USB_DIAG_CMD_MAX)
    {
        len = USB_DIAG_CMD_MAX - 1U;
    }

    next_head = (s_diag_queue_head + 1U) % USB_DIAG_QUEUE_DEPTH;
    if (next_head == s_diag_queue_tail)
    {
        return -2;
    }

    slot = &s_diag_queue[s_diag_queue_head];
    memcpy(slot->text, line, len);
    slot->text[len] = '\0';
    slot->len = (uint16_t)len;
    usb_diag_barrier();
    s_diag_queue_head = next_head;
    return 0;
}

static void usb_diag_accept_text_byte(uint8_t ch)
{
    if ((ch == '\r') || (ch == '\n'))
    {
        if (s_diag_rx_line_overflow != 0U)
        {
            /* Drop the whole line: running a truncated prefix would silently
             * diverge from what the operator believes was typed. */
            s_diag_rx_overflow_dropped++;
            s_diag_rx_notice_pending = 1U;
            s_diag_rx_len = 0U;
            s_diag_rx_line_overflow = 0U;
            return;
        }
        if (s_diag_rx_len != 0U)
        {
            if (usb_diag_push_line((const char *)s_diag_rx_line, s_diag_rx_len) != 0)
            {
                s_diag_push_dropped++;
                s_diag_rx_notice_pending = 1U;
            }
            s_diag_rx_len = 0U;
        }
        return;
    }

    if (s_diag_rx_len < (USB_DIAG_CMD_MAX - 1U))
    {
        s_diag_rx_line[s_diag_rx_len++] = ch;
        s_diag_rx_line[s_diag_rx_len] = '\0';
    }
    else
    {
        s_diag_rx_line_overflow = 1U;
    }
}

static void usb_diag_flush_binary_candidate_to_text(void)
{
    size_t i;

    for (i = 0U; i < s_diag_rx_frame_len; i++)
    {
        usb_diag_accept_text_byte(s_diag_rx_frame[i]);
    }
    s_diag_rx_frame_len = 0U;
    s_diag_rx_frame_expect = 0U;
    s_diag_binary_active = 0U;
}

static int usb_diag_binary_prefix_valid(void)
{
    static const uint8_t magic_bytes[4] = {'B', 'W', 'D', 'G'};
    size_t i;

    for (i = 0U; i < s_diag_rx_frame_len && i < sizeof(magic_bytes); i++)
    {
        if (s_diag_rx_frame[i] != magic_bytes[i])
        {
            return 0;
        }
    }

    return 1;
}

#if (USB_DIAG_APDIAG_RELAY_ENABLED == 1)
static int usb_diag_legacy_command_valid(uint32_t command)
{
    return ((command == USB_DIAG_LEGACY_A_OPEN) ||
            (command == USB_DIAG_LEGACY_A_CLSE) ||
            (command == USB_DIAG_LEGACY_A_WRTE)) ? 1 : 0;
}

static void usb_diag_legacy_reset_rx(void);

static void usb_diag_flush_legacy_candidate_to_text(void)
{
    size_t i;
    const uint8_t *candidate = (s_diag_legacy_rx_discard != 0U) ?
        (const uint8_t *)&s_diag_legacy_busy_header : s_diag_legacy_request;

    for (i = 0U; i < s_diag_legacy_rx_len; i++)
    {
        usb_diag_accept_text_byte(candidate[i]);
    }
    usb_diag_legacy_reset_rx();
}

static void usb_diag_legacy_reset_rx(void)
{
    s_diag_legacy_rx_len = 0U;
    s_diag_legacy_rx_expect = 0U;
    s_diag_legacy_rx_active = 0U;
    s_diag_legacy_rx_discard = 0U;
}

static int usb_diag_legacy_validate_header(const usb_diag_legacy_msg_header_t *header)
{
    if ((header == NULL) ||
        (usb_diag_legacy_command_valid(header->command) == 0) ||
        (header->magic != (header->command ^ 0xFFFFFFFFU)) ||
        (header->data_length >
         (U560_APDIAG_MAX_PACKET - sizeof(usb_diag_legacy_msg_header_t))))
    {
        return -1;
    }

    if ((header->command == USB_DIAG_LEGACY_A_WRTE) &&
        (header->data_length < sizeof(usb_diag_legacy_bll_header_t)))
    {
        return -1;
    }

    if ((header->command != USB_DIAG_LEGACY_A_WRTE) &&
        ((header->data_length != 0U) || (header->data_crc32 != 0U)))
    {
        return -1;
    }

    return 0;
}

static int usb_diag_legacy_validate_packet(const uint8_t *packet, size_t packet_len)
{
    const usb_diag_legacy_msg_header_t *header;
    const usb_diag_legacy_bll_header_t *bll;

    if ((packet == NULL) || (packet_len < sizeof(*header)))
    {
        return -1;
    }

    header = (const usb_diag_legacy_msg_header_t *)packet;
    if ((usb_diag_legacy_validate_header(header) != 0) ||
        (packet_len != (sizeof(*header) + (size_t)header->data_length)) ||
        (usb_diag_crc32(packet + sizeof(*header), header->data_length, 0U) !=
         header->data_crc32))
    {
        return -1;
    }

    if (header->command != USB_DIAG_LEGACY_A_WRTE)
    {
        return 0;
    }

    bll = (const usb_diag_legacy_bll_header_t *)(packet + sizeof(*header));
    return (bll->data_size ==
            (header->data_length - sizeof(usb_diag_legacy_bll_header_t))) ? 0 : -1;
}

static void usb_diag_on_legacy_byte(uint8_t ch)
{
    usb_diag_legacy_msg_header_t *header;

    if (s_diag_legacy_rx_len >= sizeof(s_diag_legacy_request))
    {
        usb_diag_legacy_reset_rx();
        return;
    }

    if (s_diag_legacy_rx_discard != 0U)
    {
        if (s_diag_legacy_rx_len < sizeof(s_diag_legacy_busy_header))
        {
            ((uint8_t *)&s_diag_legacy_busy_header)[s_diag_legacy_rx_len] = ch;
        }
    }
    else
    {
        s_diag_legacy_request[s_diag_legacy_rx_len] = ch;
    }
    s_diag_legacy_rx_len++;
    if (s_diag_legacy_rx_len < sizeof(usb_diag_legacy_msg_header_t))
    {
        return;
    }

    header = (s_diag_legacy_rx_discard != 0U) ?
        &s_diag_legacy_busy_header :
        (usb_diag_legacy_msg_header_t *)s_diag_legacy_request;
    if (s_diag_legacy_rx_expect == 0U)
    {
        if (usb_diag_legacy_validate_header(header) != 0)
        {
            /* It was an ordinary CLI line beginning with O/C/W, not CP V1. */
            usb_diag_flush_legacy_candidate_to_text();
            return;
        }
        s_diag_legacy_rx_expect = sizeof(*header) + (size_t)header->data_length;
    }

    if (s_diag_legacy_rx_len < s_diag_legacy_rx_expect)
    {
        return;
    }

    if (s_diag_legacy_rx_discard != 0U)
    {
        usb_diag_legacy_reset_rx();
        return;
    }

    if ((usb_diag_legacy_validate_packet(s_diag_legacy_request,
                                         s_diag_legacy_rx_len) == 0) &&
        (s_diag_legacy_state == USB_DIAG_LEGACY_IDLE))
    {
        uint32_t saved_interrupt_mask = 0U;

        if (ulPortInterruptNesting != 0UL)
        {
            saved_interrupt_mask = taskENTER_CRITICAL_FROM_ISR();
        }
        else
        {
            taskENTER_CRITICAL();
        }

        if (s_diag_legacy_state == USB_DIAG_LEGACY_IDLE)
        {
            s_diag_legacy_request_len = s_diag_legacy_rx_len;
            usb_diag_barrier();
            s_diag_legacy_state = USB_DIAG_LEGACY_REQUEST_PENDING;
        }

        if (ulPortInterruptNesting != 0UL)
        {
            taskEXIT_CRITICAL_FROM_ISR(saved_interrupt_mask);
        }
        else
        {
            taskEXIT_CRITICAL();
        }
    }

    usb_diag_legacy_reset_rx();
}

static void usb_diag_legacy_abort(void)
{
    uint32_t saved_interrupt_mask = 0U;
    uint32_t seq;

    if (ulPortInterruptNesting != 0UL)
    {
        saved_interrupt_mask = taskENTER_CRITICAL_FROM_ISR();
    }
    else
    {
        taskENTER_CRITICAL();
    }
    seq = s_diag_legacy_expected_seq;
    s_diag_legacy_state = USB_DIAG_LEGACY_IDLE;
    s_diag_legacy_expected_seq = 0U;
    s_diag_legacy_request_len = 0U;
    s_diag_legacy_response_len = 0U;
    s_diag_legacy_at_token = 0U;
    if (ulPortInterruptNesting != 0UL)
    {
        taskEXIT_CRITICAL_FROM_ISR(saved_interrupt_mask);
    }
    else
    {
        taskEXIT_CRITICAL();
    }

    if (ulPortInterruptNesting != 0UL)
    {
        u560_apdiag_bridge_cancel_response_from_isr(seq);
    }
    else
    {
        u560_apdiag_bridge_cancel_response(seq);
    }
}

int usb_diag_legacy_at_response_write(uint32_t token,
                                      const uint8_t *data,
                                      size_t len)
{
    size_t capacity = sizeof(s_diag_legacy_response) -
                      sizeof(usb_diag_legacy_packet_header_t) -
                      sizeof(uint32_t);

    taskENTER_CRITICAL();
    if ((s_diag_legacy_state != USB_DIAG_LEGACY_WAITING_AT) ||
        (token != s_diag_legacy_at_token))
    {
        taskEXIT_CRITICAL();
        return -1;
    }
    if (len > capacity - s_diag_legacy_at_payload_len)
    {
        s_diag_legacy_at_overflow = 1U;
        taskEXIT_CRITICAL();
        return -1;
    }

    memcpy(s_diag_legacy_response + sizeof(usb_diag_legacy_packet_header_t) +
           sizeof(uint32_t) + s_diag_legacy_at_payload_len, data, len);
    s_diag_legacy_at_payload_len += len;
    taskEXIT_CRITICAL();
    return 0;
}

void usb_diag_legacy_at_response_complete(uint32_t token)
{
    static const uint8_t error[] = "\r\nERROR\r\n";
    usb_diag_legacy_packet_header_t *response =
        (usb_diag_legacy_packet_header_t *)s_diag_legacy_response;

    taskENTER_CRITICAL();
    if ((s_diag_legacy_state != USB_DIAG_LEGACY_WAITING_AT) ||
        (token != s_diag_legacy_at_token))
    {
        taskEXIT_CRITICAL();
        return;
    }
    if ((s_diag_legacy_at_payload_len == 0U) ||
        (s_diag_legacy_at_overflow != 0U))
    {
        memcpy(s_diag_legacy_response + sizeof(*response) + sizeof(uint32_t),
               error, sizeof(error) - 1U);
        s_diag_legacy_at_payload_len = sizeof(error) - 1U;
    }
    {
        uint32_t cmd_len = (uint32_t)s_diag_legacy_at_payload_len;

        memcpy(s_diag_legacy_response + sizeof(*response),
               &cmd_len, sizeof(cmd_len));
        response->bll.data_size = sizeof(cmd_len) + cmd_len;
    }
    response->head.data_length = sizeof(response->bll) +
                                 response->bll.data_size;
    s_diag_legacy_response_len = sizeof(*response) + response->bll.data_size;
    /* The diag task computes the CRC and owns USB transmission. */
    s_diag_legacy_state = USB_DIAG_LEGACY_RESPONSE_PENDING;
    taskEXIT_CRITICAL();
    usb_diag_wake_task();
}

static void usb_diag_legacy_response_callback(const void *packet,
                                              size_t packet_len,
                                              uint32_t seq,
                                              uint32_t status,
                                              void *ctx)
{
    uint32_t state;

    (void)ctx;

    if ((packet == NULL) || (packet_len > sizeof(s_diag_legacy_response)))
    {
        return;
    }

    taskENTER_CRITICAL();
    state = s_diag_legacy_state;
    if ((state != USB_DIAG_LEGACY_SENDING) &&
        ((state != USB_DIAG_LEGACY_WAITING_CP) ||
         (seq != s_diag_legacy_expected_seq)))
    {
        taskEXIT_CRITICAL();
        return;
    }

    if (packet_len == 0U)
    {
        /* CP reports an adapter/dispatch failure without a legacy V1 frame. */
        s_diag_legacy_expected_seq = 0U;
        s_diag_legacy_state = USB_DIAG_LEGACY_IDLE;
        taskEXIT_CRITICAL();
        io_printf("usb diag: CP legacy request failed seq=%lu status=%lu\r\n",
                  (unsigned long)seq, (unsigned long)status);
        return;
    }

    /* Reserve the response buffer before copying outside the critical section. */
    s_diag_legacy_state = USB_DIAG_LEGACY_RESPONSE_SENDING;
    taskEXIT_CRITICAL();

    memcpy(s_diag_legacy_response, packet, packet_len);
    usb_diag_barrier();

    taskENTER_CRITICAL();
    if (s_diag_legacy_state == USB_DIAG_LEGACY_RESPONSE_SENDING)
    {
        s_diag_legacy_response_len = packet_len;
        s_diag_legacy_expected_seq = 0U;
        s_diag_legacy_state = USB_DIAG_LEGACY_RESPONSE_PENDING;
    }
    taskEXIT_CRITICAL();
    usb_diag_wake_task();
}

static int usb_diag_legacy_service_once(void)
{
    uint32_t state;
    uint32_t seq = 0U;
    uint32_t at_token = 0U;
    size_t request_len = 0U;
    size_t response_len = 0U;
    int cancel_response = 0;
    int rc;

    taskENTER_CRITICAL();
    state = s_diag_legacy_state;
    if (state == USB_DIAG_LEGACY_REQUEST_PENDING)
    {
        s_diag_legacy_state = USB_DIAG_LEGACY_SENDING;
        request_len = s_diag_legacy_request_len;
    }
    else if (state == USB_DIAG_LEGACY_RESPONSE_PENDING)
    {
        s_diag_legacy_state = USB_DIAG_LEGACY_RESPONSE_SENDING;
        response_len = s_diag_legacy_response_len;
        at_token = s_diag_legacy_at_token;
    }
    taskEXIT_CRITICAL();

    if (state == USB_DIAG_LEGACY_REQUEST_PENDING)
    {
        const usb_diag_legacy_packet_header_t *request =
            (const usb_diag_legacy_packet_header_t *)s_diag_legacy_request;

        taskENTER_CRITICAL();
        if (s_diag_legacy_state != USB_DIAG_LEGACY_SENDING)
        {
            taskEXIT_CRITICAL();
            return 1;
        }
        if ((request->head.command == USB_DIAG_LEGACY_A_WRTE) &&
            (request->bll.primary_cmd == USB_DIAG_LEGACY_PRIMARY_PLAT) &&
            (request->bll.sub_cmd == USB_DIAG_LEGACY_PLAT_SUBCMD_AT))
        {
            usb_diag_legacy_packet_header_t *response =
                (usb_diag_legacy_packet_header_t *)s_diag_legacy_response;
            uint32_t token;

            token = ++s_diag_legacy_at_next_token;
            if (token == 0U)
            {
                token = ++s_diag_legacy_at_next_token;
            }
            memcpy(response, request, sizeof(*request));
            response->head.src_chanid = request->head.dst_chanid;
            response->head.dst_chanid = request->head.src_chanid;
            s_diag_legacy_at_token = token;
            s_diag_legacy_at_payload_len = 0U;
            s_diag_legacy_at_overflow = 0U;
            s_diag_legacy_state = USB_DIAG_LEGACY_WAITING_AT;
            rc = -1;
#if ENABLE_U560_UART_AT
            /* The length-prefixed payload belongs to RX until the lock is released. */
            const uint8_t *payload = s_diag_legacy_request + sizeof(*request);
            uint32_t length;
            if (request->bll.data_size >= sizeof(length))
            {
                memcpy(&length, payload, sizeof(length));
                if (length == request->bll.data_size - sizeof(length) && !usb_diag_in_poll_mode())
                {
                    rc = uart_at_on_diag_line((const char *)payload + sizeof(length), length, token);
                }
            }
#endif
            taskEXIT_CRITICAL();
            if (rc != 0)
            {
                usb_diag_legacy_at_response_complete(token);
            }
            return 1;
        }
        taskEXIT_CRITICAL();

        rc = u560_apdiag_bridge_send(s_diag_legacy_request,
                                     request_len,
                                     &seq);
        taskENTER_CRITICAL();
        if (rc != 0)
        {
            if (s_diag_legacy_state == USB_DIAG_LEGACY_SENDING)
            {
                s_diag_legacy_state = USB_DIAG_LEGACY_IDLE;
                s_diag_legacy_request_len = 0U;
            }
        }
        else
        {
            s_diag_legacy_request_len = 0U;
            if (s_diag_legacy_state == USB_DIAG_LEGACY_SENDING)
            {
                s_diag_legacy_expected_seq = seq;
                s_diag_legacy_state = USB_DIAG_LEGACY_WAITING_CP;
            }
            else
            {
                /* USB disconnected while the request was entering CP. */
                cancel_response = 1;
            }
        }
        taskEXIT_CRITICAL();
        if (cancel_response != 0)
        {
            u560_apdiag_bridge_cancel_response(seq);
        }
        return 1;
    }
    if (state == USB_DIAG_LEGACY_RESPONSE_PENDING)
    {
        if (at_token != 0U)
        {
            usb_diag_legacy_packet_header_t *response =
                (usb_diag_legacy_packet_header_t *)s_diag_legacy_response;

            response->head.data_crc32 =
                usb_diag_crc32(&response->bll, response->head.data_length, 0U);
        }
        taskENTER_CRITICAL();
        if ((s_diag_legacy_state != USB_DIAG_LEGACY_RESPONSE_SENDING) ||
            (at_token != s_diag_legacy_at_token))
        {
            taskEXIT_CRITICAL();
            return 1;
        }
        taskEXIT_CRITICAL();
        rc = usb_diag_send_buffer(s_diag_legacy_response, response_len);
        taskENTER_CRITICAL();
        if (s_diag_legacy_state == USB_DIAG_LEGACY_RESPONSE_SENDING)
        {
            s_diag_legacy_response_len = 0U;
            s_diag_legacy_at_token = 0U;
            s_diag_legacy_state = USB_DIAG_LEGACY_IDLE;
        }
        taskEXIT_CRITICAL();
        if (rc != 0)
        {
            io_printf("usb diag: legacy response USB send failed %d\r\n", rc);
        }
        return 1;
    }

    return 0;
}
#else
int usb_diag_legacy_at_response_write(uint32_t token,
                                      const uint8_t *data,
                                      size_t len)
{
    (void)token;
    (void)data;
    (void)len;
    return -1;
}

void usb_diag_legacy_at_response_complete(uint32_t token)
{
    (void)token;
}
#endif

static void usb_diag_on_binary_byte(uint8_t ch)
{
    usb_diag_v1_frame_header_t *header;
    uint32_t crc;
    uint8_t *payload;

    if (s_diag_rx_frame_len >= sizeof(s_diag_rx_frame))
    {
        usb_diag_flush_binary_candidate_to_text();
        return;
    }

    s_diag_rx_frame[s_diag_rx_frame_len++] = ch;
    if (!usb_diag_binary_prefix_valid())
    {
        usb_diag_flush_binary_candidate_to_text();
        return;
    }

    if (s_diag_rx_frame_len < sizeof(usb_diag_v1_frame_header_t))
    {
        return;
    }

    header = (usb_diag_v1_frame_header_t *)&s_diag_rx_frame[0];
    if (s_diag_rx_frame_expect == 0U)
    {
        if (usb_diag_v1_validate_header(header, USB_DIAG_RX_FRAME_MAX - USB_DIAG_V1_HEADER_LEN) != 0)
        {
            s_diag_nack_pending = 1U;
            usb_diag_flush_binary_candidate_to_text();
            return;
        }
        s_diag_rx_frame_expect = (size_t)USB_DIAG_V1_HEADER_LEN + (size_t)header->payload_len;
    }

    if (s_diag_rx_frame_len < s_diag_rx_frame_expect)
    {
        return;
    }

    payload = &s_diag_rx_frame[USB_DIAG_V1_HEADER_LEN];
    crc = usb_diag_crc32(payload, (size_t)header->payload_len, 0U);
    if (crc != header->payload_crc32)
    {
        s_diag_nack_pending = 1U;
    }
    else
    {
        usb_diag_process_frame(header, payload);
    }

    s_diag_rx_frame_len = 0U;
    s_diag_rx_frame_expect = 0U;
    s_diag_binary_active = 0U;
}

void usb_diag_on_rx(const uint8_t *data, size_t len)
{
    size_t i;

    if ((data == (const uint8_t *)0) || (len == 0U))
    {
        return;
    }

    for (i = 0U; i < len; i++)
    {
        uint8_t ch = data[i];

#if (USB_DIAG_APDIAG_RELAY_ENABLED == 1)
        if ((s_diag_legacy_rx_active != 0U) ||
            ((s_diag_binary_active == 0U) &&
             (s_diag_rx_len == 0U) &&
             ((ch == (uint8_t)'O') || (ch == (uint8_t)'C') || (ch == (uint8_t)'W'))))
        {
            if (s_diag_legacy_rx_active == 0U)
            {
                s_diag_legacy_rx_discard =
                    (s_diag_legacy_state != USB_DIAG_LEGACY_IDLE) ? 1U : 0U;
            }
            s_diag_legacy_rx_active = 1U;
            usb_diag_on_legacy_byte(ch);
            continue;
        }
#endif

        if ((s_diag_binary_active != 0U) ||
            ((s_diag_rx_len == 0U) && (ch == (uint8_t)'B')))
        {
            s_diag_binary_active = 1U;
            usb_diag_on_binary_byte(ch);
            continue;
        }

        usb_diag_accept_text_byte(ch);
    }

    usb_diag_wake_task();
}

void usb_diag_on_tx_done(uint32_t requested_bytes, uint32_t bytes_txed)
{
    int32_t result = ((requested_bytes == s_diag_tx_active_length) &&
                      (bytes_txed == s_diag_tx_active_length)) ? 0 : -3;

    usb_diag_record_tx_complete(result);
    s_diag_tx_busy = 0U;
    s_diag_tx_result = result;
    usb_diag_barrier();
    usb_diag_wake_task();
}

static uint32_t usb_diag_now_ms(void)
{
    return (uint32_t)(usb_diag_now_ticks() * (TickType_t)portTICK_PERIOD_MS);
}

static int usb_diag_ms_reached(uint32_t now_ms, uint32_t due_ms)
{
    return ((int32_t)(now_ms - due_ms) >= 0) ? 1 : 0;
}

static int usb_diag_check_aplog_attach_timeout(void)
{
    uint32_t deadline_ms = s_diag_aplog_attach_deadline_ms;
    uint32_t now_ms;

    if ((deadline_ms == 0U) || (s_diag_aplog_attach_timed_out != 0U))
    {
        return 0;
    }

    now_ms = usb_diag_now_ms();
    if (usb_diag_ms_reached(now_ms, deadline_ms) == 0)
    {
        return 0;
    }

    ap_diag_log_backend_set_usb_drain_paused(0U);
    s_diag_aplog_attach_ack_pending = 0U;
    s_diag_aplog_attach_prepared = 0U;
    s_diag_aplog_attach_session = 0U;
    s_diag_aplog_attach_deadline_ms = 0U;
    s_diag_aplog_attach_timed_out = 1U;
    s_diag_aplog_attach_timeout_count++;
    s_diag_aplog_attach_last_timeout_ms = now_ms;
    usb_diag_kick();
    return 1;
}

static void usb_diag_record_tx_complete(int32_t result)
{
    usb_diag_tx_history_record_t *record;
    uint32_t now_ms;
    uint32_t completion_ms;

    if (s_diag_tx_active_sequence == 0U)
    {
        return;
    }

    now_ms = usb_diag_now_ms();
    completion_ms = now_ms - s_diag_tx_active_submit_ms;
    record = &s_diag_tx_history[s_diag_tx_history_write_index];
    record->sequence = s_diag_tx_active_sequence;
    record->submit_ms = s_diag_tx_active_submit_ms;
    record->complete_ms = now_ms;
    record->length = s_diag_tx_active_length;
    record->result = result;
    s_diag_tx_history_write_index = (s_diag_tx_history_write_index + 1U)
        % USB_DIAG_TX_HISTORY_DEPTH;
    if (s_diag_tx_history_count < USB_DIAG_TX_HISTORY_DEPTH)
    {
        s_diag_tx_history_count++;
    }

    if (result == 0)
    {
        s_diag_tx_complete_count++;
        s_diag_tx_last_completion_ms = completion_ms;
        if (completion_ms > s_diag_tx_max_completion_ms)
        {
            s_diag_tx_max_completion_ms = completion_ms;
        }
        if (s_diag_tx_last_complete_at_ms != 0U)
        {
            uint32_t interval_ms = now_ms - s_diag_tx_last_complete_at_ms;

            s_diag_tx_last_completion_interval_ms = interval_ms;
            if (interval_ms > s_diag_tx_max_completion_interval_ms)
            {
                s_diag_tx_max_completion_interval_ms = interval_ms;
            }
        }
        s_diag_tx_last_complete_at_ms = now_ms;
    }
    else if (result == -1)
    {
        s_diag_tx_submit_failures++;
    }
    else if (result == -2)
    {
        s_diag_tx_transport_aborts++;
    }
    else if (result == -3)
    {
        s_diag_tx_short_completions++;
    }

    s_diag_tx_active_sequence = 0U;
}

void usb_diag_set_port_open(uint32_t open)
{
    if (open != 0U)
    {
        if ((s_diag_aplog_attach_deadline_ms == 0U) &&
            (s_diag_aplog_host_state == APLOG_HOST_CLOSED))
        {
            s_diag_aplog_host_state = APLOG_HOST_DTR;
            ap_diag_log_backend_set_usb_drain_paused(0U);
            usb_diag_kick();
        }
        return;
    }

    if (ap_diag_log_backend_usb_cmd_enabled() != 0U)
    {
        ap_diag_log_backend_set_usb_drain_paused(1U);
    }
    s_diag_aplog_attach_ack_pending = 0U;
    s_diag_aplog_attach_prepared = 0U;
    s_diag_aplog_host_state = APLOG_HOST_CLOSED;
    s_diag_aplog_attach_prepare_ms = 0U;
    s_diag_aplog_attach_session = 0U;
    s_diag_aplog_attach_deadline_ms = 0U;
    s_diag_aplog_attach_timed_out = 0U;
    s_diag_aplog_attach_legacy_deadline_ms = 0U;
}

void usb_diag_port_reset(int from_isr)
{
    (void)from_isr;
    s_diag_at_rsp_tail = s_diag_at_rsp_head;
    s_diag_rx_len = 0U;
    s_diag_rx_line_overflow = 0U;
    s_diag_rx_frame_len = 0U;
    s_diag_rx_frame_expect = 0U;
    s_diag_binary_active = 0U;
#if (USB_DIAG_APDIAG_RELAY_ENABLED == 1)
    if (s_diag_legacy_at_token != 0U)
    {
        s_diag_legacy_at_token = 0U;
        s_diag_legacy_state = USB_DIAG_LEGACY_IDLE;
    }
#endif
    usb_diag_set_port_open(0U);
    /* Stopped endpoints cannot complete an outstanding IN transfer. */
    usb_diag_record_tx_complete(-2);
    s_diag_tx_result = -2;
    s_diag_tx_busy = 0U;
    usb_diag_barrier();
    usb_diag_wake_task();
}

void usb_diag_on_transport_down(void)
{
    usb_diag_port_reset(ulPortInterruptNesting != 0U);
    s_diag_aplog_fetch_request_pending = 0U;
    s_diag_aplog_fetch_request_id = 0U;
    ap_diag_scheduler_cancel_aplog_fetch();
    /* Drop stale cli-window mirror bytes from the previous session. */
    taskENTER_CRITICAL();
    s_cli_mirror_head = 0U;
    s_cli_mirror_tail = 0U;
    taskEXIT_CRITICAL();
#if (USB_DIAG_APDIAG_RELAY_ENABLED == 1)
    usb_diag_legacy_abort();
    usb_diag_legacy_reset_rx();
#endif
    usb_diag_barrier();
    usb_diag_wake_task();
}

static void usb_diag_poll_usb_once(void)
{
    if (UsbInstance.PrivateData != NULL)
    {
        UsbPollHandler(UsbHandleInfo.xUsbInstancePtr);
    }
}

static int usb_diag_wait_for_tx(void)
{
    while (s_diag_tx_busy != 0U)
    {
        if (usb_diag_in_poll_mode() != 0)
        {
            usb_diag_poll_usb_once();
        }
        else
        {
            /* Completion/disconnect ISR wakes us; do not quantize TX on ticks. */
            (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        }
    }

    return (int)s_diag_tx_result;
}

static int usb_diag_send_transfer(const uint8_t *buf, size_t len)
{
    int rc;

    if ((buf == (const uint8_t *)0) || (len == 0U))
    {
        return 0;
    }

    if (s_diag_tx_busy != 0U)
    {
        rc = usb_diag_wait_for_tx();
        if (rc != 0)
        {
            return rc;
        }
    }

    if (len > USB_DIAG_TX_MAX_TRANSFER)
    {
        return -3;
    }

    /*
     * The caller keeps buf alive until this asynchronous transfer completes.
     * APLog pages are therefore submitted directly instead of being copied to
     * a 512-byte non-cacheable staging buffer.
     */
    bsp_dcache_clean_range((uintptr_t)buf, len);
    usb_diag_barrier();
    s_diag_tx_active_sequence = ++s_diag_tx_submit_count;
    s_diag_tx_active_submit_ms = usb_diag_now_ms();
    s_diag_tx_active_length = (uint32_t)len;
    s_diag_tx_submitted_bytes += (uint32_t)len;
    if ((uint32_t)len > s_diag_tx_max_transfer_bytes)
    {
        s_diag_tx_max_transfer_bytes = (uint32_t)len;
    }
    s_diag_tx_result = 0;
    s_diag_tx_busy = 1U;
    if (EpBufferSend(UsbInstance.PrivateData, usb_diag_in_ep(), (u8 *)buf, (u32)len) != XST_SUCCESS)
    {
        usb_diag_record_tx_complete(-1);
        s_diag_tx_busy = 0U;
        s_diag_tx_result = -1;
        return -1;
    }

    return usb_diag_wait_for_tx();
}

void usb_diag_get_tx_stats(usb_diag_tx_stats_t *stats)
{
    if (stats == (usb_diag_tx_stats_t *)0)
    {
        return;
    }

    taskENTER_CRITICAL();
    stats->submit_count = s_diag_tx_submit_count;
    stats->complete_count = s_diag_tx_complete_count;
    stats->short_completions = s_diag_tx_short_completions;
    stats->submit_failures = s_diag_tx_submit_failures;
    stats->transport_aborts = s_diag_tx_transport_aborts;
    stats->submitted_bytes = s_diag_tx_submitted_bytes;
    stats->max_transfer_bytes = s_diag_tx_max_transfer_bytes;
    stats->max_completion_ms = s_diag_tx_max_completion_ms;
    stats->last_completion_ms = s_diag_tx_last_completion_ms;
    stats->max_completion_interval_ms = s_diag_tx_max_completion_interval_ms;
    stats->last_completion_interval_ms = s_diag_tx_last_completion_interval_ms;
    stats->history_count = s_diag_tx_history_count;
    taskEXIT_CRITICAL();
}

void usb_diag_get_aplog_attach_stats(usb_diag_aplog_attach_stats_t *stats)
{
    if (stats == (usb_diag_aplog_attach_stats_t *)0)
    {
        return;
    }

    taskENTER_CRITICAL();
    stats->usb_cmd_enabled = ap_diag_log_backend_usb_cmd_enabled();
    stats->usb_runtime_enabled = ap_diag_log_backend_usb_runtime_enabled();
    stats->usb_drain_paused = ap_diag_log_backend_usb_drain_paused();
    stats->ack_pending = s_diag_aplog_attach_ack_pending;
    stats->nonce = s_diag_aplog_attach_nonce;
    stats->session = s_diag_aplog_attach_session;
    stats->prepared = s_diag_aplog_attach_prepared;
    stats->host_ready = usb_diag_aplog_host_ready();
    stats->deadline_ms = s_diag_aplog_attach_deadline_ms;
    stats->timed_out = s_diag_aplog_attach_timed_out;
    stats->timeout_count = s_diag_aplog_attach_timeout_count;
    stats->last_timeout_ms = s_diag_aplog_attach_last_timeout_ms;
    stats->legacy_deadline_ms = s_diag_aplog_attach_legacy_deadline_ms;
    stats->legacy_count = s_diag_aplog_attach_legacy_count;
    stats->last_legacy_ms = s_diag_aplog_attach_last_legacy_ms;
    taskEXIT_CRITICAL();
}

uint32_t usb_diag_aplog_host_ready(void)
{
    return s_diag_aplog_host_state != APLOG_HOST_CLOSED;
}

uint32_t usb_diag_aplog_host_attached(void)
{
    return s_diag_aplog_host_state == APLOG_HOST_ATTACHED;
}

uint32_t usb_diag_aplog_attach_pending(void)
{
    uint32_t pending;

    /* Task-context query on the single-core AP. Keep USB RX/reset callbacks
     * and task preemption from interleaving these reads; attach commands run
     * from USB RX, while protocol timeout cleanup runs in the diag task. */
    taskENTER_CRITICAL();
    pending = (usb_diag_transport_configured() != 0) &&
        (s_diag_aplog_host_state == APLOG_HOST_CLOSED) &&
        (s_diag_aplog_attach_timed_out == 0U) &&
        (s_diag_aplog_attach_deadline_ms != 0U) &&
        (usb_diag_ms_reached(usb_diag_now_ms(), s_diag_aplog_attach_deadline_ms) == 0);
    taskEXIT_CRITICAL();
    return pending;
}

uint32_t usb_diag_tx_history_count(void)
{
    uint32_t count;

    taskENTER_CRITICAL();
    count = s_diag_tx_history_count;
    taskEXIT_CRITICAL();
    return count;
}

int usb_diag_get_tx_history_record(uint32_t recent_index,
                                   usb_diag_tx_history_record_t *record)
{
    uint32_t index;

    if (record == (usb_diag_tx_history_record_t *)0)
    {
        return -1;
    }

    taskENTER_CRITICAL();
    if (recent_index >= s_diag_tx_history_count)
    {
        taskEXIT_CRITICAL();
        return -1;
    }
    index = (s_diag_tx_history_write_index + USB_DIAG_TX_HISTORY_DEPTH - 1U - recent_index)
        % USB_DIAG_TX_HISTORY_DEPTH;
    *record = s_diag_tx_history[index];
    taskEXIT_CRITICAL();
    return 0;
}

static uint8_t usb_diag_in_ep(void)
{
    return USB_DIAG_IN_EP;
}

static int usb_diag_send_buffer(const uint8_t *buf, size_t len)
{
    size_t offset = 0U;
    int rc;

    if ((buf == (const uint8_t *)0) || (len == 0U))
    {
        return 0;
    }

    if (((uintptr_t)buf & (USB_DIAG_TX_ALIGN - 1U)) != 0U)
    {
        size_t prefix_len = USB_DIAG_TX_ALIGN - ((uintptr_t)buf & (USB_DIAG_TX_ALIGN - 1U));

        if (prefix_len > len)
        {
            prefix_len = len;
        }
        memcpy(s_diag_tx_align_prefix, buf, prefix_len);
        rc = usb_diag_send_transfer(s_diag_tx_align_prefix, prefix_len);
        if (rc != 0)
        {
            return rc;
        }
        offset = prefix_len;
    }

    while (offset < len)
    {
        size_t chunk = len - offset;

        if (chunk > USB_DIAG_TX_MAX_TRANSFER)
        {
            chunk = USB_DIAG_TX_MAX_TRANSFER;
        }

        rc = usb_diag_send_transfer(buf + offset, chunk);
        if (rc != 0)
        {
            return rc;
        }
        offset += chunk;
    }

    return 0;
}

int usb_diag_send_frame(uint8_t type,
                        uint16_t object,
                        uint16_t schema,
                        uint16_t flags,
                        const void *payload,
                        size_t payload_len)
{
    uint32_t seq;
    int rc;

    seq = s_diag_tx_seq + 1U;
    rc = usb_diag_send_frame_ex(type,
                                object,
                                schema,
                                flags,
                                s_diag_session_id,
                                seq,
                                payload,
                                payload_len);
    if (rc == 0)
    {
        s_diag_tx_seq = seq;
    }

    return rc;
}

int usb_diag_send_frame_ex(uint8_t type,
                           uint16_t object,
                           uint16_t schema,
                           uint16_t flags,
                           uint32_t session_id,
                           uint32_t seq,
                           const void *payload,
                           size_t payload_len)
{
    usb_diag_v1_frame_header_t header;
    uint32_t crc;

    if ((payload == NULL) && (payload_len != 0U))
    {
        return -1;
    }
    if (payload_len > 0xFFFFFFFFUL)
    {
        return -2;
    }
    if (u560_usb_transport_ready() == 0)
    {
        return -3;
    }

    crc = usb_diag_crc32(payload, payload_len, 0U);
    usb_diag_v1_fill_header(&header,
                            type,
                            object,
                            schema,
                            flags,
                            session_id,
                            seq,
                            (uint32_t)payload_len,
                            crc);

    if (usb_diag_send_buffer((const uint8_t *)&header, sizeof(header)) != 0)
    {
        return -4;
    }
    if (payload_len != 0U)
    {
        if (usb_diag_send_buffer((const uint8_t *)payload, payload_len) != 0)
        {
            return -5;
        }
    }

    return 0;
}

int usb_diag_send_frame_inplace(uint8_t type,
                                uint16_t object,
                                uint16_t schema,
                                uint16_t flags,
                                uint8_t *frame,
                                size_t payload_len)
{
    uint32_t seq;
    int rc;

    seq = s_diag_tx_seq + 1U;
    rc = usb_diag_send_frame_ex_inplace(type,
                                        object,
                                        schema,
                                        flags,
                                        s_diag_session_id,
                                        seq,
                                        frame,
                                        payload_len);
    if (rc == 0)
    {
        s_diag_tx_seq = seq;
    }

    return rc;
}

int usb_diag_send_frame_ex_inplace(uint8_t type,
                                   uint16_t object,
                                   uint16_t schema,
                                   uint16_t flags,
                                   uint32_t session_id,
                                   uint32_t seq,
                                   uint8_t *frame,
                                   size_t payload_len)
{
    usb_diag_v1_frame_header_t header;
    usb_diag_v1_page_profile_t profile;
    uint32_t crc;

    if (frame == NULL)
    {
        return -1;
    }
    if (payload_len > (USB_DIAG_TX_MAX_TRANSFER - USB_DIAG_V1_PAGE_HEADER_LEN))
    {
        return -2;
    }
    if (u560_usb_transport_ready() == 0)
    {
        return -3;
    }

    crc = usb_diag_crc32(frame + USB_DIAG_V1_PAGE_HEADER_LEN, payload_len, 0U);
    usb_diag_v1_fill_header(&header,
                            type,
                            object,
                            schema,
                            flags,
                            session_id,
                            seq,
                            (uint32_t)payload_len,
                            crc);
    header.header_len = USB_DIAG_V1_PAGE_HEADER_LEN;
    memcpy(frame, &header, sizeof(header));
    memset(&profile, 0, sizeof(profile));
    profile.magic = USB_DIAG_V1_PAGE_PROFILE_MAGIC;
    profile.version = USB_DIAG_V1_PAGE_PROFILE_VERSION;
    profile.profile_len = (uint16_t)sizeof(profile);
    profile.submit_ms = usb_diag_now_ms();
    profile.submit_id = s_diag_tx_submit_count + 1U;
    profile.completed_count = s_diag_tx_complete_count;
    profile.previous_latency_ms = s_diag_tx_last_completion_ms;
    profile.previous_interval_ms = s_diag_tx_last_completion_interval_ms;
    memcpy(frame + sizeof(header), &profile, sizeof(profile));

    /* The header and page payload share one cache-cleaned DMA range. */
    if (usb_diag_send_transfer(frame, USB_DIAG_V1_PAGE_HEADER_LEN + payload_len) != 0)
    {
        return -4;
    }

    return 0;
}

int usb_diag_send_frame_v2(uint8_t type,
                           uint16_t object,
                           uint16_t schema,
                           const void *payload,
                           size_t payload_len)
{
    usb_diag_v2_frame_header_t header;

    if ((payload == NULL) && (payload_len != 0U))
    {
        return -1;
    }
    if (payload_len > 0xFFFFUL)
    {
        return -2;
    }
    if (u560_usb_transport_ready() == 0)
    {
        return -3;
    }

    usb_diag_v2_fill_header(&header, type, object, schema, (uint16_t)payload_len);

    if (usb_diag_send_buffer((const uint8_t *)&header, sizeof(header)) != 0)
    {
        return -4;
    }
    if (payload_len != 0U)
    {
        if (usb_diag_send_buffer((const uint8_t *)payload, payload_len) != 0)
        {
            return -5;
        }
    }

    return 0;
}

int usb_diag_send_prebuilt_frame(const void *frame, size_t frame_len)
{
    if ((frame == NULL) && (frame_len != 0U))
    {
        return -1;
    }
    if (frame_len == 0U)
    {
        return 0;
    }
    if (frame_len < USB_DIAG_V1_HEADER_LEN)
    {
        return -2;
    }
    if (u560_usb_transport_ready() == 0)
    {
        return -3;
    }
    if (usb_diag_send_buffer((const uint8_t *)frame, frame_len) != 0)
    {
        return -4;
    }

    return 0;
}

static void usb_diag_send_text(const char *text)
{
    if (text == (const char *)0)
    {
        return;
    }

    (void)usb_diag_send_buffer((const uint8_t *)text, strlen(text));
}

static void usb_diag_cli_write(void *ctx, const char *data, unsigned long len)
{
    char text[USB_DIAG_TEXT_BUF_SIZE];

    (void)ctx;
    while ((data != NULL) && (len != 0U))
    {
        size_t chunk = (len < (unsigned long)(sizeof(text) - 1U))
            ? (size_t)len : (sizeof(text) - 1U);

        memcpy(text, data, chunk);
        text[chunk] = '\0';
        usb_diag_send_text(text);
        data += chunk;
        len -= (unsigned long)chunk;
    }
}

static void usb_diag_send_textf(const char *fmt, ...)
{
    char buf[USB_DIAG_TEXT_BUF_SIZE];
    va_list ap;
    int n;

    if (fmt == (const char *)0)
    {
        return;
    }

    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    if (n <= 0)
    {
        return;
    }
    if ((size_t)n >= sizeof(buf))
    {
        n = (int)(sizeof(buf) - 1U);
    }

    (void)usb_diag_send_buffer((const uint8_t *)buf, (size_t)n);
}

static void usb_diag_send_prompt(void)
{
    usb_diag_send_text(USB_DIAG_PROMPT);
}

/* Framed sibling of usb_diag_cli_write: schema=3 EVENT frames the host
 * routes into the cli window instead of the raw AP Diag text stream. */
static void usb_diag_cli_write_framed(void *ctx, const char *data, unsigned long len)
{
    (void)ctx;
    while ((data != (const char *)0) && (len != 0U))
    {
        size_t chunk = (len < (unsigned long)USB_DIAG_TEXT_BUF_SIZE)
            ? (size_t)len : (size_t)USB_DIAG_TEXT_BUF_SIZE;

        (void)usb_diag_send_frame(USB_DIAG_V1_TYPE_EVENT,
                                  USB_DIAG_V1_OBJ_TEXT,
                                  USB_DIAG_SCHEMA_CLI_TEXT_V1,
                                  0U,
                                  data,
                                  chunk);
        data += chunk;
        len -= (unsigned long)chunk;
    }
}

/* Pressing Enter ends the line with this framed "cli> " so the window
 * prompt comes from the firmware, not a host-side guess. */
static void usb_diag_send_prompt_framed(void)
{
    static const char prompt[] = USB_DIAG_PROMPT;

    (void)usb_diag_send_frame(USB_DIAG_V1_TYPE_EVENT,
                              USB_DIAG_V1_OBJ_TEXT,
                              USB_DIAG_SCHEMA_CLI_TEXT_V1,
                              0U,
                              prompt,
                              sizeof(prompt) - 1U);
}

/* Called from bsp_uart_write in any task context while cli_useusb=1: push
 * into a small ring and wake the diag task, which drains it framed. */
static void usb_diag_cli_mirror_uart_write(const char *buf, int len)
{
    int i;

    if ((s_cli_useusb == 0U) || (buf == (const char *)0) || (len <= 0))
    {
        return;
    }

    taskENTER_CRITICAL();
    for (i = 0; i < len; i++)
    {
        uint32_t next = (s_cli_mirror_head + 1U) % USB_DIAG_CLI_MIRROR_RING_SIZE;

        if (next == s_cli_mirror_tail)
        {
            s_cli_mirror_dropped++;
            break;
        }
        s_cli_mirror_ring[s_cli_mirror_head] = (uint8_t)buf[i];
        s_cli_mirror_head = next;
    }
    taskEXIT_CRITICAL();

    usb_diag_wake_task();
}

/* Diag-task-only: emit buffered uart-mirror bytes as schema=3 frames.
 * Returns 1 when at least one frame went out. */
static uint32_t usb_diag_cli_mirror_drain(void)
{
    uint8_t chunk[256];
    uint32_t sent = 0U;

    if (s_cli_useusb == 0U)
    {
        return 0U;
    }

    if (u560_usb_transport_ready() == 0)
    {
        taskENTER_CRITICAL();
        s_cli_mirror_tail = s_cli_mirror_head;
        taskEXIT_CRITICAL();
        return 0U;
    }

    for (;;)
    {
        uint32_t n = 0U;

        taskENTER_CRITICAL();
        while ((n < (uint32_t)sizeof(chunk)) && (s_cli_mirror_tail != s_cli_mirror_head))
        {
            chunk[n] = s_cli_mirror_ring[s_cli_mirror_tail];
            s_cli_mirror_tail = (s_cli_mirror_tail + 1U) % USB_DIAG_CLI_MIRROR_RING_SIZE;
            n++;
        }
        taskEXIT_CRITICAL();

        if (n == 0U)
        {
            break;
        }

        if (usb_diag_send_frame(USB_DIAG_V1_TYPE_EVENT,
                                USB_DIAG_V1_OBJ_TEXT,
                                USB_DIAG_SCHEMA_CLI_TEXT_V1,
                                0U,
                                chunk,
                                (size_t)n) != 0)
        {
            /* Already-popped chunk is lost on send failure; count it. */
            s_cli_mirror_dropped++;
            break;
        }
        sent = 1U;
    }

    return sent;
}

/* Called from the uart_at task (report path): push an AT response destined
 * for the diag port into the ring and wake the diag task, which owns the
 * diag TX state machine.  Waits briefly when full so long responses flow
 * through a smaller ring; drops (counted) only after the wait expires. */
int usb_diag_at_response_write(uint32_t session, const uint8_t *data, size_t len)
{
    uint32_t wait_ticks = (uint32_t)USB_DIAG_AT_RSP_WAIT_TICKS;

    if ((data == (const uint8_t *)0) || (len == 0U))
    {
        return 0;
    }

    while (len != 0U)
    {
        uint32_t copied = 0U;

        uint32_t current;
        taskENTER_CRITICAL();
        if (!u560_usb_session(&current) || current != session)
        {
            taskEXIT_CRITICAL();
            return -1;
        }
        while (len != 0U)
        {
            uint32_t next = (s_diag_at_rsp_head + 1U) % USB_DIAG_AT_RSP_RING_SIZE;

            if (next == s_diag_at_rsp_tail)
            {
                break;
            }
            s_diag_at_rsp_ring[s_diag_at_rsp_head] = *data;
            s_diag_at_rsp_head = next;
            data++;
            len--;
            copied++;
        }
        taskEXIT_CRITICAL();

        if (len == 0U)
        {
            break;
        }

        if (copied == 0U)
        {
            if (wait_ticks == 0U)
            {
                taskENTER_CRITICAL();
                s_diag_at_rsp_dropped += (uint32_t)len;
                taskEXIT_CRITICAL();
                usb_diag_wake_task();
                return -1;
            }
            vTaskDelay(1U);
            wait_ticks--;
        }
    }

    usb_diag_wake_task();
    return 0;
}

/* Diag task side of the AT response ring: pop and send as raw diag text. */
static uint32_t usb_diag_at_rsp_drain(void)
{
    uint8_t chunk[256];
    uint32_t sent = 0U;

    if (u560_usb_transport_ready() == 0)
    {
        /* Port gone: responses can never be delivered, drop them. */
        taskENTER_CRITICAL();
        s_diag_at_rsp_tail = s_diag_at_rsp_head;
        taskEXIT_CRITICAL();
        return 0U;
    }

    for (;;)
    {
        uint32_t n = 0U;

        taskENTER_CRITICAL();
        while ((n < (uint32_t)sizeof(chunk)) &&
               (s_diag_at_rsp_tail != s_diag_at_rsp_head))
        {
            chunk[n] = s_diag_at_rsp_ring[s_diag_at_rsp_tail];
            s_diag_at_rsp_tail = (s_diag_at_rsp_tail + 1U) % USB_DIAG_AT_RSP_RING_SIZE;
            n++;
        }
        taskEXIT_CRITICAL();

        if (n == 0U)
        {
            break;
        }

        if (usb_diag_send_buffer(chunk, (size_t)n) != 0)
        {
            /* Already-popped chunk is lost on send failure; count it. */
            s_diag_at_rsp_dropped++;
            break;
        }
        sent = 1U;
    }

    return sent;
}

/* Notice for rx-side drops, emitted from the diag task. Raw text always so the
 * AP Diag view sees it, framed copy too while cli_useusb=1. Counters are
 * advisory: an rx increment racing the snapshot can slip to the next notice. */
static void usb_diag_emit_rx_notice(const char *msg)
{
    usb_diag_send_text(msg);
    if (s_cli_useusb != 0U)
    {
        usb_diag_cli_write_framed(NULL, msg, (unsigned long)strlen(msg));
        /* Keep the host CLI queue moving after an asynchronous rx-side
         * notice.  Notices are emitted outside cli_app_process_line(), so
         * the normal command-path prompt is not generated automatically. */
        usb_diag_send_prompt_framed();
    }
    else
    {
        usb_diag_send_prompt();
    }
}

static const char *usb_diag_skip_ws(const char *s)
{
    if (s == (const char *)0)
    {
        return s;
    }

    while ((*s != '\0') && isspace((unsigned char)*s))
    {
        s++;
    }

    return s;
}

static void usb_diag_rstrip(char *s)
{
    size_t len;

    if (s == (char *)0)
    {
        return;
    }

    len = strlen(s);
    while ((len > 0U) && isspace((unsigned char)s[len - 1U]))
    {
        s[--len] = '\0';
    }
}

static int usb_diag_streq_ci(const char *a, const char *b)
{
    if ((a == (const char *)0) || (b == (const char *)0))
    {
        return 0;
    }

    while ((*a != '\0') && (*b != '\0'))
    {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
        {
            return 0;
        }
        a++;
        b++;
    }

    return (*a == '\0') && (*b == '\0');
}

static int usb_diag_starts_with_ci(const char *s, const char *prefix)
{
    if ((s == (const char *)0) || (prefix == (const char *)0))
    {
        return 0;
    }

    while (*prefix != '\0')
    {
        if (*s == '\0')
        {
            return 0;
        }
        if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix))
        {
            return 0;
        }
        s++;
        prefix++;
    }

    return 1;
}

static void usb_diag_send_help(void)
{
    usb_diag_send_text(
        "help:\r\n"
        "  help                show this message\r\n"
        "  status              show usb/diag status\r\n"
        "  diag aplog ...      show AP log status and drops\r\n"
        "  diag logsrc status  show source log filters\r\n"
        "  diag cplog          show CP->AP USB relay status\r\n"
        "  diag hello-bin      send a binary diag v1 hello frame\r\n"
        "  diag crashdump      request a crash dump replay\r\n"
        "  diag crashstatus    show crash dump state\r\n"
#if ENABLE_U560_CLI
        "  diag sdio_prof ...  start, stop, show, or export SDIO profile\r\n"
        "  cli <cmd>           run a FreeRTOS CLI command over this channel\r\n"
        "  cli_useusb [0|1]    frame CLI/uart output into the PC cli window\r\n"
#endif
        "  at <cmd>            send AT command to modem\r\n"
        "  AT+...              plain AT command is accepted too\r\n");
}

static void usb_diag_send_status(void)
{
    u560_crashdump_status_t crash_status;
    uint32_t display_region = 0U;

    u560_crashdump_get_status(&crash_status);
    if (crash_status.region_count != 0U)
    {
        display_region = crash_status.region_index + 1U;
        if (display_region > crash_status.region_count)
        {
            display_region = crash_status.region_count;
        }
    }
    usb_diag_send_textf(
        "status:\r\n"
        "  usb_profile=%d\r\n"
        "  usb_init=%u\r\n"
        "  diag_rx=%lu queue=%lu tx_busy=%lu\r\n"
        "  cps_msg=%s\r\n"
        "  rndis_ready=%d usb_ready=%d host_connected=%d\r\n"
        "  crashdump: seen=%lu kind=%lu requested=%lu active=%lu dump_id=%lu region=%lu/%lu offset=%lu total=%lu/%lu\r\n",
        u560_usb_profile(),
        (unsigned int)UsbHandleInfo.xUsbInitState,
        (unsigned long)ComDiagHandleInfo.rxSize,
        (unsigned long)usb_diag_queue_count(),
        (unsigned long)s_diag_tx_busy,
        (ap_diag_pool_cps_msg_enabled() != 0U) ? "on" : "off",
        u560_usb_rndis_netif_is_ready(),
        u560_usb_rndis_netif_is_usb_ready(),
        u560_usb_rndis_netif_is_host_connected(),
        (unsigned long)crash_status.crash_seen,
        (unsigned long)crash_status.crash_kind,
        (unsigned long)crash_status.dump_requested,
        (unsigned long)crash_status.dump_active,
        (unsigned long)crash_status.dump_id,
        (unsigned long)display_region,
        (unsigned long)crash_status.region_count,
        (unsigned long)crash_status.region_offset,
        (unsigned long)crash_status.sent_bytes,
        (unsigned long)crash_status.total_bytes);
    usb_diag_send_textf("  cli_useusb=%lu mirror_drop=%lu\r\n",
                        (unsigned long)s_cli_useusb,
                        (unsigned long)s_cli_mirror_dropped);
}

static void usb_diag_send_aplog_status(void)
{
    ap_diag_pagebuf_t *pagebuf;
    ap_diag_log_backend_stats_t stats;
    usb_diag_tx_stats_t tx_stats;
    uint32_t upper_gap;
    uint32_t queued_gap;
    uint32_t upper_entry_gap;
    uint32_t queued_entry_gap;
    uint32_t current_used = 0U;
    uint32_t free_space = 0U;
    uint32_t consumer_mask = 0U;

    ap_diag_log_backend_init();
    memset(&stats, 0, sizeof(stats));
    memset(&tx_stats, 0, sizeof(tx_stats));
    ap_diag_log_backend_get_stats(&stats);
    usb_diag_get_tx_stats(&tx_stats);
    upper_gap = (stats.upper_text_bytes >= stats.usb_text_bytes)
                    ? (stats.upper_text_bytes - stats.usb_text_bytes)
                    : 0U;
    queued_gap = (stats.queued_text_bytes >= stats.usb_text_bytes)
                     ? (stats.queued_text_bytes - stats.usb_text_bytes)
                     : 0U;
    upper_entry_gap = (stats.upper_entries >= stats.usb_entries)
                          ? (stats.upper_entries - stats.usb_entries)
                          : 0U;
    queued_entry_gap = (stats.queued_entries >= stats.usb_entries)
                           ? (stats.queued_entries - stats.usb_entries)
                           : 0U;
    pagebuf = ap_diag_pool_ap_log();
    if (pagebuf != NULL)
    {
        taskENTER_CRITICAL();
        current_used = ap_diag_pagebuf_current_used(pagebuf);
        free_space = ap_diag_pagebuf_free_space(pagebuf);
        consumer_mask = ap_diag_pagebuf_get_consumer_mask(pagebuf);
        taskEXIT_CRITICAL();
    }

    usb_diag_send_textf(
        "aplog:\r\n"
        "  usb_cmd=%lu usb_runtime=%lu usb_paused=%lu mask=0x%lx queued=%lu peak=%lu used=%lu free=%lu\r\n"
        "  attach: pending=%lu prepared=%lu nonce=0x%08lx session=%lu timed_out=%lu timeout_count=%lu last_timeout_ms=%lu legacy_deadline=%lu legacy_count=%lu last_legacy_ms=%lu\r\n"
        "  entries: upper=%lu queued=%lu usb=%lu drop=%lu gap_upper_usb=%lu gap_queued_usb=%lu\r\n"
        "  text_bytes: upper=%lu queued=%lu usb=%lu gap_upper_usb=%lu gap_queued_usb=%lu\r\n"
        "  usb_bytes: payload=%lu frame=%lu frames=%lu\r\n"
        "  tx_fail: count=%lu last_ms=%lu last_rc=%ld\r\n"
        "  usb_tx: submit=%lu done=%lu short=%lu fail=%lu abort=%lu bytes=%lu max_len=%lu max_ms=%lu max_gap_ms=%lu history=%lu\r\n"
        "  drops: bytes=%lu enqueue_failures=%lu reentry=%lu isr=%lu last_ms=%lu last_entry=%lu history=%lu\r\n",
        (unsigned long)ap_diag_log_backend_usb_cmd_enabled(),
        (unsigned long)ap_diag_log_backend_usb_runtime_enabled(),
        (unsigned long)ap_diag_log_backend_usb_drain_paused(),
        (unsigned long)consumer_mask,
        (unsigned long)stats.queued_pages,
        (unsigned long)stats.queued_pages_peak,
        (unsigned long)current_used,
        (unsigned long)free_space,
        (unsigned long)s_diag_aplog_attach_ack_pending,
        (unsigned long)s_diag_aplog_attach_prepared,
        (unsigned long)s_diag_aplog_attach_nonce,
        (unsigned long)s_diag_aplog_attach_session,
        (unsigned long)s_diag_aplog_attach_timed_out,
        (unsigned long)s_diag_aplog_attach_timeout_count,
        (unsigned long)s_diag_aplog_attach_last_timeout_ms,
        (unsigned long)s_diag_aplog_attach_legacy_deadline_ms,
        (unsigned long)s_diag_aplog_attach_legacy_count,
        (unsigned long)s_diag_aplog_attach_last_legacy_ms,
        (unsigned long)stats.upper_entries,
        (unsigned long)stats.queued_entries,
        (unsigned long)stats.usb_entries,
        (unsigned long)stats.drop_entries,
        (unsigned long)upper_entry_gap,
        (unsigned long)queued_entry_gap,
        (unsigned long)stats.upper_text_bytes,
        (unsigned long)stats.queued_text_bytes,
        (unsigned long)stats.usb_text_bytes,
        (unsigned long)upper_gap,
        (unsigned long)queued_gap,
        (unsigned long)stats.usb_payload_bytes,
        (unsigned long)stats.usb_frame_bytes,
        (unsigned long)stats.usb_frames,
        (unsigned long)stats.usb_send_failures,
        (unsigned long)stats.last_usb_send_fail_ms,
        (long)stats.last_usb_send_fail_rc,
        (unsigned long)tx_stats.submit_count,
        (unsigned long)tx_stats.complete_count,
        (unsigned long)tx_stats.short_completions,
        (unsigned long)tx_stats.submit_failures,
        (unsigned long)tx_stats.transport_aborts,
        (unsigned long)tx_stats.submitted_bytes,
        (unsigned long)tx_stats.max_transfer_bytes,
        (unsigned long)tx_stats.max_completion_ms,
        (unsigned long)tx_stats.max_completion_interval_ms,
        (unsigned long)tx_stats.history_count,
        (unsigned long)stats.drop_text_bytes,
        (unsigned long)stats.enqueue_failures,
        (unsigned long)stats.reentry_drops,
        (unsigned long)stats.isr_drops,
        (unsigned long)stats.last_drop_ms,
        (unsigned long)stats.last_drop_entry,
        (unsigned long)ap_diag_log_backend_drop_history_count());
}

static uint32_t usb_diag_snapshot_tx_history(void)
{
    uint32_t count;
    uint32_t i;

    count = usb_diag_tx_history_count();
    for (i = 0U; i < count; i++)
    {
        if (usb_diag_get_tx_history_record(i, &s_diag_aplog_report_tx_history[i]) != 0)
        {
            count = i;
            break;
        }
    }
    return count;
}

static void usb_diag_send_aplog_tx_history(const usb_diag_tx_history_record_t *records,
                                           uint32_t count)
{
    uint32_t i;

    usb_diag_send_textf("aplog usb_tx history: newest first count=%lu\r\n", (unsigned long)count);
    for (i = 0U; i < count; i++)
    {
        const usb_diag_tx_history_record_t *record = &records[i];

        usb_diag_send_textf(
            "  [%lu] id=%lu submit_ms=%lu complete_ms=%lu len=%lu result=%ld latency_ms=%lu\r\n",
            (unsigned long)i,
            (unsigned long)record->sequence,
            (unsigned long)record->submit_ms,
            (unsigned long)record->complete_ms,
            (unsigned long)record->length,
            (long)record->result,
            (unsigned long)(record->complete_ms - record->submit_ms));
    }
}

static const char *usb_diag_aplog_drop_reason(uint32_t reason)
{
    switch (reason)
    {
        case AP_DIAG_LOG_DROP_REASON_ISR:
            return "isr";
        case AP_DIAG_LOG_DROP_REASON_NO_PAGE:
            return "no_page";
        case AP_DIAG_LOG_DROP_REASON_REENTRY:
            return "reentry";
        case AP_DIAG_LOG_DROP_REASON_ENQUEUE:
            return "enqueue";
        case AP_DIAG_LOG_DROP_REASON_PAGEBUF:
            return "pagebuf";
        default:
            return "unknown";
    }
}

static void usb_diag_send_aplog_drops(void)
{
    uint32_t count;
    uint32_t i;

    count = ap_diag_log_backend_drop_history_count();
    usb_diag_send_textf("aplog drops: newest first count=%lu\r\n", (unsigned long)count);
    for (i = 0U; i < count; i++)
    {
        static const char digits[] = "0123456789ABCDEF";
        ap_diag_log_drop_record_t record;
        char hex[AP_DIAG_LOG_DROP_HISTORY_PREFIX_LEN * 2U + 1U];
        uint32_t j;

        if (ap_diag_log_backend_get_drop_history_record(i, &record) != 0)
        {
            continue;
        }

        for (j = 0U; j < record.prefix_len; j++)
        {
            hex[j * 2U] = digits[(record.prefix[j] >> 4) & 0x0FU];
            hex[j * 2U + 1U] = digits[record.prefix[j] & 0x0FU];
        }
        hex[record.prefix_len * 2U] = '\0';
        usb_diag_send_textf(
            "  [%lu] id=%lu ms=%lu entry=%lu reason=%s entries=%lu len=%lu prefix=%s\r\n",
            (unsigned long)i,
            (unsigned long)record.sequence,
            (unsigned long)record.timestamp_ms,
            (unsigned long)record.entry,
            usb_diag_aplog_drop_reason(record.reason),
            (unsigned long)record.dropped_entries,
            (unsigned long)record.text_len,
            hex);
    }
}

static const char *usb_diag_onoff(uint32_t enabled)
{
    return (enabled != 0U) ? "on" : "off";
}

static void usb_diag_send_logsrc_status(void)
{
    usb_diag_send_textf(
        "logsrc:\r\n"
        "  sdio=%s cmd52=%s cmd53=%s ext=%s sg=%s error=%s\r\n"
        "  usb=%s netbuf=%s\r\n"
        "  gnss=%s\r\n",
        usb_diag_onoff(ap_diag_log_src_filter_sdio_enabled()),
        usb_diag_onoff(ap_diag_log_src_filter_item_enabled(AP_DIAG_LOG_SRC_MODULE_SDIO,
                                                           AP_DIAG_LOG_SRC_ITEM_SDIO_CMD52)),
        usb_diag_onoff(ap_diag_log_src_filter_item_enabled(AP_DIAG_LOG_SRC_MODULE_SDIO,
                                                           AP_DIAG_LOG_SRC_ITEM_SDIO_CMD53)),
        usb_diag_onoff(ap_diag_log_src_filter_item_enabled(AP_DIAG_LOG_SRC_MODULE_SDIO,
                                                           AP_DIAG_LOG_SRC_ITEM_SDIO_EXT)),
        usb_diag_onoff(ap_diag_log_src_filter_item_enabled(AP_DIAG_LOG_SRC_MODULE_SDIO,
                                                           AP_DIAG_LOG_SRC_ITEM_SDIO_SG)),
        usb_diag_onoff(ap_diag_log_src_filter_item_enabled(AP_DIAG_LOG_SRC_MODULE_SDIO,
                                                           AP_DIAG_LOG_SRC_ITEM_SDIO_ERROR)),
        usb_diag_onoff(ap_diag_log_src_filter_usb_enabled()),
        usb_diag_onoff(ap_diag_log_src_filter_usb_netbuf_enabled()),
        usb_diag_onoff(ap_diag_log_src_filter_gnss_enabled()));
}

static void usb_diag_handle_logsrc_command(const char *cmd)
{
    cmd = usb_diag_skip_ws(cmd);
    if ((*cmd == '\0') || usb_diag_streq_ci(cmd, "status"))
    {
        usb_diag_send_logsrc_status();
        return;
    }

    usb_diag_send_text(
        "usage: diag logsrc status\r\n"
        "note: source filter set uses binary CMD object=CONTROL schema=2\r\n");
}

static int usb_diag_handle_logsrc_filter_cmd(const uint8_t *payload, size_t payload_len)
{
    ap_diag_log_src_filter_cmd_v1_t cmd;

    if ((payload == NULL) || (payload_len != sizeof(cmd)))
    {
        return -1;
    }

    memcpy(&cmd, payload, sizeof(cmd));
    return ap_diag_log_src_filter_handle_cmd_v1(&cmd);
}

static int usb_diag_handle_aplog_attach_cmd(const uint8_t *payload,
                                            size_t payload_len)
{
    usb_diag_aplog_attach_cmd_v1_t cmd;

    if ((payload == NULL) || (payload_len != sizeof(cmd)))
    {
        return -1;
    }

    memcpy(&cmd, payload, sizeof(cmd));

    if (cmd.nonce == 0U)
    {
        return -2;
    }

    if (cmd.command == USB_DIAG_APLOG_ATTACH_CMD_PREPARE)
    {
        uint32_t now_ms = usb_diag_now_ms();
        uint32_t deadline_ms = now_ms + USB_DIAG_APLOG_ATTACH_TIMEOUT_MS;

        /* Zero means no active attach. At timer wrap, use the next ms so
         * a real PREPARE is not mistaken for an inactive session. */
        if (deadline_ms == 0U)
        {
            deadline_ms = 1U;
        }

        if (s_diag_aplog_attach_nonce != cmd.nonce)
        {
            s_diag_aplog_attach_nonce = cmd.nonce;
            s_diag_aplog_attach_prepared = 0U;
            s_diag_aplog_attach_session = 0U;
        }
        /* Treat every PREPARE as a live retry, including the same nonce. */
        s_diag_aplog_attach_deadline_ms = deadline_ms;
        s_diag_aplog_attach_timed_out = 0U;
        s_diag_aplog_host_state = APLOG_HOST_CLOSED;
        s_diag_aplog_attach_prepare_ms = now_ms;
        s_diag_aplog_attach_legacy_deadline_ms = 0U;

        /* RX runs independently of the APLog drain task. Stop scheduling
         * new page DMA immediately; the current transfer, if any, completes
         * before usb_diag_send_aplog_attach_ack() writes the new boundary. */
        ap_diag_log_backend_set_usb_drain_paused(1U);
        s_diag_aplog_attach_ack_pending = 1U;
        return 0;
    }

    if (cmd.command == USB_DIAG_APLOG_ATTACH_CMD_COMMIT)
    {
        if ((s_diag_aplog_attach_timed_out != 0U) &&
            (s_diag_aplog_attach_nonce == cmd.nonce))
        {
            ap_diag_log_backend_set_usb_drain_paused(0U);
            s_diag_aplog_host_state = APLOG_HOST_ATTACHED;
            s_diag_aplog_attach_timed_out = 0U;
            s_diag_aplog_attach_legacy_deadline_ms = 0U;
            usb_diag_kick();
            return 0;
        }

        if ((s_diag_aplog_attach_prepared == 0U) ||
            (s_diag_aplog_attach_nonce != cmd.nonce))
        {
            return -3;
        }

        ap_diag_log_backend_set_usb_drain_paused(0U);
        s_diag_aplog_host_state = APLOG_HOST_ATTACHED;
        s_diag_aplog_attach_ack_pending = 0U;
        s_diag_aplog_attach_prepared = 0U;
        s_diag_aplog_attach_session = 0U;
        s_diag_aplog_attach_deadline_ms = 0U;
        s_diag_aplog_attach_timed_out = 0U;
        s_diag_aplog_attach_legacy_deadline_ms = 0U;
        usb_diag_kick();
        return 0;
    }

    return -4;
}

static int usb_diag_handle_aplog_fetch_cmd(const uint8_t *payload, size_t payload_len)
{
    usb_diag_aplog_fetch_cmd_v1_t cmd;

    if ((payload == NULL) || (payload_len != sizeof(cmd)))
    {
        return -1;
    }

    memcpy(&cmd, payload, sizeof(cmd));
    if (cmd.command != USB_DIAG_APLOG_FETCH_CMD_START)
    {
        return -2;
    }

    if (cmd.request_id == 0U)
    {
        return -3;
    }

    /* Stop accepting new APLog entries in the RX callback itself. The task
     * performs page sealing and starts the ordered replay on its next wake. */
    ap_diag_log_backend_set_fetch_active(1U);
    s_diag_aplog_fetch_request_id = cmd.request_id;
    s_diag_aplog_fetch_request_pending = 1U;
    return 0;
}

static int usb_diag_send_aplog_attach_ack(void)
{
    int rc;

    if (s_diag_aplog_attach_prepared == 0U)
    {
        s_diag_session_id++;
        if (s_diag_session_id == 0U)
        {
            s_diag_session_id = 1U;
        }
        s_diag_tx_seq = 0U;
        s_diag_aplog_attach_session = s_diag_session_id;
        s_diag_aplog_attach_prepared = 1U;
    }

    {
        usb_diag_aplog_attach_rsp_v1_t response;

        response.command = USB_DIAG_APLOG_ATTACH_CMD_ACK;
        response.nonce = s_diag_aplog_attach_nonce;
        response.session_id = s_diag_aplog_attach_session;
        response.flags = (ap_diag_log_backend_usb_cmd_enabled() != 0U) ? 1U : 0U;
        rc = usb_diag_send_frame(USB_DIAG_V1_TYPE_ACK,
                                 USB_DIAG_V1_OBJ_CONTROL,
                                 USB_DIAG_CTRL_APLOG_ATTACH_SCHEMA_V1,
                                 USB_DIAG_V1_FLAG_RESPONSE,
                                 &response,
                                 sizeof(response));
    }
    if (rc == 0)
    {
        s_diag_aplog_attach_ack_pending = 0U;
        return 1;
    }

    return 0;
}

static const char *usb_diag_ap_useusb_name(int ap_useusb)
{
    switch (ap_useusb)
    {
        case 0:
            return "off";
        case 1:
            return "ap_ready";
        case 2:
            return "log_open";
        default:
            return "?";
    }
}

static void usb_diag_send_cplog_status(void)
{
    u560_cplog_trace_relay_diag_t relay_diag;

    if (u560_cplog_trace_relay_get_diag(&relay_diag) != 0)
    {
        usb_diag_send_text("cplog: unavailable\r\n");
        return;
    }

    usb_diag_send_textf(
        "cplog:\r\n"
        "  relay: started=%lu usb_en=%lu owner=%lu cp2ap_notify=%lu dump_notify=%lu ap_start=%ld ap_useusb=%ld(%s) usb_init=%lu vcp=%lu irq=%lu wake=%lu tx=%lu fail=%lu last_tx=%ld drop=%lu\r\n"
        "  dump: active=%lu irq=%lu wake=%lu run=%lu skip=%lu last_seq=%lu req=%lu force=%lu notify=%lu seq=%lu flags=0x%08lx\r\n"
        "  share: ps_req=%lu phy_req=%lu usb_done=%lu\r\n",
        (unsigned long)relay_diag.started,
        (unsigned long)relay_diag.usb_enabled,
        (unsigned long)relay_diag.usb_owner,
        (unsigned long)relay_diag.cp2ap_trace_notify_cnt,
        (unsigned long)relay_diag.cp2ap_dump_notify_cnt,
        (long)relay_diag.ap_start,
        (long)relay_diag.ap_useusb,
        usb_diag_ap_useusb_name(relay_diag.ap_useusb),
        (unsigned long)relay_diag.usb_init_state,
        (unsigned long)relay_diag.vcp_state,
        (unsigned long)relay_diag.irq_count,
        (unsigned long)relay_diag.wake_count,
        (unsigned long)relay_diag.tx_count,
        (unsigned long)relay_diag.tx_fail_count,
        (long)relay_diag.last_tx_ret,
        (unsigned long)relay_diag.drop_count,
        (unsigned long)relay_diag.dump_active,
        (unsigned long)relay_diag.dump_irq_count,
        (unsigned long)relay_diag.dump_wake_count,
        (unsigned long)relay_diag.dump_run_count,
        (unsigned long)relay_diag.dump_skip_count,
        (unsigned long)relay_diag.dump_last_seq,
        (unsigned long)relay_diag.dump_request_count,
        (unsigned long)relay_diag.dump_force_pending,
        (unsigned long)relay_diag.dump_notify_valid,
        (unsigned long)relay_diag.dump_notify_seq,
        (unsigned long)relay_diag.dump_notify_flags,
        (unsigned long)relay_diag.ps_req_count,
        (unsigned long)relay_diag.phy_req_count,
        (unsigned long)relay_diag.usb_done_count);
    usb_diag_send_textf(
        "  cp-loss: ps lost=%lu snderr=%lu irq=%lu | phy lost=%lu snderr=%lu irq=%lu\r\n"
        "  cp-pages: ps free=%lu q=%lu(max %lu minfree %lu) phy free=%lu q=%lu(max %lu minfree %lu) pend_max=%luB\r\n"
        "  pump: bytes=%lu tx_max=%lums slow=%lu starve=%lu pumped_max=%lu fail: closed=%lu busy=%lu eperr=%lu timeout=%lu owner=%lu\r\n"
        "  win: %lums pages=%lu bytes=%lu irq=%lu wake=%lu cp_req=%lu cp_lost=%lu\r\n",
        (unsigned long)relay_diag.cp_ps_lost_count,
        (unsigned long)relay_diag.cp_ps_snderr_count,
        (unsigned long)relay_diag.cp_ps_irq_count,
        (unsigned long)relay_diag.cp_phy_lost_count,
        (unsigned long)relay_diag.cp_phy_snderr_count,
        (unsigned long)relay_diag.cp_phy_irq_count,
        (unsigned long)relay_diag.ps_free_pages,
        (unsigned long)relay_diag.ps_qdepth,
        (unsigned long)relay_diag.ps_qdepth_max,
        (unsigned long)relay_diag.ps_freepages_min,
        (unsigned long)relay_diag.phy_free_pages,
        (unsigned long)relay_diag.phy_qdepth,
        (unsigned long)relay_diag.phy_qdepth_max,
        (unsigned long)relay_diag.phy_freepages_min,
        (unsigned long)relay_diag.pending_bytes_max,
        (unsigned long)relay_diag.tx_bytes,
        (unsigned long)relay_diag.tx_max_ms,
        (unsigned long)relay_diag.tx_slow_cnt,
        (unsigned long)relay_diag.starve_wake_cnt,
        (unsigned long)relay_diag.pumped_per_wake_max,
        (unsigned long)relay_diag.tx_ret_closed_cnt,
        (unsigned long)relay_diag.tx_ret_busy_cnt,
        (unsigned long)relay_diag.tx_ret_eperr_cnt,
        (unsigned long)relay_diag.tx_ret_timeout_cnt,
        (unsigned long)relay_diag.tx_ret_owner_cnt,
        (unsigned long)relay_diag.win_ms,
        (unsigned long)relay_diag.win_tx_pages,
        (unsigned long)relay_diag.win_tx_bytes,
        (unsigned long)relay_diag.win_irq,
        (unsigned long)relay_diag.win_wake,
        (unsigned long)relay_diag.win_cp_requests,
        (unsigned long)relay_diag.win_cp_lost);
}

/* diag 口 AT 命令统一入 uart_at 管道：获得与 USB AT 口一致的解析、本地
 * 命令分发与 CP 转发；响应由 uart_at 任务经 ring 送回 diag 口（异步，
 * 不再跟发 cli> prompt，AT 响应以 OK/ERROR 终行自然结束）。
 * uart_at 未启用时 diag 口不支持 AT，直接回错误。 */
static void usb_diag_handle_at_line(const char *cmd)
{
#if ENABLE_U560_UART_AT
    if (usb_diag_in_poll_mode() || uart_at_on_diag_line(cmd, strlen(cmd), 0U) != 0)
    {
        usb_diag_send_text("\r\nERROR\r\n");
    }
#else
    (void)cmd;
    usb_diag_send_text("ERR AT disabled\r\n");
#endif
}

static void usb_diag_process_frame(const usb_diag_v1_frame_header_t *header,
                                   const uint8_t *payload)
{
    char cmd[USB_DIAG_CMD_MAX];
    size_t len;

    if (header == NULL)
    {
        return;
    }

    if (header->type == USB_DIAG_V1_TYPE_HELLO)
    {
        s_diag_hello_pending = 1U;
        return;
    }

    if ((header->type == USB_DIAG_V1_TYPE_CMD) &&
        (header->object == USB_DIAG_TEST_OBJECT) &&
        (header->schema == USB_DIAG_TEST_SCHEMA_V1))
    {
        int rc = usb_diag_test_handle_cmd(payload, (size_t)header->payload_len);
        uint16_t event_flags = (rc == 0) ? USB_DIAG_V1_FLAG_NONE : USB_DIAG_V1_FLAG_ERROR;
        if (usb_diag_test_emit_event(usb_diag_test_last_event_cmd(),
                                     usb_diag_test_last_request_id(),
                                     event_flags,
                                     USB_DIAG_V1_FLAG_RESPONSE | event_flags,
                                     usb_diag_test_last_event_text()) != 0)
        {
            s_diag_nack_pending = 1U;
        }
        return;
    }

    if ((header->type == USB_DIAG_V1_TYPE_CMD) &&
        (header->object == USB_DIAG_V1_OBJ_CONTROL) &&
        (header->schema == USB_DIAG_CTRL_LOG_SRC_FILTER_SCHEMA_V1))
    {
        if (usb_diag_handle_logsrc_filter_cmd(payload, (size_t)header->payload_len) != 0)
        {
            s_diag_nack_pending = 1U;
        }
        return;
    }

    if ((header->type == USB_DIAG_V1_TYPE_CMD) &&
        (header->object == USB_DIAG_V1_OBJ_CONTROL) &&
        (header->schema == USB_DIAG_CTRL_APLOG_FETCH_SCHEMA_V1))
    {
        if (usb_diag_handle_aplog_fetch_cmd(payload,
                                            (size_t)header->payload_len) != 0)
        {
            s_diag_nack_pending = 1U;
        }
        return;
    }

    if ((header->type == USB_DIAG_V1_TYPE_CMD) &&
        (header->object == USB_DIAG_V1_OBJ_CONTROL) &&
        (header->schema == USB_DIAG_CTRL_APLOG_ATTACH_SCHEMA_V1))
    {
        if (usb_diag_handle_aplog_attach_cmd(payload,
                                             (size_t)header->payload_len) != 0)
        {
            s_diag_nack_pending = 1U;
        }
        return;
    }

    if ((header->type == USB_DIAG_V1_TYPE_CMD) &&
        (header->object == USB_DIAG_V1_OBJ_TEXT))
    {
        len = (size_t)header->payload_len;
        if (len >= sizeof(cmd))
        {
            len = sizeof(cmd) - 1U;
        }
        if ((payload != NULL) && (len != 0U))
        {
            memcpy(cmd, payload, len);
        }
        cmd[len] = '\0';
        (void)usb_diag_push_line(cmd, len);
        return;
    }

    if ((header->type == USB_DIAG_V1_TYPE_CMD) &&
        (header->object == USB_DIAG_V1_OBJ_CRASH_DUMP) &&
        (header->schema == USB_DIAG_CRASH_CMD_SCHEMA_V1))
    {
        if (u560_crashdump_handle_cmd_payload(payload, (size_t)header->payload_len) != 0)
        {
            s_diag_nack_pending = 1U;
        }
        return;
    }

    s_diag_nack_pending = 1U;
}

static void usb_diag_run_raw_cli(const char *cmd)
{
    if (!ENABLE_U560_CLI)
    {
        usb_diag_send_text("error: CLI disabled\r\n");
        return;
    }
    if (usb_diag_in_poll_mode() != 0)
    {
        usb_diag_send_text("error: cli unavailable during fatal polling; use UART mini_dump\r\n");
        return;
    }
    cli_app_process_line(usb_diag_cli_write, NULL, cmd);
}

static void usb_diag_process_line(const char *line)
{
    const char *cmd;

    if ((line == (const char *)0) || (*line == '\0'))
    {
        usb_diag_send_prompt();
        return;
    }

    cmd = usb_diag_skip_ws(line);
    if (*cmd == '\0')
    {
        usb_diag_send_prompt();
        return;
    }

    if (usb_diag_streq_ci(cmd, "help"))
    {
        usb_diag_send_help();
        usb_diag_send_prompt();
        return;
    }

    if (usb_diag_streq_ci(cmd, "status"))
    {
        usb_diag_send_status();
        usb_diag_send_prompt();
        return;
    }

    if (usb_diag_starts_with_ci(cmd, "at "))
    {
        cmd = usb_diag_skip_ws(cmd + 2U);
        usb_diag_handle_at_line(cmd);
        return;
    }

    if (usb_diag_starts_with_ci(cmd, "AT"))
    {
        usb_diag_handle_at_line(cmd);
        return;
    }

    if (usb_diag_streq_ci(cmd, "reboot"))
    {
        usb_diag_run_raw_cli(cmd);
        usb_diag_send_prompt();
        return;
    }

#if !ENABLE_U560_CLI
    if (usb_diag_starts_with_ci(cmd, "cli_useusb") || usb_diag_streq_ci(cmd, "cli") ||
        usb_diag_starts_with_ci(cmd, "cli "))
    {
        usb_diag_send_text("error: CLI disabled\r\n");
        usb_diag_send_prompt();
        return;
    }
#else
    if (usb_diag_starts_with_ci(cmd, "cli_useusb"))
    {
        const char *arg = usb_diag_skip_ws(cmd + 10U);

        if (*arg == '\0')
        {
            usb_diag_send_textf("cli_useusb=%lu\r\n", (unsigned long)s_cli_useusb);
        }
        else if (usb_diag_streq_ci(arg, "1"))
        {
            s_cli_useusb = 1U;
            usb_diag_send_textf("OK cli_useusb=1\r\n");
            /* Fresh framed banner + prompt so the host cli window lights up. */
            cli_app_emit_banner(usb_diag_cli_write_framed, NULL);
            usb_diag_send_prompt_framed();
        }
        else if (usb_diag_streq_ci(arg, "0"))
        {
            s_cli_useusb = 0U;
            /* Drop queued mirror bytes: nothing drains them while off. */
            taskENTER_CRITICAL();
            s_cli_mirror_tail = s_cli_mirror_head;
            taskEXIT_CRITICAL();
            usb_diag_send_textf("OK cli_useusb=0\r\n");
        }
        else
        {
            usb_diag_send_text("usage: cli_useusb [0|1]\r\n");
        }
        usb_diag_send_prompt();
        return;
    }

    /* "cli <line>" / bare "cli" (trailing space is stripped upstream):
     * the host cli window wraps every command with this prefix, and the
     * return path follows s_cli_useusb. */
    if (usb_diag_streq_ci(cmd, "cli") || usb_diag_starts_with_ci(cmd, "cli "))
    {
        const char *inner = usb_diag_skip_ws(cmd + 3U);

        /* Fatal polling runs with the scheduler/interrupt-driven task model
         * stopped.  cli_app_process_line() takes a FreeRTOS mutex and may
         * query task state, so entering it here would deadlock the crash
         * loop.  The mini_dump command interpreter is UART-only today. */
        if (usb_diag_in_poll_mode() != 0)
        {
            usb_diag_send_text("error: cli unavailable during fatal polling; use UART mini_dump\r\n");
            usb_diag_send_prompt();
            return;
        }

        if (strlen(inner) >= CLI_INPUT_MAX_LEN)
        {
            /* cli_app would run a truncated prefix; refuse the whole line. */
            char notice[64];
            int n = snprintf(notice, sizeof(notice),
                             "error: cli line too long (max %u UTF-8 bytes)\r\n",
                             (unsigned int)(CLI_INPUT_MAX_LEN - 1U));

            if (s_cli_useusb != 0U)
            {
                if (n > 0)
                {
                    usb_diag_cli_write_framed(NULL, notice, (unsigned long)n);
                }
                (void)usb_diag_cli_mirror_drain();
                usb_diag_send_prompt_framed();
            }
            else
            {
                if (n > 0)
                {
                    usb_diag_send_text(notice);
                }
                usb_diag_send_prompt();
            }
            return;
        }

        if (s_cli_useusb != 0U)
        {
            if (*inner != '\0')
            {
                cli_app_process_line(usb_diag_cli_write_framed, NULL, inner);
            }
            (void)usb_diag_cli_mirror_drain();
            usb_diag_send_prompt_framed();
        }
        else
        {
            if (*inner != '\0')
            {
                cli_app_process_line(usb_diag_cli_write, NULL, inner);
            }
            usb_diag_send_prompt();
        }
        return;
    }

#endif

    if (usb_diag_starts_with_ci(cmd, "diag "))
    {
        cmd = usb_diag_skip_ws(cmd + 4U);
        if (usb_diag_streq_ci(cmd, "help"))
        {
            usb_diag_send_help();
        }
        else if (usb_diag_streq_ci(cmd, "cplog"))
        {
            usb_diag_send_cplog_status();
        }
        else if (usb_diag_streq_ci(cmd, "status"))
        {
            usb_diag_send_status();
        }
        else if (usb_diag_starts_with_ci(cmd, "logsrc"))
        {
            usb_diag_handle_logsrc_command(usb_diag_skip_ws(cmd + 6U));
        }
        else if (usb_diag_starts_with_ci(cmd, "aplog"))
        {
            const char *aplog_cmd = usb_diag_skip_ws(cmd + 5U);

            if ((*aplog_cmd == '\0') || usb_diag_streq_ci(aplog_cmd, "status"))
            {
                usb_diag_send_aplog_status();
            }
            else if (usb_diag_streq_ci(aplog_cmd, "drops"))
            {
                usb_diag_send_aplog_drops();
            }
            else
            {
                usb_diag_send_text("usage: diag aplog [status|drops]\r\n");
            }
        }
        else if (usb_diag_streq_ci(cmd, "hello-bin"))
        {
            static const char hello[] = "bwdiag-v1";

            (void)usb_diag_send_frame(USB_DIAG_V1_TYPE_HELLO,
                                      USB_DIAG_V1_OBJ_CONTROL,
                                      USB_DIAG_SCHEMA_TEXT_V1,
                                      USB_DIAG_V1_FLAG_RESPONSE,
                                      hello,
                                      sizeof(hello) - 1U);
            return;
        }
        else if (usb_diag_starts_with_ci(cmd, "at "))
        {
            usb_diag_handle_at_line(usb_diag_skip_ws(cmd + 2U));
            return;
        }
        else if (usb_diag_streq_ci(cmd, "crashdump"))
        {
            u560_crashdump_request_redump();
            usb_diag_send_text("OK crashdump requested\r\n");
        }
        else if (usb_diag_streq_ci(cmd, "crashstatus"))
        {
            usb_diag_send_status();
        }
        else if (usb_diag_streq_ci(cmd, "sdio_prof start") ||
                 usb_diag_streq_ci(cmd, "sdio_prof stop") ||
                 usb_diag_streq_ci(cmd, "sdio_prof show") ||
                 usb_diag_streq_ci(cmd, "sdio_prof export"))
        {
            usb_diag_run_raw_cli(cmd);
        }
        else
        {
            usb_diag_send_text("ERR unknown diag cmd\r\n");
        }
        usb_diag_send_prompt();
        return;
    }

    usb_diag_send_text("ERR unknown cmd, type 'help'\r\n");
    usb_diag_send_prompt();
}

static int usb_diag_service_once(void)
{
#if (USB_DIAG_APDIAG_RELAY_ENABLED == 1)
    if (usb_diag_legacy_service_once() != 0)
    {
        return 1;
    }
#endif

    if (usb_diag_check_aplog_attach_timeout() != 0)
    {
        return 1;
    }

    if (s_diag_aplog_attach_ack_pending != 0U)
    {
        return usb_diag_send_aplog_attach_ack();
    }

    if (s_diag_aplog_fetch_request_pending != 0U)
    {
        uint32_t request_id = s_diag_aplog_fetch_request_id;
        int rc = ap_diag_scheduler_start_aplog_fetch(request_id);

        s_diag_aplog_fetch_request_pending = 0U;
        if (rc != 0)
        {
            s_diag_nack_pending = 1U;
        }
        return 1;
    }

    if (s_diag_aplog_stats_pending != 0U)
    {
        uint32_t tx_history_count;

        s_diag_aplog_stats_pending = 0U;
        tx_history_count = usb_diag_snapshot_tx_history();
        usb_diag_send_aplog_status();
        usb_diag_send_aplog_tx_history(s_diag_aplog_report_tx_history, tx_history_count);
        usb_diag_send_aplog_drops();
        return 1;
    }

    if (s_diag_hello_pending != 0U)
    {
        static const char hello[] = "bwdiag-v1";

        s_diag_hello_pending = 0U;
        (void)usb_diag_send_frame(USB_DIAG_V1_TYPE_HELLO,
                                  USB_DIAG_V1_OBJ_CONTROL,
                                  USB_DIAG_SCHEMA_TEXT_V1,
                                  USB_DIAG_V1_FLAG_RESPONSE,
                                  hello,
                                  sizeof(hello) - 1U);
        return 1;
    }

    if (s_diag_nack_pending != 0U)
    {
        static const char nack[] = "bad-frame";

        s_diag_nack_pending = 0U;
        (void)usb_diag_send_frame(USB_DIAG_V1_TYPE_NACK,
                                  USB_DIAG_V1_OBJ_CONTROL,
                                  USB_DIAG_SCHEMA_TEXT_V1,
                                  USB_DIAG_V1_FLAG_ERROR,
                                  nack,
                                  sizeof(nack) - 1U);
        return 1;
    }

    if (u560_crashdump_poll_service() != 0)
    {
        return 1;
    }

    if (s_diag_rx_notice_pending != 0U)
    {
        char notice[96];

        s_diag_rx_notice_pending = 0U;
        if (s_diag_rx_overflow_dropped != 0U)
        {
            uint32_t dropped = s_diag_rx_overflow_dropped;

            s_diag_rx_overflow_dropped = 0U;
            (void)snprintf(notice, sizeof(notice),
                           "error: %lu overlong line(s) dropped (max %u chars)\r\n",
                           (unsigned long)dropped,
                           (unsigned int)(USB_DIAG_CMD_MAX - 1U));
            usb_diag_emit_rx_notice(notice);
        }
        if (s_diag_push_dropped != 0U)
        {
            uint32_t dropped = s_diag_push_dropped;

            s_diag_push_dropped = 0U;
            (void)snprintf(notice, sizeof(notice),
                           "error: %lu command(s) dropped, queue full\r\n",
                           (unsigned long)dropped);
            usb_diag_emit_rx_notice(notice);
        }
        return 1;
    }

    /* AT responses first so diag-sourced commands answer before new input. */
    if (usb_diag_at_rsp_drain() != 0U)
    {
        return 1;
    }

    if (s_diag_queue_tail != s_diag_queue_head)
    {
        usb_diag_cmd_t cmd = s_diag_queue[s_diag_queue_tail];

        usb_diag_barrier();
        s_diag_queue_tail = (s_diag_queue_tail + 1U) % USB_DIAG_QUEUE_DEPTH;
        usb_diag_rstrip(cmd.text);
        usb_diag_process_line(cmd.text);
        return 1;
    }

    {
        int background_due = usb_diag_background_drain_due();

        if ((s_diag_drain_requested != 0U) || (background_due != 0))
        {
            int drained;

            s_diag_drain_requested = 0U;
            drained = ap_diag_scheduler_service_once();
            if (drained != 0)
            {
                /* Continue in this wake-up until every sealed page is sent. */
                s_diag_drain_requested = 1U;
                return 1;
            }
            if (background_due != 0)
            {
                usb_diag_note_background_drain();
            }
        }
    }

    /* Flush uart-mirror bytes last so queue and background keep priority. */
    if (usb_diag_cli_mirror_drain() != 0U)
    {
        return 1;
    }

    return 0;
}

void usb_diag_poll_service(void)
{
    uint32_t budget = (usb_diag_in_poll_mode() != 0) ? 1U : 4U;
    uint32_t loops = 0U;

    while ((loops < budget) && (usb_diag_service_once() != 0))
    {
        loops++;
    }
}

void usb_diag_request_aplog_stats(void)
{
    s_diag_aplog_stats_pending = 1U;
    usb_diag_wake_task();
}

static void usb_diag_task(void *arg)
{
    (void)arg;

    for (;;)
    {
        if (usb_diag_service_once() == 0)
        {
            (void)ulTaskNotifyTake(pdTRUE, usb_diag_background_wait_ticks());
        }
    }
}

void comDiagVcpInit(void)
{
    if (s_diag_initialized != 0)
    {
        return;
    }


    s_diag_queue_head = 0U;
    s_diag_queue_tail = 0U;
    s_diag_rx_len = 0U;
    s_diag_rx_frame_len = 0U;
    s_diag_rx_frame_expect = 0U;
    s_diag_binary_active = 0U;
#if (USB_DIAG_APDIAG_RELAY_ENABLED == 1)
    s_diag_legacy_rx_len = 0U;
    s_diag_legacy_rx_expect = 0U;
    s_diag_legacy_request_len = 0U;
    s_diag_legacy_rx_active = 0U;
    s_diag_legacy_state = USB_DIAG_LEGACY_IDLE;
    s_diag_legacy_expected_seq = 0U;
    s_diag_legacy_response_len = 0U;
    u560_apdiag_bridge_register_response_callback(usb_diag_legacy_response_callback, NULL);
#endif
    s_diag_hello_pending = 0U;
    s_diag_nack_pending = 0U;
    s_diag_aplog_stats_pending = 0U;
    s_diag_aplog_fetch_request_pending = 0U;
    s_diag_aplog_fetch_request_id = 0U;
    s_diag_aplog_attach_ack_pending = 0U;
    s_diag_aplog_attach_nonce = 0U;
    s_diag_aplog_attach_session = 0U;
    s_diag_aplog_attach_prepared = 0U;
    s_diag_aplog_host_state = APLOG_HOST_CLOSED;
    s_diag_aplog_attach_prepare_ms = 0U;
    s_diag_aplog_attach_deadline_ms = 0U;
    s_diag_aplog_attach_timed_out = 0U;
    s_diag_aplog_attach_legacy_deadline_ms = 0U;
    s_diag_aplog_attach_timeout_count = 0U;
    s_diag_aplog_attach_last_timeout_ms = 0U;
    s_diag_aplog_attach_legacy_count = 0U;
    s_diag_aplog_attach_last_legacy_ms = 0U;
    s_diag_tx_busy = 0U;
    s_diag_tx_result = 0;
    s_diag_tx_submit_count = 0U;
    s_diag_tx_complete_count = 0U;
    s_diag_tx_short_completions = 0U;
    s_diag_tx_submit_failures = 0U;
    s_diag_tx_transport_aborts = 0U;
    s_diag_tx_submitted_bytes = 0U;
    s_diag_tx_max_transfer_bytes = 0U;
    s_diag_tx_max_completion_ms = 0U;
    s_diag_tx_last_completion_ms = 0U;
    s_diag_tx_max_completion_interval_ms = 0U;
    s_diag_tx_last_completion_interval_ms = 0U;
    s_diag_tx_last_complete_at_ms = 0U;
    s_diag_tx_active_sequence = 0U;
    s_diag_tx_active_submit_ms = 0U;
    s_diag_tx_active_length = 0U;
    s_diag_tx_history_write_index = 0U;
    s_diag_tx_history_count = 0U;
    memset(s_diag_tx_history, 0, sizeof(s_diag_tx_history));
    memset(s_diag_aplog_report_tx_history, 0, sizeof(s_diag_aplog_report_tx_history));
    s_diag_tx_seq = 0U;
    s_diag_next_drain_tick = xTaskGetTickCount() + usb_diag_background_period_ticks();
    s_diag_task = (TaskHandle_t)0;
    s_diag_drain_requested = 0U;
    s_cli_useusb = 0U;
    s_cli_mirror_head = 0U;
    s_cli_mirror_tail = 0U;
    s_cli_mirror_dropped = 0U;
    s_diag_rx_line_overflow = 0U;
    s_diag_rx_overflow_dropped = 0U;
    s_diag_push_dropped = 0U;
    s_diag_rx_notice_pending = 0U;
    if (ENABLE_U560_CLI)
    {
        bsp_uart_write_mirror_set(usb_diag_cli_mirror_uart_write);
    }
    ap_diag_scheduler_init();
    usb_diag_test_init();

    if (xTaskCreate(usb_diag_task,
                    "usb_diag",
                    USB_DIAG_TASK_STACK,
                    (void *)0,
                    USB_DIAG_TASK_PRIO,
                    &s_diag_task) != pdPASS)
    {
        io_printf("usb diag: task create failed\r\n");
        return;
    }

    s_diag_initialized = 1;
}

void comAtVcpInit(void)
{
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
    (void)u560_at_broker_init();
#endif
}
