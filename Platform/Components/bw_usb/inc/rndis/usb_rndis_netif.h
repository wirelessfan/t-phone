/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_rndis_netif.h
Description : RNDIS network interface and packet transfer.
History:
***************************************************************************/

#ifndef U560_USB_RNDIS_NETIF_H
#define U560_USB_RNDIS_NETIF_H

#include <stdint.h>
#include "usb_rndis_tx_backend.h"
#include "usb_rndis_tx_diag.h"

#include "lwip/err.h"
#include "lwip/netif.h"

/*
 * Experimental USB RNDIS RX zero-copy path.
 * When enabled, the USB OUT DMA buffer is backed directly by uni_netbuf
 * storage so the DMA-to-netbuf memcpy in usb_rndis_deliver_payload() is
 * skipped. This currently forces single-packet RNDIS transfers. Fast NAT may
 * reuse these posted buffers for virtio TX when the posted-slot waterline is
 * still healthy; otherwise it falls back to copy to protect USB RX capacity.
 */
#ifndef U560_USB_RNDIS_RX_ZEROCOPY_ENABLE
#define U560_USB_RNDIS_RX_ZEROCOPY_ENABLE 0
#endif

/*
 * High-throughput RX mode. USB OUT DMA uses three TOPRAM staging slots
 * and each frame is copied to the existing uni_netbuf path.
 */
#ifndef U560_USB_RNDIS_RX_AGGR_PERF_ENABLE
#define U560_USB_RNDIS_RX_AGGR_PERF_ENABLE 0
#endif

/* SG is the maintained TX backend. Legacy non-SG uses two 8 KiB TOPRAM
 * slots plus two cached HyperRAM overflow slots; clean precedes READY. */
#ifndef U560_USB_RNDIS_TX_AGGR_ENABLE
#define U560_USB_RNDIS_TX_AGGR_ENABLE 0
#endif

/* Accept Wi-Fi-owned PBUF_REF buffers in the USB TX reference path. */
#ifndef U560_USB_RNDIS_TX_WIFI_REF_ENABLE
#define U560_USB_RNDIS_TX_WIFI_REF_ENABLE 1
#endif

/* Retain Wi-Fi RX pbufs in the USB TX aggregate queue. */
#ifndef U560_USB_RNDIS_TX_PBUF_QUEUE_ENABLE
#define U560_USB_RNDIS_TX_PBUF_QUEUE_ENABLE U560_USB_RNDIS_TX_AGGR_ENABLE
#endif

/* CMake passes these settings explicitly; keep non-CMake builds consistent. */
#ifndef U560_USB_RNDIS_TX_PBUF_QUEUE_LEN
#define U560_USB_RNDIS_TX_PBUF_QUEUE_LEN 256U
#endif

/* Independent pure-ACK FIFO; data cannot consume its reserved entries. */
#ifndef U560_USB_RNDIS_TX_ACK_QUEUE_ENABLE
#define U560_USB_RNDIS_TX_ACK_QUEUE_ENABLE 1
#endif
#define U560_USB_RNDIS_TX_ACK_QUEUE_LEN 32U
#define U560_USB_RNDIS_TX_ACK_QUEUE_ACTIVE \
    ((U560_USB_RNDIS_TX_ACK_QUEUE_ENABLE == 1) && \
     (U560_USB_RNDIS_TX_AGGR_ENABLE == 1) && \
     (U560_USB_RNDIS_TX_PBUF_QUEUE_ENABLE == 1))

/* Defer only the CP doorbell within one USB OUT aggregate, never by a timer. */
#ifndef U560_USB_RNDIS_RX_CP_BATCH_KICK_ENABLE
#define U560_USB_RNDIS_RX_CP_BATCH_KICK_ENABLE 0
#endif

/* Option A: bounded preparation in virtio RX, followed by queue-only publishing.
 * The two experiment switches are mutually exclusive. */
#ifndef U560_USB_RNDIS_TX_BATCH_PUBLISH_ENABLE
#define U560_USB_RNDIS_TX_BATCH_PUBLISH_ENABLE 1
#endif
#ifndef U560_USB_RNDIS_TX_BATCH_WAIT_MS
/* Queue-full backpressure budget for the whole batch, not a fill delay. */
#define U560_USB_RNDIS_TX_BATCH_WAIT_MS 1U
#endif
/* Queue headroom must not grow the producer's per-batch work budget. */
#ifndef U560_USB_RNDIS_TX_SG_BATCH_MAX
#define U560_USB_RNDIS_TX_SG_BATCH_MAX 128U
#endif
#if (U560_USB_RNDIS_TX_PBUF_QUEUE_LEN < 1) || (U560_USB_RNDIS_TX_SG_BATCH_MAX < 1)
#error "USB TX queue and producer batch limits must be positive"
#endif
#if U560_USB_RNDIS_TX_SG_ENABLE
#define U560_USB_RNDIS_TX_BATCH_MAX \
    ((U560_USB_RNDIS_TX_SG_BATCH_MAX < U560_USB_RNDIS_TX_PBUF_QUEUE_LEN) ? \
     U560_USB_RNDIS_TX_SG_BATCH_MAX : U560_USB_RNDIS_TX_PBUF_QUEUE_LEN)
#else
#define U560_USB_RNDIS_TX_BATCH_MAX 7U
#endif
#define U560_USB_RNDIS_TX_BATCH_PUBLISH_ACTIVE \
    ((U560_USB_RNDIS_TX_BATCH_PUBLISH_ENABLE == 1) && \
     (U560_USB_RNDIS_TX_AGGR_ENABLE == 1) && \
     (U560_USB_RNDIS_TX_PBUF_QUEUE_ENABLE == 1))

#if (U560_USB_RNDIS_TX_PBUF_QUEUE_ENABLE == 1) && \
    (U560_USB_RNDIS_TX_AGGR_ENABLE != 1)
#error "U560 USB RNDIS TX pbuf queue requires TX aggregation"
#endif

/*
 * Coalesce superseded pure TCP ACKs before USB IN submission.  In
 * single-message TX mode the pending ACK is sent as its own transfer with
 * dequeue priority; combined with TX aggregation the latest pending ACK
 * leads every aggregate while superseded ACKs are dropped at enqueue time.
 */
#ifndef U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE
#define U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE 0
#endif

#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1) && \
    (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE != 1)
#error "U560 USB RNDIS TX aggregation requires RX aggregation mode"
#endif

#if (U560_USB_RNDIS_RX_ZEROCOPY_ENABLE == 1) && \
    (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE != 1)
#define U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE 1
#else
#define U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE 0
#endif

#ifndef U560_USB_RNDIS_RX_ZEROCOPY_TRACE_ENABLE
#define U560_USB_RNDIS_RX_ZEROCOPY_TRACE_ENABLE 0
#endif

#ifndef U560_USB_RNDIS_RX_ZEROCOPY_MIN_FREE
#define U560_USB_RNDIS_RX_ZEROCOPY_MIN_FREE 16U
#endif

#ifndef U560_USB_RNDIS_RX_ZEROCOPY_LWIP_BORROW_BUDGET
#define U560_USB_RNDIS_RX_ZEROCOPY_LWIP_BORROW_BUDGET 4U
#endif

/*
 * Maximum number of already queued USB OUT completions processed by one
 * usb_rndis_rx wakeup. This is a work-conserving burst, not a wire-format
 * aggregation: every Ethernet frame keeps its independent TX path.
 */
#ifndef U560_USB_RNDIS_RX_BURST_MAX
#define U560_USB_RNDIS_RX_BURST_MAX 8U
#endif

typedef struct {
    uint32_t rx_submit_pkts;
    uint32_t rx_submit_bytes;
    uint32_t rx_zerocopy_hits;
    uint32_t rx_zerocopy_lwip_inline_hits;
    uint32_t rx_zerocopy_lwip_borrowed_hits;
    uint32_t rx_zerocopy_fallbacks;
    uint32_t rx_zerocopy_pressure_fallbacks;
    uint32_t rx_zerocopy_lwip_forced_fallbacks;
    uint32_t rx_zerocopy_lwip_budget_fallbacks;
    uint32_t rx_zerocopy_bridge_eth_forward_hits;
    uint32_t rx_zerocopy_bridge_local_control_hits;
    uint32_t rx_zerocopy_release_count;
    uint32_t rx_zerocopy_short_drop;
    uint32_t rx_zerocopy_proto_drop;
    uint32_t rx_zerocopy_alloc_fail;
} usb_rndis_rx_zerocopy_stats_snapshot;

typedef struct {
    uint32_t fallback_copy_attempts;
    uint32_t wan_try_main_visible;
    uint32_t wan_try_main_visible_hit;
    uint32_t wan_try_main_visible_fail;
    uint32_t skip_l2_multicast;
    uint32_t skip_non_ipv4;
    uint32_t skip_bad_ipv4;
    uint32_t skip_ip_multicast_or_broadcast;
    uint32_t skip_bridge_unknown;
    uint32_t skip_lan_ip;
    uint32_t skip_lan_subnet;
} usb_rndis_tx_path_stats_snapshot;

/* USB ingress small-frame allocation, before WAN/local routing. */
typedef struct {
    uint32_t normal_hits;
    uint32_t main_fallbacks;
    uint32_t alloc_failures;
    uint32_t frame_max;
} usb_rndis_rx_small_stats_snapshot;

typedef struct {
    uint32_t active;
    uint32_t target_bytes;
    uint32_t received_bytes;
    uint32_t received_frames;
    uint32_t elapsed_ms;
    uint32_t done;
} usb_rndis_raw_rx_stats_snapshot;

/* TX counts frames; RX counts rejection events (an aggregate may contain many
 * frames). TIMEOUT counts waits, not confirmed packet loss. Cumulative at boot. */
typedef enum {
    USB_RNDIS_DROP_TX_POOL,
    USB_RNDIS_DROP_TX_QUEUE,
    USB_RNDIS_DROP_TX_SUBMIT,
    USB_RNDIS_DROP_TX_PREPARE,
    USB_RNDIS_DROP_TX_LINK,
    USB_RNDIS_DROP_RX,
    USB_RNDIS_DROP_TX_TIMEOUT,
    USB_RNDIS_DROP_COUNT
} usb_rndis_drop_reason;

typedef struct {
    uint32_t count[USB_RNDIS_DROP_COUNT];
} usb_rndis_drop_stats_snapshot;

/* Counters for separating lwIP enqueue pressure from USB IN completion loss. */
typedef struct {
    uint32_t rx_submit_pkts;
    uint32_t rx_submit_bytes;
    uint32_t rx_queue_drop;
    uint32_t rx_input_pkts;
    uint32_t rx_input_bytes;
    uint32_t rx_input_err;
    uint32_t tx_enqueue_pkts;
    uint32_t tx_enqueue_bytes;
    uint32_t tx_alloc_fail;
    uint32_t tx_queue_drop;
    uint32_t tx_no_link_drop;
    uint32_t tx_submit_fail;
    uint32_t tx_submit_pkts;
    uint32_t tx_submit_bytes;
    uint32_t tx_submit_transfers;
    uint32_t tx_complete;
    uint32_t tx_complete_transfers;
    uint32_t tx_aggregate_packets;
    uint32_t tx_pipeline_prefill;
    uint32_t tx_pipeline_miss;
    uint32_t tx_ack_coalesce_queued;
    uint32_t tx_ack_coalesce_replaced;
    uint32_t tx_ack_coalesce_pending;
    uint32_t tx_timeout;
    uint32_t tx_wait_total_ms;
    uint32_t tx_last_submit_rc;
    uint32_t tx_last_wait_ms;
    uint32_t tx_max_wait_ms;
    uint32_t rx_queue_depth;
    uint32_t tx_queue_depth;
} usb_rndis_io_stats_snapshot;

typedef struct {
    uint32_t enabled;
    uint32_t host_max_transfer;
    uint32_t transfer_budget;
    uint32_t late_seal;
    uint32_t task_submits;
    uint32_t isr_submits;
    uint32_t extend_builds;
    uint32_t ready_peak;
    uint32_t ready;
    uint32_t busy;
    uint32_t halted;
    int32_t active;
    uint32_t diag_enabled, counter_hz, queue_depth, ready_miss;
    uint32_t submit_packets, submit_bytes, submit_transfers, completions;
    /* Full USB IN completions only; Ethernet bytes exclude RNDIS/padding.
     * Available with aggregation/profile disabled too. Not a host TCP ACK. */
    uint32_t complete_packets, complete_short, complete_ignored, link_ready;
    uint64_t complete_bytes;
    uint32_t batch_commits, batch_staged, batch_published, batch_waits;
    uint32_t batch_timeouts, batch_dropped, batch_queue_peak, batch_max;
    uint32_t queue_capacity, producer_batch_limit;
    uint32_t ack_capacity, ack_queued, ack_peak, ack_enqueued, ack_dequeued, ack_dropped;
    usb_rndis_tx_diag_stats diag;
} usb_rndis_tx_pipeline_stats;

#ifdef __cplusplus
extern "C" {
#endif

int u560_usb_rndis_netif_start(struct netif *bridge_netif);
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1) && U560_USB_RNDIS_TX_BATCH_PUBLISH_ACTIVE
/* Only one producer may own a batch. begin/stage do not wait; commit must run
 * outside lwIP/driver locks. A staged frame is owned by USB until published
 * or released on a bounded queue-space timeout/disconnect. */
int usb_rndis_tx_batch_begin(void);
int usb_rndis_tx_batch_stage(struct netif *egress, struct pbuf *p, err_t *result);
void usb_rndis_tx_batch_commit(void);
#endif
int u560_usb_rndis_netif_is_ready(void);
int u560_usb_rndis_netif_is_usb_ready(void);
void u560_usb_rndis_netif_set_usb_ready(int ready);
void u560_usb_rndis_netif_set_host_connected(int connected);
int u560_usb_rndis_netif_is_host_connected(void);
int u560_usb_rndis_netif_rx_submit(const uint8_t *buffer, uint32_t length);
void u560_usb_rndis_netif_tx_complete_from_isr(uint32_t requested_bytes,
                                                uint32_t bytes_txed);
void u560_usb_rndis_netif_invalidate_tx(int from_isr);
/* Hardware stop/reset has completed successfully; active slots may be retired. */
void u560_usb_rndis_netif_tx_stopped(int from_isr);
void usb_rndis_get_rx_zerocopy_stats(usb_rndis_rx_zerocopy_stats_snapshot *snapshot);
void usb_rndis_get_tx_path_stats(usb_rndis_tx_path_stats_snapshot *snapshot);
void usb_rndis_get_rx_small_stats(usb_rndis_rx_small_stats_snapshot *snapshot);
void usb_rndis_get_io_stats(usb_rndis_io_stats_snapshot *snapshot);
void usb_rndis_get_drop_stats(usb_rndis_drop_stats_snapshot *snapshot);
void usb_rndis_get_tx_pipeline_stats(usb_rndis_tx_pipeline_stats *snapshot);

/* Returns the current number of packets waiting in the RNDIS TX queue.
 * Used by senders (e.g. the udp_tx CLI test) to apply backpressure so an
 * unbounded flood does not overflow the queue (xQueueSend 0-timeout drop).
 * Only meaningful when the USB RNDIS path is built in. */
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
uint32_t usb_rndis_tx_queue_waiting(void);
#endif
int usb_rndis_raw_rx_start(uint32_t target_bytes);
void usb_rndis_raw_rx_stop(void);
void usb_rndis_get_raw_rx_stats(usb_rndis_raw_rx_stats_snapshot *snapshot);

#ifdef __cplusplus
}
#endif

#endif
