#ifndef VIRTIO_NETIF_H
#define VIRTIO_NETIF_H

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#include "lwip/err.h"
#include "lwip/netif.h"

#include <stdint.h>

#include "virtio_net.h"
#include "u560_net_forward.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VIRTIO_NETIF_RATE_UNLIMITED UINT32_MAX
#define VIRTIO_NETIF_TX_RATE_DROPPED 1

typedef struct {
    uint32_t bytes_per_second;
    uint32_t last_ms;
    uint64_t credit;
} virtio_netif_rate_t;

typedef struct {
    struct netif *netif;
    virtio_net_device *virtio_dev;
    TaskHandle_t input_task_handle;
    SemaphoreHandle_t rx_sem;
    SemaphoreHandle_t stopped;
    TaskHandle_t forward_task_handle;
    u560_forward_queue forward;
    volatile int running;
    /* Source MAC of first unicast frame received from the peer.
     * Captured without ARP/NDP — valid for any IP version. */
    volatile uint8_t peer_mac_valid;
    uint8_t peer_mac[6];
    virtio_netif_rate_t rx_rate;
    virtio_netif_rate_t tx_rate;
} virtio_netif_ctx;

typedef struct {
    uint32_t tx_linkoutput_calls;
    uint32_t tx_direct_calls;
    uint32_t tx_direct_hits;
    uint32_t tx_direct_fail_unaligned;
    uint32_t tx_direct_fail_submit;
    uint32_t tx_direct_fail_no_desc;
    uint32_t tx_direct_fail_bad_head;
    uint32_t tx_direct_fail_add_chain;
    uint32_t tx_reuse_attempts;
    uint32_t tx_reuse_hits;
    uint32_t tx_reuse_aligned_hits;
    uint32_t tx_reuse_misaligned_hits;
    uint32_t tx_reuse_fail_not_single;
    uint32_t tx_reuse_fail_not_uni;
    uint32_t tx_reuse_fail_data_mismatch;
    uint32_t tx_reuse_fail_len_mismatch;
    uint32_t tx_reuse_fail_not_device_visible;
    uint32_t tx_reuse_fail_not_visible_main_pool;
    uint32_t tx_reuse_fail_not_visible_normal_pool;
    uint32_t tx_reuse_fail_not_visible_fast_forward;
    uint32_t tx_reuse_fail_not_visible_rx_posted;
    uint32_t tx_reuse_fail_not_visible_owner_usb;
    uint32_t tx_reuse_fail_not_visible_owner_lwip;
    uint32_t tx_reuse_fail_rx_posted;
    uint32_t tx_reuse_fail_capacity;
} virtio_netif_zerocopy_stats_snapshot;

typedef struct {
    uint32_t q1_wifi_no_desc_try, q1_wifi_no_desc_drop;
    uint32_t q1_wifi_alloc_drop, q1_wifi_submit_drop, q1_wifi_rate_drop;
    uint32_t wifi_rx_packets, wifi_rx_mem_drop, wifi_rx_other_drop;
    uint32_t wifi_dl_packets, wifi_dl_pool_drop, wifi_dl_other_drop;
    uint32_t wifi_dl_flow_drop[2];
    uint32_t wifi_txbuf_timeout;
    uint32_t sdio_credit_timeout, sdio_credit_frames;
    uint32_t idle_min_permille;
} virtio_netif_wifi_loss_stats;

/*
 * Called immediately before an Ethernet frame is submitted to the AP -> CP
 * virtio TX queue.  The frame pointer is valid only for the duration of the
 * callback; a hook must copy any data it wants to retain and must not block,
 * allocate memory, or transmit another packet from this context.
 */
typedef void (*virtio_netif_tx_hook_t)(struct netif *netif,
                                       const uint8_t *frame,
                                       uint16_t frame_len,
                                       void *arg);

err_t virtio_netif_init(struct netif *netif);
/* Rates are bytes/s; zero blocks, RATE_UNLIMITED disables limiting. */
int virtio_netif_set_rate(struct netif *netif, uint32_t rx_rate, uint32_t tx_rate);
void virtio_netif_input_task(void *arg);
void virtio_netif_notify_rx(virtio_netif_ctx *ctx);
void virtio_netif_cleanup(virtio_netif_ctx *ctx);
/* Returns the source MAC of the first unicast frame received on netif.
 * Returns 0 on success, -1 if no frame has been seen yet.
 * Thread-safe: reads a single volatile flag written once by the RX task. */
int virtio_netif_get_peer_mac(struct netif *netif, uint8_t mac_out[6]);
/* Returns captured peer MAC when available, otherwise uses the fixed backend fallback. */
int virtio_netif_get_peer_mac_or_fallback(struct netif *netif, uint8_t mac_out[6]);
/* Returns 0 when sent, VIRTIO_NETIF_TX_RATE_DROPPED when rate-limited,
 * VIRTIO_NET_TX_NO_DESC when full, or -1 for other errors. */
int virtio_netif_tx_netbuf(struct netif *netif, uni_netbuf *netbuf, uint16_t len);
/* Register one optional AP -> CP TX observer.  Pass NULL to unregister it.
 * Registration is intended for setup/teardown, not from the hook itself. */
int virtio_netif_register_tx_hook(virtio_netif_tx_hook_t hook, void *arg);
void virtio_netif_get_zerocopy_stats(virtio_netif_zerocopy_stats_snapshot *snapshot);
void virtio_netif_get_forward_stats(uint32_t stats[5]);
void virtio_netif_note_wifi_rx(void);
void virtio_netif_note_wifi_rx_mem_drop(void);
void virtio_netif_note_wifi_rx_other_drop(void);
void virtio_netif_note_wifi_txbuf_timeout(void);
void virtio_netif_note_wifi_dl_packet(void);
void virtio_netif_note_rate_drop(uint8_t downlink);
void virtio_netif_note_sdio_credit_timeout(uint32_t frames);
void virtio_netif_wifi_loss_poll(void);
int virtio_netif_get_traffic_bytes(struct netif *netif,
                                   uint64_t *tx_bytes,
                                   uint64_t *rx_bytes);
int virtio_netif_get_total_traffic_bytes(uint64_t *tx_bytes,
                                         uint64_t *rx_bytes);
void virtio_netif_restore_total_traffic_bytes(uint64_t tx_bytes,
                                              uint64_t rx_bytes);

#ifdef __cplusplus
}
#endif

#endif /* VIRTIO_NETIF_H */
