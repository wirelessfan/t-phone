/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : virtio_net.h
Description : Virtio network device and packet queues.
History:
***************************************************************************/

#ifndef VIRTIO_NET_H
#define VIRTIO_NET_H

#include <stdint.h>

#include "virtio_mmio.h"
#include "uni_netbuf.h"
#include "virtio_net_rx_diag.h"
#include "u560_addr.h"

#define VIRTIO_NET_RX_QUEUE_SIZE     U560_VIRTIO_RX_QUEUE_SIZE
#define VIRTIO_NET_TX_QUEUE_SIZE     U560_VIRTIO_TX_QUEUE_SIZE
#define VIRTIO_NET_RX_QUEUE          0U
#define VIRTIO_NET_TX_QUEUE          1U
#define VIRTIO_NET_MAX_PACKET_SIZE   1514U
#define VIRTIO_NET_TX_NO_DESC        (-2)
/*
 * Keep RX pre-posted buffers below queue depth.
 * RX descriptors are recycled early, but RX data buffers may live longer
 * until lwIP/AIC consumers finally release them, so the data pool must stay
 * larger than the permanently posted RX set. Post 448 of the 512 ring
 * entries, leaving 608 of MAIN1056 for in-flight forwarding and USB traffic.
 */
#define VIRTIO_NET_RX_BUFFERS        448U

typedef struct {
    uint8_t flags;
    uint8_t gso_type;
    uint16_t hdr_len;
    uint16_t gso_size;
    uint16_t csum_start;
    uint16_t csum_offset;
    uint16_t num_buffers;
} __attribute__((packed)) virtio_net_hdr;

typedef struct {
    uint32_t init_count;
    uint32_t irq_count;
    uint32_t vring_irq_count;
    uint32_t config_irq_count;
    uint32_t tx_reclaim_runs;
    uint32_t tx_reclaim_descs;
    uint32_t rx_refill_count;
    uint32_t rx_refill_kicks;
    uint32_t guard_fail_count;
    uint32_t tx_no_desc_count;
    uint32_t tx_bad_head_count;
    uint32_t tx_add_fail_count;
    uint32_t rx_bad_used_len_count;
    uint32_t rx_bad_desc_count;
    uint32_t rx_refill_alloc_fail_count;
    uint16_t rx_avail_window_min;
    uint16_t tx_free_window_min;
    uint32_t rx_ack_rescue_attempts;
    uint32_t rx_ack_rescue_ok;
    uint32_t rx_ack_rescue_empty;
    uint32_t rx_ack_rescue_oversize;
    uint32_t rx_ack_rescue_repost_fail;
    uint32_t last_irq_status;
    uint32_t last_tx_len;
    uint32_t last_rx_len;
    uint32_t last_guard_code;
    uint32_t last_guard_arg0;
    uint32_t last_guard_arg1;
} virtio_net_profile;

typedef struct {
    uint32_t initialized;
    uint32_t tx_packets;
    uint32_t rx_packets;
    /* Valid Ethernet frames before admission/refill, including local drops. */
    uint32_t rx_seen_packets;
    uint64_t rx_seen_bytes;
    uint32_t tx_errors;
    uint32_t rx_errors;
    uint32_t rx_arp;
    uint32_t rx_ip;
    uint32_t rx_other;
    uint32_t features;
    uint32_t hdr_len;
    uint8_t mac[6];
    uint16_t status;
    virtio_net_profile profile;
    virtio_net_rx_diag_stats rx_diag;
} virtio_net_profile_snapshot;

typedef struct virtio_net_device {
    virtio_regs *regs;
    uintptr_t base;
    uint32_t version;
    virtio_transport transport;
    uint8_t mac[6];
    uint16_t status;
    uint32_t features;
    uint16_t hdr_len;
    virtqueue rx_queue;
    virtqueue tx_queue;
    uni_netbuf *rx_buffers[VIRTIO_NET_RX_BUFFERS];
    uni_netbuf *rx_desc_buffers[VIRTIO_NET_RX_QUEUE_SIZE];
    uint16_t rx_buf_idx;
    uni_netbuf *rx_pending;
    uint8_t rx_refill_needed;
    uni_netbuf *tx_buffers[VIRTIO_NET_TX_QUEUE_SIZE];
    uint32_t tx_packets;
    uint32_t rx_packets;
    /* Valid Ethernet frames before admission/refill, including local drops. */
    uint32_t rx_seen_packets;
    uint64_t rx_seen_bytes;
    uint32_t tx_errors;
    uint32_t rx_errors;
    uint32_t rx_arp;
    uint32_t rx_ip;
    uint32_t rx_other;
    virtio_net_profile profile;
    /* Refills since the last RX avail kick. Task context only: rx_take
     * defers its kick and the drain loop flushes it once per batch. */
    uint8_t rx_refill_pending;
    /* Protected by the virtqueue IRQ lock; task-owned notification scope. */
    uintptr_t tx_kick_batch_owner;
    uint16_t tx_kick_pending;
#if U560_NET_PATH_DIAG_ENABLE
    virtio_net_rx_diag rx_diag;
#endif
    int initialized;
} virtio_net_device;

int virtio_net_init(virtio_net_device *dev);
int virtio_net_init_with_config(virtio_net_device *dev, const virtio_transport_config *config);
void virtio_net_cleanup(virtio_net_device *dev);
int virtio_net_tx(virtio_net_device *dev, const uint8_t *data, uint32_t len);
int virtio_net_tx_owned(virtio_net_device *dev, uni_netbuf *netbuf, uint32_t len);
/* Task context only. Match a successful begin with end. Flush before blocking
 * on a slow path; non-owner TX and ring pressure also flush pending work. */
int virtio_net_tx_kick_batch_begin(virtio_net_device *dev);
void virtio_net_tx_kick_batch_flush(virtio_net_device *dev);
void virtio_net_tx_kick_batch_end(virtio_net_device *dev);
int virtio_net_rx(virtio_net_device *dev, uint8_t *buffer, uint32_t *len);
#define VIRTIO_RX_PACKET 0
#define VIRTIO_RX_DROPPED 1
#define VIRTIO_RX_EMPTY (-1)
#define VIRTIO_RX_ERROR (-2)
/* No packet consumed: retry the outstanding refill after yielding. */
#define VIRTIO_RX_RETRY (-3)
/* CHECK controls admission; POOL_DROP notifies before recycling (return ignored). */
enum { VIRTIO_RX_CHECK, VIRTIO_RX_POOL_DROP };
#define VIRTIO_RX_ADMIT_ACK 2
/* CHECK returns 0 to recycle, 1 for data, or VIRTIO_RX_ADMIT_ACK for a pure ACK. */
typedef int (*virtio_rx_admit_fn)(void *arg, const uint8_t *frame, uint32_t len, unsigned event);
/* A valid packet may be returned before its replacement is available.
 * The next call completes that refill before consuming another descriptor. */
int virtio_net_rx_take_admit(virtio_net_device *dev, uni_netbuf **netbuf,
                             uint8_t **payload, uint32_t *len,
                             virtio_rx_admit_fn admit, void *arg);
int virtio_net_rx_take(virtio_net_device *dev,
                       uni_netbuf **netbuf,
                       uint8_t **payload,
                       uint32_t *len);
/* Kick the RX avail ring once if any deferred refill is pending. Call at
 * the end of an rx_take drain loop; rx_take itself only self-kicks after
 * VIRTIO_NET_RX_REFILL_KICK_BATCH refills so a huge burst still feeds the
 * backend. */
void virtio_net_rx_kick_flush(virtio_net_device *dev);
/* 1 when the RX used ring has entries the driver has not consumed yet.
 * ISR-safe: one uncached read plus a task-side counter compare. */
int virtio_net_rx_pending(const virtio_net_device *dev);
void virtio_net_isr(virtio_net_device *dev);
void virtio_net_handle_interrupt_status(virtio_net_device *dev, uint32_t isr_status);
void virtio_net_get_mac(virtio_net_device *dev, uint8_t *mac);
void virtio_net_print_stats(virtio_net_device *dev);
void virtio_net_get_profile_snapshot(const virtio_net_device *dev, virtio_net_profile_snapshot *snapshot);
void virtio_net_get_window_low(virtio_net_device *dev, uint32_t *rx_avail, uint32_t *tx_free);
void virtio_net_set_default_transport_config(const virtio_transport_config *config);
void virtio_net_clear_default_transport_config(void);

#endif /* VIRTIO_NET_H */
