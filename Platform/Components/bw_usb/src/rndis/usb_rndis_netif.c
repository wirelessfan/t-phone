/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_rndis_netif.c
Description : RNDIS network interface and packet transfer.
History:
***************************************************************************/

#include "usb_rndis_netif.h"

#include <string.h>
#include <stdint.h>

#include "basic_io.h"
#include "basic_state.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"
#include "uni_netbuf.h"
#if U560_USB_RNDIS_TX_ACK_QUEUE_ACTIVE
/* Use the same cache-aware IPv4/IPv6 ACK policy as the CP handoff queue. */
#include "u560_net_forward.h"
#endif
#include "u560_5gnet.h"
#include "virtio_net.h"
#if defined(ENABLE_U560_ETHERNET) && (ENABLE_U560_ETHERNET == 1)
#include "u560_eth_netif.h"
#endif
#include "u560_fast_nat.h"
#include "u560_memcpy.h"
#include "u560_netmgr.h"
#include "u560_addr.h"
#include "bsp_cache.h"
#if U560_NET_PATH_DIAG_ENABLE
#include "core_ca.h"
#endif
#include "usb_cdc_handle.h"
#include "usb_ch9.h"
#include "usb_rndis_core.h"
#include "usb_rndis_tx_pipeline.h"
#include "usb_ecm_core.h"
#include "lwip/etharp.h"
#include "lwip/ethip6.h"
#include "lwip/pbuf.h"
#include "lwip/prot/ethernet.h"
#include "lwip/prot/ip4.h"
#include "lwip/prot/tcp.h"
#include "lwip/snmp.h"
#include "lwip/stats.h"
#include "lwip/tcpip.h"
#include "netif/bridgeif.h"
#include "netif/ethernet.h"

#if U560_USB_RNDIS_TX_SG_ENABLE
#if !defined(USBD_CFG_USE_DESC)
#error "SG backend requires descriptor DMA"
#endif
#else
#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1) && defined(USBD_CFG_USE_DESC)
#error "RNDIS TX ISR pipeline requires buffer DMA (USBD_CFG_USE_DESC disabled)"
#endif
#endif

#if (U560_USB_RNDIS_MODE == U560_USB_RNDIS_MODE_STANDALONE)
#include "usb_rndis_dhcp_server.h"
#include "nat.h"
#endif

#define USB_RNDIS_IFNAME0            'u'
#define USB_RNDIS_IFNAME1            's'
#define USB_RNDIS_RX_TASK_STACK      2048U
#define USB_RNDIS_TX_TASK_STACK      2048U
#define USB_RNDIS_TASK_PRIO          (configMAX_PRIORITIES - 2)
#define USB_RNDIS_RX_QUEUE_LEN       128U
#define USB_RNDIS_TX_QUEUE_LEN       256U
#define USB_RNDIS_TX_TIMEOUT_MS      1000U
#define USB_RNDIS_TX_RECOVERY_POLL_MS 100U
#define USB_RNDIS_LINK_POLL_MS       100U
#define USB_RNDIS_TX_ACK_PRIORITY_MAX 4U
#define USB_RNDIS_TCP_ACK_PROBE_LEN  (SIZEOF_ETH_HDR + IP_HLEN_MAX + TCP_HLEN)
/* Bounded CPU work, independent of RX parser depth. Even minimal Ethernet
 * frames cannot fill a transfer before this many dequeue attempts. */
#define USB_RNDIS_TX_BUILD_WORK_MAX \
    (USB_RNDIS_TX_LOCAL_TRANSFER_BYTES / (RNDIS_HEADER_SIZE + SIZEOF_ETH_HDR) + 1U)
typedef struct {
    struct pbuf_custom pc;
    uni_netbuf *netbuf;
} usb_rndis_rx_cookie;

typedef char usb_rndis_rx_cookie_fits_in_uni_netbuf[
    (sizeof(usb_rndis_rx_cookie) <= UNI_NETBUF_COOKIE_SIZE) ? 1 : -1];

typedef struct {
    const uint8_t *buffer;
    uint16_t length;
} usb_rndis_rx_event;

#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1)
typedef struct {
    struct pbuf *owner;
    uni_netbuf *netbuf;
    const uint8_t *payload;
    uint32_t length;
    uint8_t ack_wakeup;
    uint8_t priority_ack;
} usb_rndis_tx_frame;

typedef usb_rndis_tx_slot usb_rndis_tx_aggregate;
#endif

#if (U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE == 1) || (U560_USB_RNDIS_TX_AGGR_ENABLE == 1)
typedef struct {
    uint8_t flow[12];
    uint32_t ackno;
} usb_rndis_tcp_ack_meta;
#endif

typedef struct {
    struct netif netif;
    struct netif *bridge_netif;
    QueueHandle_t rx_queue;
    QueueHandle_t tx_queue;
    SemaphoreHandle_t tx_done_sem;
    TaskHandle_t rx_task;
    TaskHandle_t tx_task;
    int started;
    int bridge_attached;
    volatile int usb_ready;
    volatile int host_connected;
    int link_state_applied;
    volatile uint32_t rx_submit_pkts;
    volatile uint32_t rx_submit_bytes;
    volatile uint32_t rx_queue_drop;
    volatile uint32_t rx_short_drop;
    volatile uint32_t rx_proto_drop;
    volatile uint32_t rx_alloc_fail;
    volatile uint32_t rx_input_err;
    volatile uint32_t rx_input_pkts;
    volatile uint32_t rx_input_bytes;
    volatile uint32_t rx_alloc_copy_pkts;
    volatile uint32_t rx_alloc_copy_total_ms;
    volatile uint32_t tx_enqueue_pkts;
    volatile uint32_t tx_enqueue_bytes;
    volatile uint32_t tx_queue_drop;
    volatile uint32_t tx_no_link_drop;
    volatile uint32_t tx_submit_fail;
    volatile uint32_t tx_submit_pkts;
    volatile uint32_t tx_submit_bytes;
    volatile uint32_t tx_complete;
    volatile uint32_t tx_complete_packets, tx_complete_short, tx_complete_ignored;
    volatile uint64_t tx_complete_bytes;
    uint32_t tx_inflight_payload;
    volatile uint32_t tx_inflight_length;
    volatile uint32_t tx_inflight_generation;
    volatile uint32_t tx_completed_generation;
    volatile uint8_t tx_dma_active;
    volatile uint8_t tx_dma_invalidated;
#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1)
    volatile uint32_t tx_submit_transfers;
    QueueHandle_t tx_frame_queue;
#if U560_USB_RNDIS_TX_ACK_QUEUE_ACTIVE
    QueueHandle_t tx_ack_queue;
    uint32_t tx_ack_streak;
    volatile uint32_t tx_ack_enqueued, tx_ack_dequeued, tx_ack_peak, tx_ack_dropped;
#endif
    usb_rndis_tx_frame tx_ack_pending_frame;
    usb_rndis_tcp_ack_meta tx_ack_pending_meta;
    /* Task-owned overflow frame: no requeue race with other producers. */
    usb_rndis_tx_frame tx_carry_frame;
    uni_packet_info_t *tx_carry_pkt;
    uint32_t tx_carry_epoch;
    uint8_t tx_carry_valid;
    volatile uint8_t tx_ack_pending_valid;
    volatile uint32_t tx_aggregate_packets;
    volatile uint32_t tx_pipeline_prefill;
    volatile uint32_t tx_pipeline_miss;
    usb_rndis_tx_pipeline tx_pipeline;
    uint8_t tx_pipeline_enabled;
    volatile uint32_t tx_isr_submits;
    volatile uint32_t tx_task_submits;
    volatile uint32_t tx_extend_builds;
    volatile uint32_t tx_ready_peak;
#if U560_NET_PATH_DIAG_ENABLE
    usb_rndis_tx_diag tx_diag;
#endif
#endif
#if (U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE == 1)
    uni_packet_info_t *tx_ack_pending;
    usb_rndis_tcp_ack_meta tx_ack_meta;
    volatile uint32_t tx_ack_coalesce_queued;
    volatile uint32_t tx_ack_coalesce_replaced;
#endif
    volatile uint32_t tx_timeout;
    volatile uint32_t tx_wait_total_ms;
#if U560_USB_RNDIS_TX_BATCH_PUBLISH_ACTIVE
    volatile uint32_t tx_batch_commits;
    volatile uint32_t tx_batch_staged;
    volatile uint32_t tx_batch_published;
    volatile uint32_t tx_batch_partial;
    volatile uint32_t tx_batch_waits;
    volatile uint32_t tx_batch_timeouts;
    volatile uint32_t tx_batch_dropped;
    volatile uint32_t tx_batch_queue_peak;
    volatile uint32_t tx_batch_max;
#endif
} usb_rndis_netif_ctx;

typedef struct bridgeif_port_private_mirror_s {
    void *bridge;
    struct netif *port_netif;
    u8_t port_num;
} usb_rndis_bridge_port_mirror_t;

typedef struct bridgeif_fdb_static_entry_mirror_s {
    u8_t used;
    bridgeif_portmask_t dst_ports;
    struct eth_addr addr;
} usb_rndis_bridge_fdb_static_entry_mirror_t;

typedef struct bridgeif_private_mirror_s {
    struct netif *netif;
    struct eth_addr ethaddr;
    u8_t max_ports;
    u8_t num_ports;
    usb_rndis_bridge_port_mirror_t *ports;
    u16_t max_fdbs_entries;
    usb_rndis_bridge_fdb_static_entry_mirror_t *fdbs;
    u16_t max_fdbd_entries;
    void *fdbd;
} usb_rndis_bridge_private_mirror_t;

static usb_rndis_netif_ctx g_usb_rndis_ctx;
extern volatile uint32_t ulPortInterruptNesting;

/* All three wake sources (new frames, completion, lifecycle) share this hint.
 * Queue contents and per-slot states remain authoritative if hints coalesce. */
static void usb_rndis_tx_wake(usb_rndis_netif_ctx *ctx, int from_isr)
{
#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1)
    if (ctx->tx_pipeline_enabled && ctx->tx_task != NULL) {
        if (from_isr) {
            BaseType_t woken = pdFALSE;
            vTaskNotifyGiveFromISR(ctx->tx_task, &woken);
            portYIELD_FROM_ISR(woken);
        } else {
            xTaskNotifyGive(ctx->tx_task);
        }
    }
#else
    (void)ctx;
    (void)from_isr;
#endif
}

static usb_rndis_drop_stats_snapshot g_usb_rndis_drops;

/* Failure paths only; the IRQ mask works for both task and USB ISR callers. */
static void usb_rndis_record_drop(usb_rndis_drop_reason reason, uint32_t count)
{
    UBaseType_t mask = taskENTER_CRITICAL_FROM_ISR();
    g_usb_rndis_drops.count[reason] += count;
    taskEXIT_CRITICAL_FROM_ISR(mask);
}

static usb_rndis_rx_zerocopy_stats_snapshot g_usb_rndis_zc_stats;
static usb_rndis_tx_path_stats_snapshot g_usb_rndis_tx_path_stats;
static usb_rndis_rx_small_stats_snapshot g_usb_rndis_rx_small_stats;
#if U560_USB_RNDIS_TX_BATCH_PUBLISH_ACTIVE
typedef struct {
    TaskHandle_t owner;
    uint32_t count;
    usb_rndis_tx_frame frames[U560_USB_RNDIS_TX_BATCH_MAX];
} usb_rndis_tx_batch;
static usb_rndis_tx_batch g_usb_rndis_tx_batch;
#endif

static void usb_rndis_input_task(void *arg);
static void usb_rndis_tx_task(void *arg);
static in_addr_t usb_rndis_load_ipv4_addr(const uint8_t *p);
static uint16_t usb_rndis_load_be16(const uint8_t *p);
static uint16_t usb_rndis_virtio_reuse_headroom(void);
static uint16_t usb_rndis_virtio_payload_offset(void);
static uni_packet_info_t *usb_rndis_alloc_virtio_ready_packet(uint32_t payload_len);
static int usb_rndis_should_try_virtio_main_alloc(usb_rndis_netif_ctx *ctx,
                                                  const uint8_t *payload,
                                                  uint32_t payload_len);
static int usb_rndis_is_bridge_local_control_frame(const usb_rndis_netif_ctx *ctx,
                                                   const uint8_t *payload,
                                                   uint32_t payload_len);
static int usb_rndis_is_bridge_eth_forward_safe(const usb_rndis_netif_ctx *ctx,
                                                const uint8_t *payload,
                                                uint32_t payload_len);
static err_t usb_rndis_linkoutput(struct netif *netif, struct pbuf *p);
static void usb_rndis_pbuf_free(struct pbuf *p);
static void usb_rndis_sync_link_state(usb_rndis_netif_ctx *ctx);
static void usb_rndis_payload_copy(void *dst, const void *src, uint32_t len);
static void usb_rndis_tx_cache_prepare(uni_netbuf *netbuf, uint32_t frame_len);
static void usb_rndis_tx_arm(usb_rndis_netif_ctx *ctx, uint32_t length, uint32_t payload);
static void usb_rndis_tx_drain_completion(usb_rndis_netif_ctx *ctx);
static void usb_rndis_tx_disarm(usb_rndis_netif_ctx *ctx);
static int usb_rndis_wait_tx_complete(usb_rndis_netif_ctx *ctx);
static uni_netbuf *usb_rndis_rx_netbuf_from_buffer(const uint8_t *buffer);
static void usb_rndis_rx_release_buffer(const uint8_t *buffer);
static void usb_rndis_rx_release_buffer_from_isr(const uint8_t *buffer);
static int usb_rndis_try_reuse_tx_netbuf(struct pbuf *p, uni_packet_info_t **pkt_out);
static int usb_rndis_try_fast_nat(usb_rndis_netif_ctx *ctx,
                                  uni_netbuf *netbuf,
                                  const uint8_t *payload,
                                  uint32_t payload_len);
static int usb_rndis_try_posted_lwip_zerocopy(usb_rndis_netif_ctx *ctx,
                                              uni_netbuf *netbuf,
                                              uint32_t payload_len);
#if (U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE == 1)
static int usb_rndis_extract_pure_tcp_ack(const struct pbuf *p,
                                          usb_rndis_tcp_ack_meta *meta);
static int usb_rndis_try_queue_latest_tcp_ack(usb_rndis_netif_ctx *ctx,
                                              uni_packet_info_t *pkt,
                                              const usb_rndis_tcp_ack_meta *meta);
static uni_packet_info_t *usb_rndis_take_latest_tcp_ack(usb_rndis_netif_ctx *ctx);
static int usb_rndis_tx_dequeue(usb_rndis_netif_ctx *ctx,
                                uni_packet_info_t **pkt_out,
                                uint32_t *ack_streak);
#endif


extern int prvIsFactoryMode(void);
static err_t usb_rndis_netif_init(struct netif *netif)
{
    if (netif == NULL) {
        return ERR_ARG;
    }

    netif->state = &g_usb_rndis_ctx;
    netif->name[0] = USB_RNDIS_IFNAME0;
    netif->name[1] = USB_RNDIS_IFNAME1;
    netif->hwaddr_len = ETHARP_HWADDR_LEN;
    memcpy(netif->hwaddr, usb_rndis_get_netif_mac_address(), ETHARP_HWADDR_LEN);
    netif->mtu = 1500U;
    netif->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP |
                   NETIF_FLAG_ETHERNET | NETIF_FLAG_LINK_UP | NETIF_FLAG_MLD6;
    netif->output = etharp_output;
    netif->output_ip6 = ethip6_output;
    netif->linkoutput = usb_rndis_linkoutput;
    return ERR_OK;
}

static int usb_rndis_host_connected_effective(void)
{
    /* ECM has no SET_ETHERNET_PACKET_FILTER handshake to gate on: treat the
     * host as connected as soon as the data endpoints are configured, so the
     * DHCP server can answer and the link can come up without waiting for the
     * host's class request. RNDIS still relies on OID_GEN_CURRENT_PACKET_FILTER. */
    if (u560_usb_net_is_ecm()) {
        return 1;
    }
    return (g_usb_rndis_ctx.host_connected != 0) ? 1 : 0;
}

static void usb_rndis_sync_link_state(usb_rndis_netif_ctx *ctx)
{
    int desired_link_up;
    struct Usb_DevData *usb_dev;

    if ((ctx == NULL) || (ctx->started == 0)) {
        return;
    }

    desired_link_up = ((ctx->usb_ready != 0) && (usb_rndis_host_connected_effective() != 0)) ? 1 : 0;
    if (1==prvIsFactoryMode())
    {
       desired_link_up = 0;
    }
    
    if (desired_link_up == ctx->link_state_applied) {
        return;
    }

    io_printf("usb rndis: link %s (usb_ready=%d host=%d,factory_mode=%d)\r\n",
              desired_link_up ? "UP" : "DOWN",
              ctx->usb_ready, ctx->host_connected, prvIsFactoryMode());

#if LWIP_TCPIP_CORE_LOCKING
    LOCK_TCPIP_CORE();
#endif
    if (desired_link_up != 0) {
        netif_set_link_up(&ctx->netif);
    } else {
        netif_set_link_down(&ctx->netif);
    }
#if LWIP_TCPIP_CORE_LOCKING
    UNLOCK_TCPIP_CORE();
#endif
    ctx->link_state_applied = desired_link_up;

    usb_dev = (struct Usb_DevData *)getUsbDevInstance();
    if (usb_dev != NULL) {
        if (u560_usb_net_is_ecm()) {
            usb_ecm_notify_network_connection(usb_dev->PrivateData, (uint8_t)desired_link_up);
        } else {
            usb_rndis_notify_connect_state(usb_dev->PrivateData, (uint8_t)desired_link_up);
        }
    }
}

static void usb_rndis_payload_copy(void *dst, const void *src, uint32_t len)
{
    uni_netbuf_cpu_read_range_len(src, len);
    (void)memcpy_burst16(dst, src, (size_t)len);
}

static uni_netbuf *usb_rndis_rx_netbuf_from_buffer(const uint8_t *buffer)
{
#if (U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE == 1)
    uni_packet_info_t *pkt;

    pkt = (uni_packet_info_t *)uni_netbuf_desc_from_data((uint8_t *)buffer);
    return (pkt != NULL) ? uni_netbuf_from_packet(pkt) : NULL;
#else
    (void)buffer;
    return NULL;
#endif
}

static void usb_rndis_rx_release_buffer(const uint8_t *buffer)
{
#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
    /* An aggregate owns the staging buffer until every contained frame is copied. */
    (void)buffer;
#elif (U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE == 1)
    uni_netbuf *netbuf = usb_rndis_rx_netbuf_from_buffer(buffer);
    if (netbuf != NULL) {
        g_usb_rndis_zc_stats.rx_zerocopy_release_count++;
        uni_netbuf_set_live_owner(netbuf, UNI_NETBUF_OWNER_USB);
        uni_netbuf_release(netbuf);
    }
#else
    (void)buffer;
#endif
}

static void usb_rndis_rx_release_buffer_from_isr(const uint8_t *buffer)
{
#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
    usb_rndis_release_rx_dma_buffer_from_isr((uint8_t *)buffer);
#elif (U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE == 1)
    uni_netbuf *netbuf = usb_rndis_rx_netbuf_from_buffer(buffer);
    if (netbuf != NULL) {
        g_usb_rndis_zc_stats.rx_zerocopy_release_count++;
        uni_netbuf_set_live_owner_from_isr(netbuf, UNI_NETBUF_OWNER_USB);
        uni_netbuf_release_from_isr(netbuf);
    }
#else
    (void)buffer;
#endif
}

static void usb_rndis_tx_cache_prepare(uni_netbuf *netbuf, uint32_t frame_len)
{
    uint8_t *data;

    if ((netbuf == NULL) || (frame_len == 0U) || (uni_netbuf_is_uncached(netbuf) != 0))
    {
        return;
    }

    data = uni_netbuf_data(netbuf);
    if (data != NULL)
    {
        (void)uni_netbuf_dma_clean_range(data, frame_len);
    }
}

static int usb_rndis_try_reuse_tx_netbuf(struct pbuf *p, uni_packet_info_t **pkt_out)
{
    uni_packet_info_t *pkt;
    uni_netbuf *netbuf;
    uint16_t required_headroom;

    if ((p == NULL) || (pkt_out == NULL))
    {
        return 0;
    }

    if ((p->next != NULL) || (p->len != p->tot_len) || ((p->flags & PBUF_FLAG_IS_CUSTOM) == 0U))
    {
        return 0;
    }

    pkt = (uni_packet_info_t *)uni_netbuf_desc_from_data((uint8_t *)p->payload);
    netbuf = uni_netbuf_from_packet(pkt);
    if (netbuf == NULL)
    {
        return 0;
    }

    /* Rescue ACK slots are AP-owned cached RAM, usable by USB DMA with the
     * existing TX cache clean. They need not be visible to CP: keep their
     * flag clear and retain the private slot instead of borrowing MAIN. */
    if ((((uni_netbuf_flags(netbuf) & UNI_NETBUF_F_DEVICE_VISIBLE) == 0U) &&
         (uni_netbuf_pool_type(netbuf) != UNI_NETBUF_POOL_ACK)) ||
        (uni_netbuf_data(netbuf) != (uint8_t *)p->payload) ||
        (uni_netbuf_data_len(netbuf) != p->tot_len))
    {
        return 0;
    }

    required_headroom = u560_usb_net_is_ecm() ? 0U : (uint16_t)sizeof(rndis_data_packet_t);
    if (uni_netbuf_headroom(netbuf) < required_headroom)
    {
        return 0;
    }

    /* The TX worker releases this reference after the async USB send completes. */
    uni_netbuf_retain(netbuf);
    *pkt_out = pkt;
    return 1;
}

#if (U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE == 1)
static int usb_rndis_extract_pure_tcp_ack(const struct pbuf *p,
                                          usb_rndis_tcp_ack_meta *meta)
{
    uint8_t probe[USB_RNDIS_TCP_ACK_PROBE_LEN];
    const uint8_t *eth;
    const uint8_t *ip;
    const uint8_t *tcp;
    uint16_t ip_hlen;
    uint16_t tcp_hlen;
    uint16_t ip_len;
    uint16_t ip_offset;
    u16_t copied;

    if ((p == NULL) || (meta == NULL) ||
        (p->tot_len < (SIZEOF_ETH_HDR + 20U + TCP_HLEN))) {
        return 0;
    }

    copied = pbuf_copy_partial(p, probe, sizeof(probe), 0U);
    if (copied < (SIZEOF_ETH_HDR + 20U + TCP_HLEN)) {
        return 0;
    }

    eth = probe + ETH_PAD_SIZE;
    if (usb_rndis_load_be16(eth + 12U) != 0x0800U) {
        return 0;
    }

    ip = probe + SIZEOF_ETH_HDR;
    ip_hlen = (uint16_t)((ip[0] & 0x0FU) * 4U);
    if (((ip[0] >> 4) != 4U) || (ip_hlen < 20U) ||
        (ip_hlen > IP_HLEN_MAX) ||
        (copied < (SIZEOF_ETH_HDR + ip_hlen + TCP_HLEN)) ||
        (ip[9] != 6U)) {
        return 0;
    }

    ip_len = usb_rndis_load_be16(ip + 2U);
    ip_offset = usb_rndis_load_be16(ip + 6U);
    if ((ip_len < (uint16_t)(ip_hlen + TCP_HLEN)) ||
        ((ip_offset & 0x3FFFU) != 0U) ||
        (p->tot_len < (uint16_t)(SIZEOF_ETH_HDR + ip_len))) {
        return 0;
    }

    tcp = ip + ip_hlen;
    tcp_hlen = (uint16_t)((tcp[12] >> 4) * 4U);
    if ((tcp_hlen < TCP_HLEN) || (tcp_hlen > TCP_HLEN + TCP_MAX_OPTION_BYTES) ||
        (tcp[13] != TCP_ACK) || (ip_len != (uint16_t)(ip_hlen + tcp_hlen))) {
        return 0;
    }

    memcpy(&meta->flow[0], ip + 12U, 8U);
    memcpy(&meta->flow[8], tcp, 4U);
    meta->ackno = ((uint32_t)tcp[8] << 24) |
                  ((uint32_t)tcp[9] << 16) |
                  ((uint32_t)tcp[10] << 8) |
                  (uint32_t)tcp[11];
    return 1;
}

static int usb_rndis_try_queue_latest_tcp_ack(usb_rndis_netif_ctx *ctx,
                                              uni_packet_info_t *pkt,
                                              const usb_rndis_tcp_ack_meta *meta)
{
    uni_packet_info_t *replaced = NULL;
    uni_packet_info_t *wake_pkt = NULL;
    int queued = 0;
    int wake_tx_task = 0;

    if ((ctx == NULL) || (pkt == NULL) || (meta == NULL)) {
        return 0;
    }

    taskENTER_CRITICAL();
    if (ctx->tx_ack_pending == NULL) {
        ctx->tx_ack_pending = pkt;
        ctx->tx_ack_meta = *meta;
        ctx->tx_ack_coalesce_queued++;
        queued = 1;
        wake_tx_task = 1;
    } else if ((memcmp(ctx->tx_ack_meta.flow, meta->flow,
                       sizeof(meta->flow)) == 0) &&
               ((int32_t)(meta->ackno - ctx->tx_ack_meta.ackno) > 0)) {
        replaced = ctx->tx_ack_pending;
        ctx->tx_ack_pending = pkt;
        ctx->tx_ack_meta = *meta;
        ctx->tx_ack_coalesce_queued++;
        ctx->tx_ack_coalesce_replaced++;
        queued = 1;
    }
    taskEXIT_CRITICAL();

    if (replaced != NULL) {
        uni_netbuf_release(uni_netbuf_from_packet(replaced));
    }

    /* A NULL queue entry only wakes the worker; it is never sent to USB. */
    if ((wake_tx_task != 0) && (ctx->tx_queue != NULL)) {
        (void)xQueueSend(ctx->tx_queue, &wake_pkt, 0U);
        usb_rndis_tx_wake(ctx, 0);
    }
    return queued;
}

static uni_packet_info_t *usb_rndis_take_latest_tcp_ack(usb_rndis_netif_ctx *ctx)
{
    uni_packet_info_t *pkt;

    if (ctx == NULL) {
        return NULL;
    }

    taskENTER_CRITICAL();
    pkt = ctx->tx_ack_pending;
    ctx->tx_ack_pending = NULL;
    taskEXIT_CRITICAL();
    return pkt;
}

static int usb_rndis_tx_dequeue(usb_rndis_netif_ctx *ctx,
                                uni_packet_info_t **pkt_out,
                                uint32_t *ack_streak)
{
    uni_packet_info_t *pkt;

    if ((ctx == NULL) || (pkt_out == NULL) || (ack_streak == NULL)) {
        return 0;
    }

    if (*ack_streak < USB_RNDIS_TX_ACK_PRIORITY_MAX) {
        pkt = usb_rndis_take_latest_tcp_ack(ctx);
        if (pkt != NULL) {
            *pkt_out = pkt;
            (*ack_streak)++;
            return 1;
        }
    }

    if (xQueueReceive(ctx->tx_queue, pkt_out, 0U) == pdPASS) {
        *ack_streak = 0U;
        return 1;
    }

    pkt = usb_rndis_take_latest_tcp_ack(ctx);
    if (pkt != NULL) {
        *pkt_out = pkt;
        (*ack_streak)++;
        return 1;
    }

    if (xQueueReceive(ctx->tx_queue, pkt_out, portMAX_DELAY) == pdPASS) {
        *ack_streak = 0U;
        return 1;
    }
    return 0;
}
#endif

#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1) && \
    (U560_USB_RNDIS_TX_PBUF_QUEUE_ENABLE == 1)
static void usb_rndis_tx_frame_release(usb_rndis_tx_frame *frame)
{
    if ((frame == NULL) || (frame->ack_wakeup != 0U))
    {
        return;
    }
    if (frame->owner != NULL)
    {
        pbuf_free(frame->owner);
    }
    else if (frame->netbuf != NULL)
    {
        uni_netbuf_release(frame->netbuf);
    }
}

static void usb_rndis_tx_frame_queue_destroy(usb_rndis_netif_ctx *ctx)
{
    usb_rndis_tx_frame frame;

    if (ctx == NULL)
    {
        return;
    }
#if U560_USB_RNDIS_TX_ACK_QUEUE_ACTIVE
    if (ctx->tx_ack_queue != NULL) {
        while (xQueueReceive(ctx->tx_ack_queue, &frame, 0U) == pdPASS)
            usb_rndis_tx_frame_release(&frame);
        vQueueDelete(ctx->tx_ack_queue);
        ctx->tx_ack_queue = NULL;
        ctx->tx_ack_streak = 0U;
    }
#endif
    if (ctx->tx_frame_queue == NULL) return;

    while (xQueueReceive(ctx->tx_frame_queue, &frame, 0U) == pdPASS)
    {
        usb_rndis_tx_frame_release(&frame);
    }
    taskENTER_CRITICAL();
    if (ctx->tx_ack_pending_valid != 0U)
    {
        frame = ctx->tx_ack_pending_frame;
        ctx->tx_ack_pending_valid = 0U;
        taskEXIT_CRITICAL();
        usb_rndis_tx_frame_release(&frame);
    }
    else
    {
        taskEXIT_CRITICAL();
    }
    vQueueDelete(ctx->tx_frame_queue);
    ctx->tx_frame_queue = NULL;
}

static err_t usb_rndis_prepare_tx_frame(struct pbuf *p, usb_rndis_tx_frame *frame)
{
    uni_packet_info_t *pkt;

    if ((p->payload == NULL) || (p->tot_len < SIZEOF_ETH_HDR) ||
        (p->tot_len > RNDIS_MAX_ETH_FRAME_SIZE))
    {
        usb_rndis_record_drop(USB_RNDIS_DROP_TX_PREPARE, 1U);
        return ERR_BUF;
    }

    frame->owner = NULL;
    frame->netbuf = NULL;
    frame->ack_wakeup = 0U;
    frame->priority_ack = 0U;
    /* Only retain immutable, owned unicast RX storage. Other callers may
     * reuse RAM payloads or restore pbuf headers as soon as we return. */
    if ((p->next == NULL) && (p->len == p->tot_len) &&
        ((p->flags & PBUF_FLAG_IS_CUSTOM) != 0U) &&
        ((p->type_internal == PBUF_ROM)
#if defined(ENABLE_U560_WIFI) && (ENABLE_U560_WIFI == 1) && (U560_USB_RNDIS_TX_WIFI_REF_ENABLE == 1)
         || (aic_wifi_rx_pbuf_is_owned(p) != 0U)
#endif
        ) &&
        ((((const uint8_t *)p->payload)[0] & 1U) == 0U))
    {
        pbuf_ref(p);
        frame->owner = p;
    }
    else
    {
        /* Keep the existing DMA-pool reuse/copy policy for other sources. */
        if (usb_rndis_try_reuse_tx_netbuf(p, &pkt) == 0)
        {
            pkt = uni_netbuf_packet_alloc_ex(NULL, p->tot_len,
                                             UNI_NETBUF_F_DEVICE_VISIBLE |
                                             UNI_NETBUF_F_PREFER_NORMAL,
                                             UNI_NETBUF_CLASS_FAST_FORWARD);
            if (pkt == NULL)
            {
                LINK_STATS_INC(link.memerr);
                LINK_STATS_INC(link.drop);
                usb_rndis_record_drop(USB_RNDIS_DROP_TX_POOL, 1U);
                return ERR_MEM;
            }
            {
                struct pbuf *q;
                for (q = p; q != NULL; q = q->next) uni_netbuf_cpu_read_range_len(q->payload, q->len);
            }
            if (pbuf_copy_partial(p, pkt->data_ptr, p->tot_len, 0U) != p->tot_len)
            {
                uni_netbuf_release(uni_netbuf_from_packet(pkt));
                usb_rndis_record_drop(USB_RNDIS_DROP_TX_PREPARE, 1U);
                return ERR_BUF;
            }
            uni_netbuf_note_tx_fallback_copy(p->tot_len);
        }
        frame->netbuf = uni_netbuf_from_packet(pkt);
        uni_netbuf_set_live_owner(frame->netbuf, UNI_NETBUF_OWNER_USB);
    }
    /* Snapshot the frame view; the bridge may subsequently move p->payload. */
    frame->payload = (frame->owner != NULL) ? (const uint8_t *)frame->owner->payload :
                                           uni_netbuf_data(frame->netbuf);
    frame->length = p->tot_len;
#if U560_USB_RNDIS_TX_ACK_QUEUE_ACTIVE
    if (g_usb_rndis_ctx.tx_ack_queue != NULL)
        frame->priority_ack = (uint8_t)u560_forward_is_ack(frame->payload, frame->length);
#endif
    return ERR_OK;
}

#if U560_USB_RNDIS_TX_ACK_QUEUE_ACTIVE
/* Ownership transfers only on success. Caller releases a rejected frame.
 * No wait and no ACK replacement: preserve duplicate/SACK/window updates. */
static int usb_rndis_tx_ack_enqueue(usb_rndis_netif_ctx *ctx,
                                   const usb_rndis_tx_frame *frame)
{
    int result;
    taskENTER_CRITICAL();
    result = xQueueSend(ctx->tx_ack_queue, frame, 0U);
    if (result == pdPASS) {
        uint32_t depth = uxQueueMessagesWaiting(ctx->tx_ack_queue);
        if (depth > ctx->tx_ack_peak) ctx->tx_ack_peak = depth;
        ctx->tx_ack_enqueued++;
        ctx->tx_enqueue_pkts++;
        ctx->tx_enqueue_bytes += frame->length;
    } else {
        ctx->tx_ack_dropped++;
        ctx->tx_queue_drop++;
    }
    taskEXIT_CRITICAL();
    if (result != pdPASS) usb_rndis_record_drop(USB_RNDIS_DROP_TX_QUEUE, 1U);
    return result;
}
#endif

#if U560_USB_RNDIS_TX_BATCH_PUBLISH_ACTIVE
int usb_rndis_tx_batch_begin(void)
{
    int active = 0;
    taskENTER_CRITICAL();
    if ((g_usb_rndis_ctx.started != 0) &&
        (g_usb_rndis_ctx.tx_frame_queue != NULL) &&
        (g_usb_rndis_tx_batch.owner == NULL)) {
        g_usb_rndis_tx_batch.owner = xTaskGetCurrentTaskHandle();
        g_usb_rndis_tx_batch.count = 0U;
        active = 1;
    }
    taskEXIT_CRITICAL();
    return active;
}

int usb_rndis_tx_batch_stage(struct netif *egress, struct pbuf *p, err_t *result)
{
    usb_rndis_netif_ctx *ctx = &g_usb_rndis_ctx;
    usb_rndis_tx_batch *batch = &g_usb_rndis_tx_batch;
    usb_rndis_tx_frame *frame;

    if ((egress != &ctx->netif) || (batch->owner == NULL) ||
        (batch->owner != xTaskGetCurrentTaskHandle())) {
        return 0;
    }
    /* A bounded virtio group has at most one fast-NAT output per RX frame.
     * Do not bypass an already staged group if its capacity is exhausted. */
    if (batch->count >= U560_USB_RNDIS_TX_BATCH_MAX) {
        *result = ERR_MEM;
        ctx->tx_batch_dropped++;
        usb_rndis_record_drop(USB_RNDIS_DROP_TX_QUEUE, 1U);
        LINK_STATS_INC(link.drop);
        return 1;
    }
    if ((ctx->usb_ready == 0) || (usb_rndis_host_connected_effective() == 0)) {
        ctx->tx_no_link_drop++;
        usb_rndis_record_drop(USB_RNDIS_DROP_TX_LINK, 1U);
        LINK_STATS_INC(link.drop);
        *result = ERR_IF;
        return 1;
    }
    frame = &batch->frames[batch->count];
    *result = usb_rndis_prepare_tx_frame(p, frame);
    if (*result == ERR_OK) {
        batch->count++;
        ctx->tx_batch_staged++;
        /* Ownership is independent of the caller's pbuf lifetime. Commit
         * publishes the ACK FIFO before it can block on the data FIFO. */
    }
    return 1;
}

#if U560_USB_RNDIS_TX_ACK_QUEUE_ACTIVE
static uint32_t usb_rndis_tx_batch_publish_acks(usb_rndis_netif_ctx *ctx,
                                               usb_rndis_tx_batch *batch)
{
    uint32_t data_count = 0U, published = 0U;
    for (uint32_t i = 0U; i < batch->count; ++i) {
        usb_rndis_tx_frame *frame = &batch->frames[i];
        if (frame->priority_ack && ctx->tx_ack_queue != NULL) {
            uint32_t length = frame->length;
            if (!ctx->usb_ready || !usb_rndis_host_connected_effective()) {
                ctx->tx_no_link_drop++;
                usb_rndis_record_drop(USB_RNDIS_DROP_TX_LINK, 1U);
            } else if (usb_rndis_tx_ack_enqueue(ctx, frame) == pdPASS) {
                ctx->tx_batch_published++;
                LINK_STATS_INC(link.xmit);
                snmp_add_ifoutoctets(&ctx->netif, length);
                published++;
                continue; /* Published owners may already have been released. */
            }
            usb_rndis_tx_frame_release(frame);
            ctx->tx_batch_dropped++;
            LINK_STATS_INC(link.drop);
        } else {
            /* Stable compaction preserves data FIFO order. */
            if (data_count != i) batch->frames[data_count] = *frame;
            data_count++;
        }
    }
    batch->count = data_count;
    return published;
}
#endif

void usb_rndis_tx_batch_commit(void)
{
    usb_rndis_netif_ctx *ctx = &g_usb_rndis_ctx;
    usb_rndis_tx_batch *batch = &g_usb_rndis_tx_batch;
    uint32_t index = 0U;
    uint32_t final_try = 0U;
    uint32_t sent;
    uint32_t ack_notify = 0U;
    uint32_t depth;
    TickType_t start;
    TickType_t budget = pdMS_TO_TICKS(U560_USB_RNDIS_TX_BATCH_WAIT_MS);
    TickType_t elapsed;

    if ((batch->owner == NULL) || (batch->owner != xTaskGetCurrentTaskHandle())) {
        return;
    }
    if (batch->count != 0U) {
        ctx->tx_batch_commits++;
        if (batch->count > ctx->tx_batch_max) {
            ctx->tx_batch_max = batch->count;
        }
    }
#if U560_USB_RNDIS_TX_ACK_QUEUE_ACTIVE
    ack_notify = usb_rndis_tx_batch_publish_acks(ctx, batch);
#endif
    start = xTaskGetTickCount();
    while (index < batch->count) {
        if ((ctx->usb_ready == 0) || (usb_rndis_host_connected_effective() == 0)) {
            ctx->tx_no_link_drop += batch->count - index;
            usb_rndis_record_drop(USB_RNDIS_DROP_TX_LINK, batch->count - index);
            break;
        }
        sent = 0U;
        /* Only queue copies and counters are inside this bounded window.
         * All frames were prepared already. USB interrupts remain enabled;
         * no other task producer/consumer can race the space check. */
        vTaskSuspendAll();
        while ((index < batch->count) &&
               (uxQueueSpacesAvailable(ctx->tx_frame_queue) != 0U)) {
            usb_rndis_tx_frame *frame = &batch->frames[index];
            if (xQueueSend(ctx->tx_frame_queue, frame, 0U) != pdPASS) {
                break;
            }
            ctx->tx_enqueue_pkts++;
            ctx->tx_enqueue_bytes += frame->length;
            index++;
            sent++;
        }
        depth = uxQueueMessagesWaiting(ctx->tx_frame_queue);
        if (depth > ctx->tx_batch_queue_peak) {
            ctx->tx_batch_queue_peak = depth;
        }
        ctx->tx_batch_published += sent;
        if ((sent != 0U) && (index < batch->count)) {
            ctx->tx_batch_partial++;
        }
        /* Publish both classes before one wake. Even a full data queue must
         * wake ACK service before the producer waits for data space. */
        if (sent != 0U || ack_notify != 0U) {
            usb_rndis_tx_wake(ctx, 0);
            ack_notify = 0U;
        }
        (void)xTaskResumeAll();
        /* Never touch published ownership: TX may have already released it.
         * Length metadata remains in producer storage for accounting. */
        for (uint32_t n = index - sent; n < index; n++) {
            LINK_STATS_INC(link.xmit);
            snmp_add_ifoutoctets(&ctx->netif, batch->frames[n].length);
        }
        if (index == batch->count) {
            break;
        }
        elapsed = (TickType_t)(xTaskGetTickCount() - start);
        if (final_try != 0U) {
            ctx->tx_batch_timeouts++;
            ctx->tx_queue_drop += batch->count - index;
            usb_rndis_record_drop(USB_RNDIS_DROP_TX_QUEUE, batch->count - index);
            break;
        }
        if (elapsed >= budget) {
            /* TX may have drained the queue while resume preempted us. Check
             * once more without waiting; never restart the batch budget. */
            final_try = 1U;
            continue;
        }
        ctx->tx_batch_waits++;
        /* Preserve the current prepared frame until space is available.
         * This blocks only outside lwIP/driver locks, against one total
         * budget for the group. TX/DMA can progress while RX is blocked. */
        if (xQueueSend(ctx->tx_frame_queue, &batch->frames[index],
                       budget - elapsed) != pdPASS) {
            /* Also rescue space that became available at the wait boundary. */
            final_try = 1U;
            continue;
        }
        ctx->tx_enqueue_pkts++;
        ctx->tx_enqueue_bytes += batch->frames[index].length;
        ctx->tx_batch_published++;
        usb_rndis_tx_wake(ctx, 0);
        LINK_STATS_INC(link.xmit);
        snmp_add_ifoutoctets(&ctx->netif, batch->frames[index].length);
        index++;
    }
    if (ack_notify != 0U) usb_rndis_tx_wake(ctx, 0); /* ACK-only or link changed. */
    while (index < batch->count) {
        usb_rndis_tx_frame_release(&batch->frames[index++]);
        ctx->tx_batch_dropped++;
        LINK_STATS_INC(link.drop);
    }
    batch->count = 0U;
    taskENTER_CRITICAL();
    batch->owner = NULL;
    taskEXIT_CRITICAL();
}
#endif

static err_t usb_rndis_enqueue_frame(struct netif *netif, struct pbuf *p)
{
    usb_rndis_netif_ctx *ctx = &g_usb_rndis_ctx;
    usb_rndis_tx_frame frame;
#if (U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE == 1)
    usb_rndis_tcp_ack_meta ack_meta;
    int is_pure_tcp_ack;
    usb_rndis_tx_frame replaced;
#endif

    err_t prepare_ret = usb_rndis_prepare_tx_frame(p, &frame);
    if (prepare_ret != ERR_OK) {
        return prepare_ret;
    }
#if U560_USB_RNDIS_TX_ACK_QUEUE_ACTIVE
    if (frame.priority_ack && ctx->tx_ack_queue != NULL) {
        if (usb_rndis_tx_ack_enqueue(ctx, &frame) != pdPASS) {
            usb_rndis_tx_frame_release(&frame);
            LINK_STATS_INC(link.drop);
            return ERR_MEM;
        }
        usb_rndis_tx_wake(ctx, 0);
        LINK_STATS_INC(link.xmit);
        snmp_add_ifoutoctets(netif, p->tot_len);
        return ERR_OK;
    }
#endif
#if (U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE == 1)
    is_pure_tcp_ack = usb_rndis_extract_pure_tcp_ack(p, &ack_meta);
    if (is_pure_tcp_ack != 0)
    {
        memset(&replaced, 0, sizeof(replaced));
        taskENTER_CRITICAL();
        if ((ctx->tx_ack_pending_valid != 0U) &&
            (memcmp(ctx->tx_ack_pending_meta.flow, ack_meta.flow,
                    sizeof(ack_meta.flow)) == 0) &&
            ((int32_t)(ack_meta.ackno - ctx->tx_ack_pending_meta.ackno) > 0))
        {
            replaced = ctx->tx_ack_pending_frame;
            ctx->tx_ack_pending_frame = frame;
            ctx->tx_ack_pending_meta = ack_meta;
            ctx->tx_ack_coalesce_replaced++;
            taskEXIT_CRITICAL();
            usb_rndis_tx_frame_release(&replaced);
            ctx->tx_ack_coalesce_queued++;
            LINK_STATS_INC(link.xmit);
            snmp_add_ifoutoctets(netif, frame.length);
            return ERR_OK;
        }
        if (ctx->tx_ack_pending_valid == 0U)
        {
            ctx->tx_ack_pending_frame = frame;
            ctx->tx_ack_pending_meta = ack_meta;
            ctx->tx_ack_pending_valid = 1U;
            taskEXIT_CRITICAL();
            frame.owner = NULL;
            frame.netbuf = NULL;
            frame.payload = NULL;
            frame.length = 0U;
            frame.ack_wakeup = 1U;
            if (xQueueSendToFront(ctx->tx_frame_queue, &frame, 0U) == pdPASS)
            {
                ctx->tx_ack_coalesce_queued++;
                usb_rndis_tx_wake(ctx, 0);
                LINK_STATS_INC(link.xmit);
                snmp_add_ifoutoctets(netif, p->tot_len);
                return ERR_OK;
            }
            taskENTER_CRITICAL();
            frame = ctx->tx_ack_pending_frame;
            ctx->tx_ack_pending_valid = 0U;
            taskEXIT_CRITICAL();
            usb_rndis_tx_frame_release(&frame);
            ctx->tx_queue_drop++;
            usb_rndis_record_drop(USB_RNDIS_DROP_TX_QUEUE, 1U);
            LINK_STATS_INC(link.drop);
            return ERR_MEM;
        }
        taskEXIT_CRITICAL();
    }
#endif
    if (xQueueSend(ctx->tx_frame_queue, &frame, 0U) != pdPASS)
    {
        ctx->tx_queue_drop++;
        usb_rndis_record_drop(USB_RNDIS_DROP_TX_QUEUE, 1U);
        usb_rndis_tx_frame_release(&frame);
        LINK_STATS_INC(link.drop);
        return ERR_MEM;
    }
    ctx->tx_enqueue_pkts++;
    ctx->tx_enqueue_bytes += frame.length;
    usb_rndis_tx_wake(ctx, 0);
    LINK_STATS_INC(link.xmit);
    snmp_add_ifoutoctets(netif, frame.length);
    return ERR_OK;
}
#endif

#if (U560_USB_RNDIS_TX_AGGR_ENABLE != 1) || \
    (U560_USB_RNDIS_TX_PBUF_QUEUE_ENABLE != 1)
static void usb_rndis_tx_frame_queue_destroy(usb_rndis_netif_ctx *ctx)
{
    (void)ctx;
}
#endif

static err_t usb_rndis_linkoutput(struct netif *netif, struct pbuf *p)
{
    uni_packet_info_t *pkt;
    struct pbuf *q;
    uint32_t offset;
#if (U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE == 1)
    usb_rndis_tcp_ack_meta ack_meta;
    int is_pure_tcp_ack = 0;
#endif

    if ((netif == NULL) || (p == NULL)) {
        return ERR_ARG;
    }

    if ((g_usb_rndis_ctx.usb_ready == 0) || (usb_rndis_host_connected_effective() == 0)) {
        g_usb_rndis_ctx.tx_no_link_drop++;
        usb_rndis_record_drop(USB_RNDIS_DROP_TX_LINK, 1U);
        LINK_STATS_INC(link.drop);
        return ERR_IF;
    }

    pkt = NULL;
#if (U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE == 1)
    is_pure_tcp_ack = usb_rndis_extract_pure_tcp_ack(p, &ack_meta);
#endif
#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1) && \
    (U560_USB_RNDIS_TX_PBUF_QUEUE_ENABLE == 1)
    if (g_usb_rndis_ctx.tx_frame_queue != NULL)
    {
        return usb_rndis_enqueue_frame(netif, p);
    }
#endif

    if (usb_rndis_try_reuse_tx_netbuf(p, &pkt) == 0) {
        pkt = uni_netbuf_packet_alloc_ex(NULL,
                                         p->tot_len,
                                         UNI_NETBUF_F_DEVICE_VISIBLE |
                                         UNI_NETBUF_F_PREFER_NORMAL,
                                         UNI_NETBUF_CLASS_FAST_FORWARD);
        if (pkt == NULL) {
            usb_rndis_record_drop(USB_RNDIS_DROP_TX_POOL, 1U);
            LINK_STATS_INC(link.memerr);
            LINK_STATS_INC(link.drop);
            return ERR_MEM;
        }

        uni_netbuf_note_tx_fallback_copy(p->tot_len);
        offset = 0U;
        for (q = p; q != NULL; q = q->next) {
            uni_netbuf_cpu_read_range_len(q->payload, q->len);
            memcpy(pkt->data_ptr + offset, q->payload, q->len);
            offset += q->len;
        }
    }

#if (U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE == 1)
    {
        if (is_pure_tcp_ack != 0) {
            uni_netbuf_set_live_owner(uni_netbuf_from_packet(pkt), UNI_NETBUF_OWNER_USB);
            if (usb_rndis_try_queue_latest_tcp_ack(&g_usb_rndis_ctx,
                                                   pkt, &ack_meta) != 0) {
                g_usb_rndis_ctx.tx_enqueue_pkts++;
                g_usb_rndis_ctx.tx_enqueue_bytes += p->tot_len;
                LINK_STATS_INC(link.xmit);
                snmp_add_ifoutoctets(netif, p->tot_len);
                return ERR_OK;
            }
        }
    }
#endif

    uni_netbuf_set_live_owner(uni_netbuf_from_packet(pkt), UNI_NETBUF_OWNER_USB);
    if (xQueueSend(g_usb_rndis_ctx.tx_queue, &pkt, 0U) != pdPASS) {
        g_usb_rndis_ctx.tx_queue_drop++;
        usb_rndis_record_drop(USB_RNDIS_DROP_TX_QUEUE, 1U);
        uni_netbuf_release(uni_netbuf_from_packet(pkt));
        LINK_STATS_INC(link.drop);
        return ERR_IF;
    }

    usb_rndis_tx_wake(&g_usb_rndis_ctx, 0);

    g_usb_rndis_ctx.tx_enqueue_pkts++;
    g_usb_rndis_ctx.tx_enqueue_bytes += p->tot_len;
    LINK_STATS_INC(link.xmit);
    snmp_add_ifoutoctets(netif, p->tot_len);
    return ERR_OK;
}

static int usb_rndis_try_fast_nat(usb_rndis_netif_ctx *ctx,
                                  uni_netbuf *netbuf,
                                  const uint8_t *payload,
                                  uint32_t payload_len)
{
    u560_fast_nat_result_t result;

    if ((ctx == NULL) || (netbuf == NULL) || (payload == NULL))
    {
        return 0;
    }

    result = u560_fast_nat_classify_and_forward(netbuf,
                                                payload,
                                                payload_len,
                                                &ctx->netif);
    if (result != U560_FAST_NAT_HIT)
    {
        return 0;
    }

    ctx->rx_input_pkts++;
    ctx->rx_input_bytes += payload_len;
    LINK_STATS_INC(link.recv);
    snmp_add_ifinoctets(&ctx->netif, payload_len);
    return 1;
}

static int usb_rndis_try_posted_lwip_zerocopy(usb_rndis_netif_ctx *ctx,
                                              uni_netbuf *netbuf,
                                              uint32_t payload_len)
{
    usb_rndis_rx_cookie *cookie;
    struct pbuf *p;
    err_t ret;

    if ((ctx == NULL) || (netbuf == NULL) || (payload_len == 0U))
    {
        return 0;
    }

    cookie = (usb_rndis_rx_cookie *)uni_netbuf_cookie_ptr(netbuf);
    memset(cookie, 0, sizeof(*cookie));
    cookie->netbuf = netbuf;
    cookie->pc.custom_free_function = usb_rndis_pbuf_free;

    p = pbuf_alloced_custom(PBUF_RAW,
                            (u16_t)payload_len,
                            PBUF_REF,
                            &cookie->pc,
                            uni_netbuf_data(netbuf),
                            (u16_t)uni_netbuf_data_capacity(netbuf));
    if (p == NULL)
    {
        return 0;
    }

    uni_netbuf_set_live_owner(netbuf, UNI_NETBUF_OWNER_LWIP);

    if (ctx->bridge_attached != 0)
    {
#if LWIP_TCPIP_CORE_LOCKING
        LOCK_TCPIP_CORE();
#endif
        ret = ctx->netif.input(p, &ctx->netif);
#if LWIP_TCPIP_CORE_LOCKING
        UNLOCK_TCPIP_CORE();
#endif
    }
    else
    {
#if LWIP_TCPIP_CORE_LOCKING
        LOCK_TCPIP_CORE();
        ret = ethernet_input(p, &ctx->netif);
        UNLOCK_TCPIP_CORE();
#else
        ret = ethernet_input(p, &ctx->netif);
#endif
    }
    if (ret != ERR_OK)
    {
        pbuf_free(p);
        ctx->rx_input_err++;
        usb_rndis_record_drop(USB_RNDIS_DROP_RX, 1U);
        LINK_STATS_INC(link.drop);
        return -1;
    }

    g_usb_rndis_zc_stats.rx_zerocopy_hits++;
    if (netbuf->refs <= 1U)
    {
        g_usb_rndis_zc_stats.rx_zerocopy_lwip_inline_hits++;
    }
    else
    {
        g_usb_rndis_zc_stats.rx_zerocopy_lwip_borrowed_hits++;
    }

    ctx->rx_input_pkts++;
    ctx->rx_input_bytes += payload_len;
    LINK_STATS_INC(link.recv);
    snmp_add_ifinoctets(&ctx->netif, payload_len);
    return 1;
}

static in_addr_t usb_rndis_load_ipv4_addr(const uint8_t *p)
{
    uint16_t word0;
    uint16_t word1;

    memcpy(&word0, p, sizeof(word0));
    memcpy(&word1, p + 2U, sizeof(word1));
    return (in_addr_t)(((uint32_t)word1 << 16) | word0);
}

static uint16_t usb_rndis_load_be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static uint16_t usb_rndis_virtio_reuse_headroom(void)
{
    virtio_net_device *virtio_dev;
    uint32_t headroom;

    virtio_dev = u560_5gnet_get_device();
    /*
     * The common front pad is added by usb_rndis_virtio_payload_offset().
     * Reserve only the extra virtio header space here, for either pool.
     */
    headroom = 0U;
    if (virtio_dev != NULL)
    {
        headroom += virtio_dev->hdr_len;
    }

    if (headroom > 0xFFFFU)
    {
        headroom = 0xFFFFU;
    }
    return (uint16_t)headroom;
}

static uint16_t usb_rndis_virtio_payload_offset(void)
{
    uint32_t payload_offset;

    payload_offset = (uint32_t)UNI_NETBUF_FRONT_PAD +
                     (uint32_t)usb_rndis_virtio_reuse_headroom();
    if (payload_offset > 0xFFFFU)
    {
        payload_offset = 0xFFFFU;
    }
    return (uint16_t)payload_offset;
}

static uint32_t usb_rndis_virtio_small_frame_max(void)
{
    uint32_t offset = usb_rndis_virtio_payload_offset();
    return offset < U560_VIRTIO_NETBUF_NORMAL_SLOT_SIZE ?
        U560_VIRTIO_NETBUF_NORMAL_SLOT_SIZE - offset : 0U;
}

static uni_packet_info_t *usb_rndis_alloc_virtio_ready_packet(uint32_t payload_len)
{
    uni_netbuf *netbuf;
    uint32_t min_len;
    uint16_t payload_offset;

    payload_offset = usb_rndis_virtio_payload_offset();
    if (payload_len == 0U || payload_len > 0xFFFFU) return NULL;
    /* virtio pads short Ethernet frames to 60 bytes before sending. */
    min_len = (uint32_t)payload_offset + (payload_len < 60U ? 60U : payload_len);
    /* Fit both the normal slot and virtio header up front. DEVICE_VISIBLE
     * and the exact payload offset let fast NAT retain this same normal
     * buffer through CP TX completion, without a second allocation/copy. */
    netbuf = uni_netbuf_alloc_ex(min_len,
                                UNI_NETBUF_F_DEVICE_VISIBLE | UNI_NETBUF_F_PREFER_NORMAL,
                                UNI_NETBUF_CLASS_FAST_FORWARD);
    if (netbuf == NULL)
    {
        return NULL;
    }

    if (min_len > uni_netbuf_storage_size(netbuf))
    {
        uni_netbuf_release(netbuf);
        return NULL;
    }

    uni_netbuf_reset(netbuf, payload_offset, (uint16_t)payload_len);
    return uni_netbuf_packet(netbuf);
}

static int usb_rndis_should_try_virtio_main_alloc(usb_rndis_netif_ctx *ctx,
                                                  const uint8_t *payload,
                                                  uint32_t payload_len)
{
    const uint8_t *ip;
    in_addr_t dst_ip;
    in_addr_t lan_ip = 0U;
    in_addr_t lan_mask = 0U;

    if ((ctx == NULL) || (payload == NULL) || (payload_len < 34U))
    {
        g_usb_rndis_tx_path_stats.skip_bad_ipv4++;
        return 0;
    }

    if ((payload[0] & 0x01U) != 0U)
    {
        g_usb_rndis_tx_path_stats.skip_l2_multicast++;
        return 0;
    }

    if ((payload[12] != 0x08U) || (payload[13] != 0x00U))
    {
        g_usb_rndis_tx_path_stats.skip_non_ipv4++;
        return 0;
    }

    ip = payload + 14U;
    if (((ip[0] >> 4) != 4U) || ((ip[0] & 0x0FU) < 5U))
    {
        g_usb_rndis_tx_path_stats.skip_bad_ipv4++;
        return 0;
    }

    if ((ip[16] >= 224U) || (ip[16] == 255U))
    {
        g_usb_rndis_tx_path_stats.skip_ip_multicast_or_broadcast++;
        return 0;
    }

    dst_ip = usb_rndis_load_ipv4_addr(ip + 16U);

#if LWIP_TCPIP_CORE_LOCKING
    LOCK_TCPIP_CORE();
#endif
    if (ctx->bridge_netif != NULL)
    {
        lan_ip = netif_ip4_addr(ctx->bridge_netif)->addr;
        lan_mask = netif_ip4_netmask(ctx->bridge_netif)->addr;
    }
#if LWIP_TCPIP_CORE_LOCKING
    UNLOCK_TCPIP_CORE();
#endif

    if ((lan_ip == 0U) || (lan_mask == 0U))
    {
        g_usb_rndis_tx_path_stats.skip_bridge_unknown++;
        return 0;
    }

    if (dst_ip == lan_ip)
    {
        g_usb_rndis_tx_path_stats.skip_lan_ip++;
        return 0;
    }

    if ((dst_ip & lan_mask) == (lan_ip & lan_mask))
    {
        g_usb_rndis_tx_path_stats.skip_lan_subnet++;
        return 0;
    }

    g_usb_rndis_tx_path_stats.wan_try_main_visible++;
    return 1;
}

static int usb_rndis_is_bridge_local_control_frame(const usb_rndis_netif_ctx *ctx,
                                                   const uint8_t *payload,
                                                   uint32_t payload_len)
{
    const uint8_t *ip;
    uint32_t l3_len;
    uint16_t ip_hlen;
    uint16_t ether_type;

    if ((ctx == NULL) || (ctx->bridge_netif == NULL) || (payload == NULL) ||
        (payload_len < 14U))
    {
        return 0;
    }

    ether_type = usb_rndis_load_be16(payload + 12U);
    if (ether_type == 0x0806U)
    {
        return 1;
    }

    if ((ether_type == 0x86DDU) && (payload_len >= (14U + 40U + 8U)))
    {
        const uint8_t *ip6 = payload + 14U;
        uint8_t next_header = ip6[6];

        if ((ip6[0] >> 4) != 6U)
        {
            return 0;
        }

        l3_len = 40U + (uint32_t)usb_rndis_load_be16(ip6 + 4U);
        if (payload_len < (14U + l3_len))
        {
            return 0;
        }

        if (next_header != 17U)
        {
            return 0;
        }

        return (usb_rndis_load_be16(ip6 + 40U) == 546U) &&
               (usb_rndis_load_be16(ip6 + 42U) == 547U);
    }

    if ((ether_type != 0x0800U) || (payload_len < (14U + 20U + 8U)))
    {
        return 0;
    }

    ip = payload + 14U;
    if ((ip[0] >> 4) != 4U)
    {
        return 0;
    }

    ip_hlen = (uint16_t)((ip[0] & 0x0FU) * 4U);
    if ((ip_hlen < 20U) || (payload_len < (14U + (uint32_t)ip_hlen + 8U)))
    {
        return 0;
    }

    l3_len = (uint32_t)usb_rndis_load_be16(ip + 2U);
    if ((l3_len < ((uint32_t)ip_hlen + 8U)) || (payload_len < (14U + l3_len)))
    {
        return 0;
    }

    if ((ip[9] != 17U) || ((usb_rndis_load_be16(ip + 6U) & 0x3FFFU) != 0U))
    {
        return 0;
    }

    return (usb_rndis_load_be16(ip + ip_hlen) == 68U) &&
           (usb_rndis_load_be16(ip + ip_hlen + 2U) == 67U);
}

static int usb_rndis_is_bridge_eth_forward_safe(const usb_rndis_netif_ctx *ctx,
                                                const uint8_t *payload,
                                                uint32_t payload_len)
{
    usb_rndis_bridge_private_mirror_t *br;
    struct eth_addr dst;
    bridgeif_portmask_t dstports;
    bridgeif_portmask_t eth_mask = 0;
    uint8_t i;

    if ((ctx == NULL) || (ctx->bridge_netif == NULL) || (ctx->bridge_netif->state == NULL) ||
        (payload == NULL) || (payload_len < 14U) || ((payload[0] & 1U) != 0U))
    {
        return 0;
    }

    br = (usb_rndis_bridge_private_mirror_t *)ctx->bridge_netif->state;
    memcpy(dst.addr, payload, sizeof(dst.addr));

    if (!memcmp(br->netif->hwaddr, dst.addr, sizeof(dst.addr)))
    {
        return 0;
    }

    for (i = 0U; i < br->num_ports; i++)
    {
        struct netif *portif = br->ports[i].port_netif;

        if (portif == NULL)
        {
            continue;
        }
        if (!memcmp(portif->hwaddr, dst.addr, sizeof(dst.addr)))
        {
            return 0;
        }
#if defined(ENABLE_U560_ETHERNET) && (ENABLE_U560_ETHERNET == 1)
        if (portif == &g_eth_netif)
        {
            eth_mask = (bridgeif_portmask_t)((bridgeif_portmask_t)1U << i);
        }
#endif
    }

    if (eth_mask == 0U)
    {
        return 0;
    }

    dstports = bridgeif_fdb_get_dst_ports(br->fdbd, &dst);
    if (dstports == BR_FLOOD)
    {
        return 0;
    }

    return dstports == eth_mask;
}

static uni_netbuf *usb_rndis_copy_payload(usb_rndis_netif_ctx *ctx,
                                          const uint8_t *payload,
                                          uint32_t payload_len)
{
    uni_packet_info_t *pkt;
    TickType_t alloc_copy_start_tick;
    TickType_t alloc_copy_ticks;
    int small;

    if ((ctx == NULL) || (payload == NULL) || (payload_len == 0U)) {
        return NULL;
    }

    alloc_copy_start_tick = xTaskGetTickCount();
    g_usb_rndis_tx_path_stats.fallback_copy_attempts++;
    pkt = NULL;
    small = payload_len <= usb_rndis_virtio_small_frame_max();
    if (small)
    {
        /* Classify size before WAN routing so IPv4/IPv6 ACKs and other small
         * ingress frames all prefer normal; only exhaustion borrows MAIN. */
        pkt = usb_rndis_alloc_virtio_ready_packet(payload_len);
        if (pkt == NULL)
            g_usb_rndis_rx_small_stats.alloc_failures++;
        else if (uni_netbuf_pool_type(uni_netbuf_from_packet(pkt)) == UNI_NETBUF_POOL_NORMAL)
            g_usb_rndis_rx_small_stats.normal_hits++;
        else
            g_usb_rndis_rx_small_stats.main_fallbacks++;
    }
    else if (usb_rndis_should_try_virtio_main_alloc(ctx, payload, payload_len) != 0)
    {
        pkt = usb_rndis_alloc_virtio_ready_packet(payload_len);
        if (pkt != NULL)
        {
            g_usb_rndis_tx_path_stats.wan_try_main_visible_hit++;
        }
        else
        {
            g_usb_rndis_tx_path_stats.wan_try_main_visible_fail++;
        }
    }
    if (pkt == NULL && !small)
    {
        pkt = uni_netbuf_packet_alloc_prefer_normal_ex(NULL,
                                                       payload_len,
                                                       0U,
                                                       UNI_NETBUF_CLASS_FAST_FORWARD);
    }
    if (pkt == NULL) {
        ctx->rx_alloc_fail++;
        usb_rndis_record_drop(USB_RNDIS_DROP_RX, 1U);
#if (U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE == 1)
        g_usb_rndis_zc_stats.rx_zerocopy_alloc_fail++;
#endif
        LINK_STATS_INC(link.memerr);
        LINK_STATS_INC(link.drop);
        return NULL;
    }
    usb_rndis_payload_copy(pkt->data_ptr, payload, payload_len);
    uni_netbuf_note_rx_fallback_copy(payload_len);
    alloc_copy_ticks = xTaskGetTickCount() - alloc_copy_start_tick;
    ctx->rx_alloc_copy_pkts++;
    ctx->rx_alloc_copy_total_ms += (uint32_t)alloc_copy_ticks * (uint32_t)portTICK_PERIOD_MS;

    return uni_netbuf_from_packet(pkt);
}

static void usb_rndis_deliver_copied_payload(usb_rndis_netif_ctx *ctx,
                                              uni_netbuf *netbuf,
                                              uint32_t payload_len)
{
    usb_rndis_rx_cookie *cookie;
    struct pbuf *p;
    err_t ret;

    if ((ctx == NULL) || (netbuf == NULL)) {
        return;
    }

    if (usb_rndis_try_fast_nat(ctx, netbuf, uni_netbuf_data(netbuf), payload_len) != 0) {
        return;
    }

#if U560_USB_RNDIS_RX_CP_BATCH_KICK_ENABLE
    /* Publish the fast-path tail before waiting for lwIP's core lock. */
    virtio_net_tx_kick_batch_flush(u560_5gnet_get_device());
#endif

    cookie = (usb_rndis_rx_cookie *)uni_netbuf_cookie_ptr(netbuf);
    memset(cookie, 0, sizeof(*cookie));
    cookie->netbuf = netbuf;
    cookie->pc.custom_free_function = usb_rndis_pbuf_free;

    p = pbuf_alloced_custom(PBUF_RAW,
                            (u16_t)payload_len,
                            PBUF_REF,
                            &cookie->pc,
                            uni_netbuf_data(netbuf),
                            (u16_t)uni_netbuf_data_capacity(netbuf));
    if (p == NULL) {
        uni_netbuf_release(netbuf);
        ctx->rx_alloc_fail++;
        usb_rndis_record_drop(USB_RNDIS_DROP_RX, 1U);
        LINK_STATS_INC(link.memerr);
        LINK_STATS_INC(link.drop);
        return;
    }

    uni_netbuf_set_live_owner(netbuf, UNI_NETBUF_OWNER_LWIP);

#if LWIP_TCPIP_CORE_LOCKING
    if (ctx->bridge_attached != 0) {
        LOCK_TCPIP_CORE();
        ret = ctx->netif.input(p, &ctx->netif);
        UNLOCK_TCPIP_CORE();
    } else {
        LOCK_TCPIP_CORE();
        ret = ethernet_input(p, &ctx->netif);
        UNLOCK_TCPIP_CORE();
    }
#else
    ret = ctx->netif.input(p, &ctx->netif);
#endif
    if (ret != ERR_OK) {
        pbuf_free(p);
        ctx->rx_input_err++;
        usb_rndis_record_drop(USB_RNDIS_DROP_RX, 1U);
        LINK_STATS_INC(link.drop);
        return;
    }

    ctx->rx_input_pkts++;
    ctx->rx_input_bytes += payload_len;
    LINK_STATS_INC(link.recv);
    snmp_add_ifinoctets(&ctx->netif, payload_len);
}

#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE != 1)
static void usb_rndis_deliver_payload(usb_rndis_netif_ctx *ctx,
                                      const uint8_t *owner_buffer,
                                      const uint8_t *payload,
                                      uint32_t payload_len)
{
    uni_netbuf *netbuf;

    if ((ctx == NULL) || (payload == NULL) || (payload_len == 0U)) {
        return;
    }

#if (U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE == 1)
    uint32_t payload_offset;
    int zc_deliver_result;

    netbuf = usb_rndis_rx_netbuf_from_buffer(owner_buffer);
    if (netbuf != NULL) {
        uint8_t *storage = uni_netbuf_storage(netbuf);

        if ((storage != NULL) &&
            ((uintptr_t)payload >= (uintptr_t)storage) &&
            (((uintptr_t)payload + (uintptr_t)payload_len) <=
             ((uintptr_t)storage + (uintptr_t)uni_netbuf_storage_size(netbuf)))) {
            uint32_t zc_free_slots;

            zc_free_slots = usb_rndis_rx_zerocopy_free_count();
            if (zc_free_slots <= U560_USB_RNDIS_RX_ZEROCOPY_MIN_FREE) {
                g_usb_rndis_zc_stats.rx_zerocopy_fallbacks++;
                g_usb_rndis_zc_stats.rx_zerocopy_pressure_fallbacks++;
                goto fallback_copy;
            }

            payload_offset = (uint32_t)((uintptr_t)payload - (uintptr_t)storage);
            uni_netbuf_reset(netbuf, (uint16_t)payload_offset, (uint16_t)payload_len);
            if (usb_rndis_try_fast_nat(ctx, netbuf, payload, payload_len) != 0) {
                g_usb_rndis_zc_stats.rx_zerocopy_hits++;
                return;
            }
            if ((ctx->bridge_attached != 0) &&
                (usb_rndis_is_bridge_local_control_frame(ctx,
                                                         payload,
                                                         payload_len) == 0) &&
                (usb_rndis_is_bridge_eth_forward_safe(ctx,
                                                      payload,
                                                      payload_len) == 0)) {
                g_usb_rndis_zc_stats.rx_zerocopy_fallbacks++;
                g_usb_rndis_zc_stats.rx_zerocopy_lwip_forced_fallbacks++;
                goto fallback_copy;
            }
            if (usb_rndis_is_bridge_eth_forward_safe(ctx, payload, payload_len) != 0) {
                g_usb_rndis_zc_stats.rx_zerocopy_bridge_eth_forward_hits++;
            }
            if (usb_rndis_is_bridge_local_control_frame(ctx, payload, payload_len) != 0) {
                g_usb_rndis_zc_stats.rx_zerocopy_bridge_local_control_hits++;
            }
            if (zc_free_slots <=
                (U560_USB_RNDIS_RX_ZEROCOPY_MIN_FREE +
                 U560_USB_RNDIS_RX_ZEROCOPY_LWIP_BORROW_BUDGET)) {
                g_usb_rndis_zc_stats.rx_zerocopy_fallbacks++;
                g_usb_rndis_zc_stats.rx_zerocopy_lwip_budget_fallbacks++;
                goto fallback_copy;
            }

            zc_deliver_result = usb_rndis_try_posted_lwip_zerocopy(ctx,
                                                                   netbuf,
                                                                   payload_len);
            if (zc_deliver_result != 0) {
                return;
            }
            g_usb_rndis_zc_stats.rx_zerocopy_fallbacks++;
        } else {
            g_usb_rndis_zc_stats.rx_zerocopy_fallbacks++;
        }
    } else {
        g_usb_rndis_zc_stats.rx_zerocopy_fallbacks++;
    }
fallback_copy:
#endif
    netbuf = usb_rndis_copy_payload(ctx, payload, payload_len);
    if (netbuf == NULL) {
        usb_rndis_rx_release_buffer(owner_buffer);
        return;
    }
    usb_rndis_rx_release_buffer(owner_buffer);
    usb_rndis_deliver_copied_payload(ctx, netbuf, payload_len);
}
#endif

static void usb_rndis_pbuf_free(struct pbuf *p)
{
    usb_rndis_rx_cookie *cookie = (usb_rndis_rx_cookie *)p;

    if (cookie->netbuf != NULL) {
        if (uni_netbuf_class_type(cookie->netbuf) == UNI_NETBUF_CLASS_RX_POSTED) {
            uni_netbuf_set_live_owner(cookie->netbuf, UNI_NETBUF_OWNER_USB);
        }
        uni_netbuf_release(cookie->netbuf);
    }
}

#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
static void usb_rndis_process_rx_aggr_event(usb_rndis_netif_ctx *ctx,
                                            const usb_rndis_rx_event *evt)
{
    struct {
        uni_netbuf *netbuf;
        uint32_t payload_len;
    } frames[RNDIS_MAX_TRANSFER_PACKETS];
    uint32_t frame_count = 0U;
    uint32_t i;
#if U560_USB_RNDIS_RX_CP_BATCH_KICK_ENABLE
    virtio_net_device *batch_dev;
    int batch_started;
#endif

    memset(frames, 0, sizeof(frames));
    if ((evt->buffer == NULL) ||
        (evt->length < (u560_usb_net_is_ecm() ? SIZEOF_ETH_HDR : sizeof(rndis_data_packet_t)))) {
        ctx->rx_short_drop++;
        usb_rndis_record_drop(USB_RNDIS_DROP_RX, 1U);
        LINK_STATS_INC(link.drop);
        goto release_and_deliver;
    }

    if (u560_usb_net_is_ecm()) {
        frames[0].netbuf = usb_rndis_copy_payload(ctx, evt->buffer, evt->length);
        frames[0].payload_len = evt->length;
        frame_count = 1U;
    } else {
        uint32_t cursor = 0U;

        while ((cursor + sizeof(rndis_data_packet_t)) <= evt->length) {
            const rndis_data_packet_t *hdr =
                (const rndis_data_packet_t *)(evt->buffer + cursor);
            uint32_t message_len = hdr->MessageLength;
            uint32_t next_cursor;
            uint32_t payload_offset;
            uint32_t payload_len;

            if ((hdr->MessageType != REMOTE_NDIS_PACKET_MSG) ||
                (message_len < sizeof(rndis_data_packet_t)) ||
                ((cursor + message_len) > evt->length)) {
                ctx->rx_proto_drop++;
                usb_rndis_record_drop(USB_RNDIS_DROP_RX, 1U);
                LINK_STATS_INC(link.drop);
                break;
            }

            payload_offset = cursor + hdr->DataOffset + 8U;
            payload_len = hdr->DataLength;
            if ((payload_offset > evt->length) ||
                (payload_len > (evt->length - payload_offset)) ||
                ((payload_offset + payload_len) > (cursor + message_len))) {
                ctx->rx_proto_drop++;
                usb_rndis_record_drop(USB_RNDIS_DROP_RX, 1U);
                LINK_STATS_INC(link.drop);
                break;
            }

            if (frame_count >= RNDIS_MAX_TRANSFER_PACKETS) {
                ctx->rx_proto_drop++;
                usb_rndis_record_drop(USB_RNDIS_DROP_RX, 1U);
                LINK_STATS_INC(link.drop);
                break;
            }
            frames[frame_count].netbuf =
                usb_rndis_copy_payload(ctx, evt->buffer + payload_offset, payload_len);
            frames[frame_count].payload_len = payload_len;
            frame_count++;

            next_cursor = cursor + ((message_len + 3U) & ~3U);
            if (next_cursor <= cursor) {
                break;
            }
            cursor = next_cursor;
        }
    }

release_and_deliver:
    /* All payloads are independent copies at this point. */
    usb_rndis_rx_release_buffer(evt->buffer);
    usb_rndis_release_rx_dma_buffer((uint8_t *)evt->buffer);
#if U560_USB_RNDIS_RX_CP_BATCH_KICK_ENABLE
    batch_dev = u560_5gnet_get_device();
    batch_started = virtio_net_tx_kick_batch_begin(batch_dev);
#endif
    for (i = 0U; i < frame_count; i++) {
        if (frames[i].netbuf != NULL) {
            usb_rndis_deliver_copied_payload(ctx, frames[i].netbuf,
                                              frames[i].payload_len);
        }
    }
#if U560_USB_RNDIS_RX_CP_BATCH_KICK_ENABLE
    if (batch_started) virtio_net_tx_kick_batch_end(batch_dev);
#endif
}
#endif

static void usb_rndis_process_rx_event(usb_rndis_netif_ctx *ctx,
                                       const usb_rndis_rx_event *evt)
{
#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
    usb_rndis_process_rx_aggr_event(ctx, evt);
    return;
#else
    if ((evt->buffer == NULL) ||
        (evt->length < (u560_usb_net_is_ecm() ? SIZEOF_ETH_HDR : sizeof(rndis_data_packet_t)))) {
        usb_rndis_rx_release_buffer(evt->buffer);
        ctx->rx_short_drop++;
        usb_rndis_record_drop(USB_RNDIS_DROP_RX, 1U);
#if (U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE == 1)
        g_usb_rndis_zc_stats.rx_zerocopy_short_drop++;
#endif
        LINK_STATS_INC(link.drop);
#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
        usb_rndis_release_rx_dma_buffer((uint8_t *)evt->buffer);
#endif
        return;
    }

    if (u560_usb_net_is_ecm()) {
        usb_rndis_deliver_payload(ctx, evt->buffer, evt->buffer, evt->length);
    } else {
        uint32_t cursor = 0U;

        while ((cursor + sizeof(rndis_data_packet_t)) <= evt->length) {
            const rndis_data_packet_t *hdr = (const rndis_data_packet_t *)(evt->buffer + cursor);
            uint32_t message_len = hdr->MessageLength;
            uint32_t next_cursor;
            uint32_t payload_offset;
            uint32_t payload_len;

            if ((hdr->MessageType != REMOTE_NDIS_PACKET_MSG) ||
                (message_len < sizeof(rndis_data_packet_t)) ||
                ((cursor + message_len) > evt->length)) {
                usb_rndis_rx_release_buffer(evt->buffer);
                ctx->rx_proto_drop++;
                usb_rndis_record_drop(USB_RNDIS_DROP_RX, 1U);
#if (U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE == 1)
                g_usb_rndis_zc_stats.rx_zerocopy_proto_drop++;
#endif
                LINK_STATS_INC(link.drop);
                break;
            }

            payload_offset = cursor + hdr->DataOffset + 8U;
            payload_len = hdr->DataLength;
            if ((payload_offset > evt->length) ||
                (payload_len > (evt->length - payload_offset)) ||
                ((payload_offset + payload_len) > (cursor + message_len))) {
                usb_rndis_rx_release_buffer(evt->buffer);
                ctx->rx_proto_drop++;
                usb_rndis_record_drop(USB_RNDIS_DROP_RX, 1U);
#if (U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE == 1)
                g_usb_rndis_zc_stats.rx_zerocopy_proto_drop++;
#endif
                LINK_STATS_INC(link.drop);
                break;
            }

            usb_rndis_deliver_payload(ctx,
                                      evt->buffer,
                                      evt->buffer + payload_offset,
                                      payload_len);
            next_cursor = cursor + ((message_len + 3U) & ~3U);
            if (next_cursor <= cursor) {
                break;
            }
            cursor = next_cursor;
        }
    }

#if (U560_USB_RNDIS_RX_AGGR_PERF_ENABLE == 1)
    /* A staging slot may be reused only after every aggregate frame is copied. */
    usb_rndis_release_rx_dma_buffer((uint8_t *)evt->buffer);
#endif
#endif
}

static void usb_rndis_input_task(void *arg)
{
    usb_rndis_netif_ctx *ctx = (usb_rndis_netif_ctx *)arg;

    while ((ctx != NULL) && (ctx->started != 0)) {
        usb_rndis_rx_event evt;
        uint32_t burst_count = 0U;

        usb_rndis_sync_link_state(ctx);
        if (xQueueReceive(ctx->rx_queue, &evt,
                          pdMS_TO_TICKS(USB_RNDIS_LINK_POLL_MS)) != pdPASS) {
            continue;
        }

        do {
            usb_rndis_process_rx_event(ctx, &evt);
            burst_count++;
        } while ((burst_count < U560_USB_RNDIS_RX_BURST_MAX) &&
                 (xQueueReceive(ctx->rx_queue, &evt, 0U) == pdPASS));
    }

    vTaskDelete(NULL);
}


static void usb_rndis_tx_arm(usb_rndis_netif_ctx *ctx, uint32_t length, uint32_t payload)
{
    taskENTER_CRITICAL();
    ctx->tx_inflight_generation++;
    if (ctx->tx_inflight_generation == 0U) {
        ctx->tx_inflight_generation = 1U;
    }
    ctx->tx_inflight_length = length;
    ctx->tx_inflight_payload = payload;
    ctx->tx_dma_active = 1U;
    ctx->tx_dma_invalidated = 0U;
    taskEXIT_CRITICAL();
}

static void usb_rndis_tx_drain_completion(usb_rndis_netif_ctx *ctx)
{
    if ((ctx != NULL) && (ctx->tx_done_sem != NULL)) {
        (void)xSemaphoreTake(ctx->tx_done_sem, 0U);
    }
}

static void usb_rndis_tx_disarm(usb_rndis_netif_ctx *ctx)
{
    taskENTER_CRITICAL();
    ctx->tx_dma_active = 0U;
    ctx->tx_inflight_length = 0U;
    taskEXIT_CRITICAL();
}

void u560_usb_rndis_netif_invalidate_tx(int from_isr)
{
    if (from_isr != 0) {
        UBaseType_t saved_mask = taskENTER_CRITICAL_FROM_ISR();
        g_usb_rndis_ctx.tx_dma_active = 0U;
        g_usb_rndis_ctx.tx_dma_invalidated = 1U;
        g_usb_rndis_ctx.tx_inflight_generation++;
#if U560_NET_PATH_DIAG_ENABLE && (U560_USB_RNDIS_TX_AGGR_ENABLE == 1)
        usb_rndis_tx_diag_cancel(&g_usb_rndis_ctx.tx_diag);
#endif
#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1)
        if (g_usb_rndis_ctx.tx_pipeline_enabled)
            usb_rndis_tx_pipeline_pause(&g_usb_rndis_ctx.tx_pipeline);
#endif
        taskEXIT_CRITICAL_FROM_ISR(saved_mask);
    } else {
        taskENTER_CRITICAL();
        g_usb_rndis_ctx.tx_dma_active = 0U;
        g_usb_rndis_ctx.tx_dma_invalidated = 1U;
        g_usb_rndis_ctx.tx_inflight_generation++;
#if U560_NET_PATH_DIAG_ENABLE && (U560_USB_RNDIS_TX_AGGR_ENABLE == 1)
        usb_rndis_tx_diag_cancel(&g_usb_rndis_ctx.tx_diag);
#endif
#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1)
        if (g_usb_rndis_ctx.tx_pipeline_enabled)
            usb_rndis_tx_pipeline_pause(&g_usb_rndis_ctx.tx_pipeline);
#endif
        taskEXIT_CRITICAL();
    }
}

/* Called by function reset/configure only after the DCD has stopped endpoints. */
void u560_usb_rndis_netif_tx_stopped(int from_isr)
{
    UBaseType_t mask = taskENTER_CRITICAL_FROM_ISR();
#if U560_NET_PATH_DIAG_ENABLE && (U560_USB_RNDIS_TX_AGGR_ENABLE == 1)
    usb_rndis_tx_diag_cancel(&g_usb_rndis_ctx.tx_diag);
#endif
#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1)
    if (g_usb_rndis_ctx.tx_pipeline_enabled)
        usb_rndis_tx_pipeline_stopped(&g_usb_rndis_ctx.tx_pipeline);
#endif
    g_usb_rndis_ctx.tx_dma_active = 0U;
    g_usb_rndis_ctx.tx_dma_invalidated = 1U;
    g_usb_rndis_ctx.tx_inflight_generation++;
    taskEXIT_CRITICAL_FROM_ISR(mask);
    usb_rndis_tx_wake(&g_usb_rndis_ctx, from_isr);
}

static int usb_rndis_wait_tx_complete(usb_rndis_netif_ctx *ctx)
{
    uint32_t generation;

    if ((ctx == NULL) || (ctx->tx_done_sem == NULL)) {
        return 0;
    }
    generation = ctx->tx_inflight_generation;
    if (xSemaphoreTake(ctx->tx_done_sem,
                       pdMS_TO_TICKS(USB_RNDIS_TX_TIMEOUT_MS)) != pdPASS) {
        ctx->tx_timeout++;
        usb_rndis_record_drop(USB_RNDIS_DROP_TX_TIMEOUT, 1U);
        return 0;
    }
    if (ctx->tx_completed_generation != generation) {
        return 0;
    }
    return 1;
}

static void usb_rndis_tx_wait_for_recovery(usb_rndis_netif_ctx *ctx)
{
    while (ctx->tx_dma_active != 0U) {
        if (ctx->usb_ready == 0) {
            usb_rndis_tx_disarm(ctx);
            break;
        }
        (void)usb_rndis_wait_tx_complete(ctx);
    }
}

#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1)
static void usb_rndis_tx_release_packets(uni_packet_info_t **pkts, uint32_t count)
{
    uint32_t i;

    for (i = 0U; (pkts != NULL) && (i < count); i++) {
        if (pkts[i] != NULL) {
            uni_netbuf *netbuf = uni_netbuf_from_packet(pkts[i]);
            if (netbuf != NULL) {
                uni_netbuf_release(netbuf);
            }
            pkts[i] = NULL;
        }
    }
}

/* Append only after the complete next message fits. The previous last header
 * is padded only on acceptance, so a size boundary needs no tail rollback. */
#if !U560_USB_RNDIS_TX_SG_ENABLE
static int usb_rndis_tx_append_copy(usb_rndis_tx_slot *slot,
                                    const uint8_t *payload, uint32_t length)
{
    uint32_t offset = (slot->length + 7U) & ~7U;
    uint32_t message_len = (uint32_t)sizeof(rndis_data_packet_t) + length;
    uint32_t limit = slot->transfer_limit;
    rndis_data_packet_t *hdr;
    if (!payload || length < SIZEOF_ETH_HDR || length > RNDIS_MAX_ETH_FRAME_SIZE) return -1;
    /* Reserve one termination byte, without unsigned subtraction underflow. */
    if (limit <= 1U || offset >= limit || message_len > limit - 1U - offset) return 0;
    if (slot->packet_count) {
        hdr = (rndis_data_packet_t *)(slot->buffer + slot->last_offset);
        hdr->MessageLength = offset - slot->last_offset;
        memset(slot->buffer + slot->length, 0, offset - slot->length);
    }
    hdr = (rndis_data_packet_t *)(slot->buffer + offset);
    memset(hdr, 0, sizeof(*hdr));
    hdr->MessageType = REMOTE_NDIS_PACKET_MSG;
    hdr->MessageLength = message_len;
    hdr->DataOffset = sizeof(*hdr) - 8U;
    hdr->DataLength = length;
    usb_rndis_payload_copy((uint8_t *)hdr + sizeof(*hdr), payload, length);
    slot->last_offset = offset;
    slot->length = offset + message_len;
    slot->payload_bytes += length;
    slot->packet_count++;
    return 1;
}

#else
static void usb_rndis_tx_release_netbuf(void *owner)
{
    uni_netbuf_release((uni_netbuf *)owner);
}
#if U560_USB_RNDIS_TX_PBUF_QUEUE_ENABLE
static void usb_rndis_tx_release_pbuf(void *owner)
{
    (void)pbuf_free((struct pbuf *)owner);
}
#endif
#endif

/* Carry is task-owned. Reset never frees it behind the builder; the task
 * drops the old epoch before taking any new-session frame. */
static void usb_rndis_tx_discard_stale_carry(usb_rndis_netif_ctx *ctx, uint32_t epoch)
{
    if (!ctx->tx_carry_valid || ctx->tx_carry_epoch == epoch) return;
#if (U560_USB_RNDIS_TX_PBUF_QUEUE_ENABLE == 1)
    if (ctx->tx_frame_queue != NULL) usb_rndis_tx_frame_release(&ctx->tx_carry_frame);
    else
#endif
        usb_rndis_tx_release_packets(&ctx->tx_carry_pkt, 1U);
    ctx->tx_carry_valid = 0U;
    ctx->tx_no_link_drop++;
    usb_rndis_record_drop(USB_RNDIS_DROP_TX_LINK, 1U);
}

#if (U560_USB_RNDIS_TX_PBUF_QUEUE_ENABLE == 1)
static int usb_rndis_tx_next_frame(usb_rndis_netif_ctx *ctx,
                                  usb_rndis_tx_frame *frame, TickType_t wait)
{
#if U560_USB_RNDIS_TX_ACK_QUEUE_ACTIVE
    if (ctx->tx_ack_queue != NULL) {
        if (ctx->tx_ack_streak < USB_RNDIS_TX_ACK_PRIORITY_MAX &&
            xQueueReceive(ctx->tx_ack_queue, frame, 0U) == pdPASS) {
            ctx->tx_ack_streak++;
            ctx->tx_ack_dequeued++;
            return pdPASS;
        }
        if (xQueueReceive(ctx->tx_frame_queue, frame, 0U) == pdPASS) {
            ctx->tx_ack_streak = 0U;
            return pdPASS;
        }
        if (xQueueReceive(ctx->tx_ack_queue, frame, 0U) == pdPASS) {
            ctx->tx_ack_streak = 1U;
            ctx->tx_ack_dequeued++;
            return pdPASS;
        }
        /* Pipeline waits on task notifications, never on the data FIFO:
         * an ACK-only enqueue must also be able to wake the worker. */
        return pdFAIL;
    }
#endif
    return xQueueReceive(ctx->tx_frame_queue, frame, wait);
}

static int usb_rndis_tx_aggregate_fill(usb_rndis_netif_ctx *ctx,
                                     usb_rndis_tx_aggregate *aggregate,
                                     TickType_t wait_ticks)
{
    usb_rndis_tx_frame frame;
    uint32_t initial_count = aggregate->packet_count;
    uint32_t work = USB_RNDIS_TX_BUILD_WORK_MAX;
    usb_rndis_tx_discard_stale_carry(ctx, aggregate->epoch);
    if (!initial_count)
        aggregate->transfer_limit = usb_rndis_tx_transfer_budget(rndis_get_host_max_transfer());
    if (!aggregate->transfer_limit) return 0;
    while (work-- != 0U) {
        int result;
        if (ctx->tx_carry_valid) {
            frame = ctx->tx_carry_frame;
            ctx->tx_carry_valid = 0U;
        } else if (usb_rndis_tx_next_frame(ctx, &frame,
                    aggregate->packet_count == 0U ? wait_ticks : 0U) != pdPASS) break;
        wait_ticks = 0U;
        if (frame.ack_wakeup) {
            taskENTER_CRITICAL();
            if (ctx->tx_ack_pending_valid) {
                frame = ctx->tx_ack_pending_frame;
                ctx->tx_ack_pending_valid = 0U;
            } else {
                taskEXIT_CRITICAL();
                continue;
            }
            taskEXIT_CRITICAL();
        }
        if (!ctx->usb_ready || !usb_rndis_host_connected_effective()) {
            ctx->tx_no_link_drop++;
            usb_rndis_record_drop(USB_RNDIS_DROP_TX_LINK, 1U);
            usb_rndis_tx_frame_release(&frame);
            continue;
        }
#if U560_USB_RNDIS_TX_SG_ENABLE
        result = usb_rndis_tx_sg_append(aggregate, frame.payload, frame.length,
            frame.owner ? (void *)frame.owner : (void *)frame.netbuf,
            frame.owner ? usb_rndis_tx_release_pbuf : usb_rndis_tx_release_netbuf);
#else
        result = usb_rndis_tx_append_copy(aggregate, frame.payload, frame.length);
#endif
        if (result == 0 && aggregate->packet_count) {
            aggregate->full = 1U;
            ctx->tx_carry_frame = frame;
            ctx->tx_carry_epoch = aggregate->epoch;
            ctx->tx_carry_valid = 1U;
            break;
        }
        if (result <= 0) {
            ctx->tx_submit_fail++;
            usb_rndis_record_drop(USB_RNDIS_DROP_TX_SUBMIT, 1U);
        }
#if U560_USB_RNDIS_TX_SG_ENABLE
        if (result != 1)
#endif
            usb_rndis_tx_frame_release(&frame);
    }
    return aggregate->packet_count > initial_count ? 1 : 0;
}
#endif

static int usb_rndis_tx_aggregate_build(usb_rndis_netif_ctx *ctx,
                                        usb_rndis_tx_aggregate *aggregate,
                                        TickType_t wait_ticks)
{
    uint32_t work = USB_RNDIS_TX_BUILD_WORK_MAX;
    uint32_t initial_count;
#if (U560_USB_RNDIS_TX_PBUF_QUEUE_ENABLE == 1)
    if (ctx && aggregate && ctx->tx_frame_queue)
        return usb_rndis_tx_aggregate_fill(ctx, aggregate, wait_ticks);
#endif
    if (!ctx || !aggregate) return -1;
    initial_count = aggregate->packet_count;
#if !U560_USB_RNDIS_TX_SG_ENABLE
    if (!aggregate->buffer) return -1;
#endif
    usb_rndis_tx_discard_stale_carry(ctx, aggregate->epoch);
    if (!initial_count)
        aggregate->transfer_limit = usb_rndis_tx_transfer_budget(rndis_get_host_max_transfer());
    if (!aggregate->transfer_limit) return 0;
    while (work-- != 0U) {
        uni_packet_info_t *pkt = NULL;
        uni_netbuf *netbuf;
        int result;
        if (ctx->tx_carry_valid) {
            pkt = ctx->tx_carry_pkt;
            ctx->tx_carry_pkt = NULL;
            ctx->tx_carry_valid = 0U;
        } else {
#if (U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE == 1)
            pkt = usb_rndis_take_latest_tcp_ack(ctx);
#endif
            if (!pkt && xQueueReceive(ctx->tx_queue, &pkt,
                    aggregate->packet_count == 0U ? wait_ticks : 0U) != pdPASS) break;
        }
        wait_ticks = 0U;
        if (!pkt) continue; /* ACK wake marker; next iteration consumes pending. */
        netbuf = uni_netbuf_from_packet(pkt);
        if (!ctx->usb_ready || !usb_rndis_host_connected_effective()) {
            ctx->tx_no_link_drop++;
            usb_rndis_record_drop(USB_RNDIS_DROP_TX_LINK, 1U);
            usb_rndis_tx_release_packets(&pkt, 1U);
            continue;
        }
#if U560_USB_RNDIS_TX_SG_ENABLE
        result = netbuf ? usb_rndis_tx_sg_append(aggregate,
            uni_netbuf_data(netbuf), uni_netbuf_data_len(netbuf),
            netbuf, usb_rndis_tx_release_netbuf) : -1;
#else
        result = netbuf ? usb_rndis_tx_append_copy(aggregate,
            uni_netbuf_data(netbuf), uni_netbuf_data_len(netbuf)) : -1;
#endif
        if (result == 0 && aggregate->packet_count) {
            aggregate->full = 1U;
            ctx->tx_carry_pkt = pkt;
            ctx->tx_carry_epoch = aggregate->epoch;
            ctx->tx_carry_valid = 1U;
            break;
        }
        if (result <= 0) {
            ctx->tx_submit_fail++;
            usb_rndis_record_drop(USB_RNDIS_DROP_TX_SUBMIT, 1U);
        }
#if U560_USB_RNDIS_TX_SG_ENABLE
        if (result != 1)
#endif
            usb_rndis_tx_release_packets(&pkt, 1U);
    }
    return aggregate->packet_count > initial_count ? 1 : 0;
}

/* Buffer DMA backend: failure returns before EPENA, success owns the exact
 * slot until its XFRC or a confirmed DCD stop. Called under the pipeline lock. */
static int usb_rndis_tx_pipeline_send(void *arg, const usb_rndis_tx_slot *slot)
{
    usb_rndis_netif_ctx *ctx = (usb_rndis_netif_ctx *)arg;
    struct Usb_DevData *dev = (struct Usb_DevData *)getUsbDevInstance();
    if (dev == NULL || dev->PrivateData == NULL) return -1;
    if (slot->send_len > slot->transfer_limit ||
        slot->send_len > usb_rndis_tx_transfer_budget(rndis_get_host_max_transfer())) return -1;
    __asm volatile("dsb sy" : : : "memory");
#if U560_USB_RNDIS_TX_SG_ENABLE
    if (usb_rndis_tx_sg_submit(dev->PrivateData, slot) != XST_SUCCESS) return -1;
#else
    if (EpBufferSend(dev->PrivateData, USB_RNDIS_IN_EP,
                     slot->buffer, slot->send_len) != XST_SUCCESS) return -1;
#endif
    ctx->tx_dma_active = 1U;
    ctx->tx_inflight_length = slot->send_len;
    ctx->tx_submit_transfers++;
    ctx->tx_aggregate_packets += slot->packet_count;
    ctx->tx_submit_pkts += slot->packet_count;
    ctx->tx_submit_bytes += slot->payload_bytes;
#if U560_NET_PATH_DIAG_ENABLE
    usb_rndis_tx_diag_submit(&ctx->tx_diag, __get_CNTPCT(), ctx->tx_pipeline.epoch);
#endif
    return 0;
}

static int usb_rndis_tx_kick_locked(usb_rndis_netif_ctx *ctx, uint32_t now, int from_isr)
{
    int result;
    if (!ctx->usb_ready || !usb_rndis_host_connected_effective() || usb_dc_faulted()) return 0;
    result = usb_rndis_tx_pipeline_kick(&ctx->tx_pipeline, now,
                                       usb_rndis_tx_pipeline_send, ctx);
    if (result > 0) {
        if (from_isr) ctx->tx_isr_submits++;
        else ctx->tx_task_submits++;
    }
    return result;
}

/* Task only. The trailing byte is included in the clean, and READY is not
 * visible until the clean has finished. No cached payload work occurs in ISR. */
static int usb_rndis_tx_prepare_slot(usb_rndis_tx_slot *slot, unsigned index)
{
#if U560_USB_RNDIS_TX_SG_ENABLE
    (void)index;
    return usb_rndis_tx_sg_seal(slot);
#else
    uint32_t length = slot->length;
    uint32_t current_limit = usb_rndis_tx_transfer_budget(rndis_get_host_max_transfer());
    if (!slot->packet_count || !length || length >= U560_USB_RNDIS_AGGR_BUF_SIZE ||
        length >= slot->transfer_limit || length >= current_limit) return -1;
    if ((length & 511U) == 0U) slot->buffer[length++] = 0U;
    slot->send_len = length;
    if (index >= U560_USB_RNDIS_AGGR_TX_BUF_COUNT)
        bsp_dcache_clean_range((uintptr_t)slot->buffer, length);
    __asm volatile("dsb sy" : : : "memory");
    return 0;
#endif
}

static void usb_rndis_tx_task_aggregate(usb_rndis_netif_ctx *ctx)
{
    usb_rndis_tx_pipeline *p = &ctx->tx_pipeline;
    int filling = -1;
#if U560_NET_PATH_DIAG_ENABLE
    uint64_t build_ticks = 0U;
#endif
    while (ctx->started) {
        TickType_t now;
        TickType_t wait_ticks;
        uint32_t epoch;
        unsigned i;
        int index;
        int kick;
        int fresh;
        int valid;
        taskENTER_CRITICAL();
        for (i = 0U; i < USB_RNDIS_TX_SLOT_COUNT; ++i) {
            usb_rndis_tx_slot *slot = &p->slots[i];
            if (slot->state == USB_TX_FAILED) {
                ctx->tx_submit_fail++;
                usb_rndis_record_drop(USB_RNDIS_DROP_TX_SUBMIT, slot->packet_count);
            } else if (slot->state == USB_TX_ABORTED) {
                ctx->tx_no_link_drop += slot->packet_count;
                usb_rndis_record_drop(USB_RNDIS_DROP_TX_LINK, slot->packet_count);
            } else if (slot->state != USB_TX_DONE) continue;
#if U560_USB_RNDIS_TX_SG_ENABLE
            /* Terminal slots cannot be acquired while owners retire. Never
             * run pbuf custom free callbacks with USB interrupts masked. */
            taskEXIT_CRITICAL();
            usb_rndis_tx_sg_retire(slot);
            taskENTER_CRITICAL();
#endif
            usb_rndis_tx_pipeline_recycle(p, i);
        }
        now = xTaskGetTickCount();
        if (usb_rndis_tx_pipeline_timeout(p, now, pdMS_TO_TICKS(USB_RNDIS_TX_TIMEOUT_MS))) {
            ctx->tx_timeout++;
            usb_rndis_record_drop(USB_RNDIS_DROP_TX_TIMEOUT, 1U);
        }
        kick = usb_rndis_tx_kick_locked(ctx, now, 0);
        fresh = filling < 0;
        index = filling;
        if (fresh)
            index = (ctx->usb_ready && usb_rndis_host_connected_effective()) ?
                usb_rndis_tx_pipeline_acquire(p) : -1;
        epoch = p->epoch;
        valid = index >= 0 && !p->halted && ctx->usb_ready &&
            usb_rndis_host_connected_effective() && p->slots[index].epoch == epoch;
        taskEXIT_CRITICAL();
        usb_rndis_tx_discard_stale_carry(ctx, epoch);
        if (index >= 0) {
            usb_rndis_tx_slot *slot = &p->slots[index];
#if U560_NET_PATH_DIAG_ENABLE
            if (fresh) build_ticks = 0U;
            uint64_t build_start = __get_CNTPCT();
#endif
            int built = 0;
            int prepared;
            int had_packets;
            if (valid) {
#if U560_USB_RNDIS_TX_SG_ENABLE
                built = fresh ? usb_rndis_tx_sg_begin(slot, (unsigned)index) : 0;
                if (built == 0)
#endif
                    built = usb_rndis_tx_aggregate_build(ctx, slot, 0U);
            }
#if U560_USB_RNDIS_TX_LATE_SEAL_ENABLE
            taskENTER_CRITICAL();
            /* Only the newest, unpublished slot remains writable. A carry
             * frame means this aggregate is full: publish it before consuming
             * that newer frame. Never reopen READY or modify ACTIVE data.
             * If completion raced with the build, seal now without a timer. */
            if (valid && built >= 0 && slot->packet_count && !slot->full &&
                slot->epoch == p->epoch && !p->halted && ctx->usb_ready &&
                usb_rndis_host_connected_effective() && p->active >= 0) {
                filling = index;
#if U560_NET_PATH_DIAG_ENABLE
                build_ticks += __get_CNTPCT() - build_start;
#endif
                taskEXIT_CRITICAL();
                if (built > 0) continue;
                goto wait_for_tx;
            }
            taskEXIT_CRITICAL();
#endif
            filling = -1;
            prepared = valid && built >= 0 && slot->packet_count ?
                usb_rndis_tx_prepare_slot(slot, (unsigned)index) : -1;
#if U560_NET_PATH_DIAG_ENABLE
            uint64_t build_elapsed = build_ticks + __get_CNTPCT() - build_start;
#endif
            taskENTER_CRITICAL();
#if U560_NET_PATH_DIAG_ENABLE
            if (slot->packet_count) usb_rndis_tx_diag_build(&ctx->tx_diag, build_elapsed);
#endif
            if (prepared == 0 && ctx->usb_ready &&
                usb_rndis_host_connected_effective() &&
                usb_rndis_tx_pipeline_publish(p, (unsigned)index) == 0) {
                ctx->tx_pipeline_prefill++;
#if !U560_USB_RNDIS_TX_SG_ENABLE
                if ((unsigned)index >= U560_USB_RNDIS_AGGR_TX_BUF_COUNT) ctx->tx_extend_builds++;
#endif
                if (p->count > ctx->tx_ready_peak) ctx->tx_ready_peak = p->count;
                (void)usb_rndis_tx_kick_locked(ctx, xTaskGetTickCount(), 0);
                taskEXIT_CRITICAL();
                continue; /* Fill the next free slot while DMA is running. */
            }
            had_packets = slot->packet_count != 0U;
            if (had_packets) {
                if (!valid || prepared == 0) {
                    ctx->tx_no_link_drop += slot->packet_count;
                    usb_rndis_record_drop(USB_RNDIS_DROP_TX_LINK, slot->packet_count);
                } else {
                    usb_rndis_record_drop(USB_RNDIS_DROP_TX_SUBMIT, slot->packet_count);
                }
            }
#if U560_USB_RNDIS_TX_SG_ENABLE
            taskEXIT_CRITICAL();
            usb_rndis_tx_sg_retire(slot);
            taskENTER_CRITICAL();
#endif
            usb_rndis_tx_pipeline_recycle(p, (unsigned)index);
            taskEXIT_CRITICAL();
            if (built != 0 || had_packets) continue;
        }
        if (kick < 0) continue; /* Consume failure and try remaining READY slots in task. */
#if U560_USB_RNDIS_TX_LATE_SEAL_ENABLE
wait_for_tx:
#endif
        taskENTER_CRITICAL();
        wait_ticks = portMAX_DELAY;
        if (p->active >= 0 && !p->halted) {
            TickType_t elapsed = xTaskGetTickCount() - p->slots[p->active].submitted_at;
            TickType_t timeout = pdMS_TO_TICKS(USB_RNDIS_TX_TIMEOUT_MS);
            wait_ticks = elapsed < timeout ? timeout - elapsed : 0U;
        }
        taskEXIT_CRITICAL();
        /* Never clear a hint between checking state and entering this wait. */
        (void)ulTaskNotifyTake(pdTRUE, wait_ticks);
    }
    /* A stop can leave an unpublished tail; it is still exclusively task-owned. */
    if (filling >= 0) {
        usb_rndis_tx_slot *slot = &p->slots[filling];
        ctx->tx_no_link_drop += slot->packet_count;
        usb_rndis_record_drop(USB_RNDIS_DROP_TX_LINK, slot->packet_count);
#if U560_USB_RNDIS_TX_SG_ENABLE
        usb_rndis_tx_sg_retire(slot);
#endif
        taskENTER_CRITICAL();
        usb_rndis_tx_pipeline_recycle(p, (unsigned)filling);
        taskEXIT_CRITICAL();
    }
}
#endif

static void usb_rndis_tx_task(void *arg)
{
    usb_rndis_netif_ctx *ctx = (usb_rndis_netif_ctx *)arg;
#if (U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE == 1)
    uint32_t ack_streak = 0U;
#endif

#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1)
    if ((ctx != NULL) && (u560_usb_net_is_ecm() == 0)) {
        usb_rndis_tx_task_aggregate(ctx);
        vTaskDelete(NULL);
        return;
    }
#endif

    while ((ctx != NULL) && (ctx->started != 0)) {
        uni_packet_info_t *pkt;
        uni_netbuf *netbuf;
        rndis_data_packet_t *hdr;
        TickType_t wait_start;
        TickType_t wait_ticks;
        uint32_t frame_len;
        uint32_t payload_len;
        struct Usb_DevData *usb_dev;
        void *usb_inst;

#if (U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE == 1)
        if (usb_rndis_tx_dequeue(ctx, &pkt, &ack_streak) == 0) {
            continue;
        }
#else
        if (xQueueReceive(ctx->tx_queue, &pkt, portMAX_DELAY) != pdPASS) {
            continue;
        }
#endif

        if (pkt == NULL) {
            continue;
        }

        netbuf = uni_netbuf_from_packet(pkt);
        if (netbuf == NULL) {
            continue;
        }

        if ((ctx->usb_ready == 0) || (usb_rndis_host_connected_effective() == 0)) {
            ctx->tx_no_link_drop++;
            usb_rndis_record_drop(USB_RNDIS_DROP_TX_LINK, 1U);
            uni_netbuf_release(netbuf);
            continue;
        }

        usb_dev = (struct Usb_DevData *)getUsbDevInstance();
        usb_inst = (usb_dev != NULL) ? usb_dev->PrivateData : NULL;
        payload_len = uni_netbuf_data_len(netbuf);
        if (u560_usb_net_is_ecm()) {
            frame_len = payload_len;
            usb_rndis_tx_cache_prepare(netbuf, frame_len);
            if (usb_inst == NULL) {
                ctx->tx_submit_fail++;
                usb_rndis_record_drop(USB_RNDIS_DROP_TX_SUBMIT, 1U);
                uni_netbuf_release(netbuf);
                continue;
            }
            usb_rndis_tx_drain_completion(ctx);
            usb_rndis_tx_arm(ctx, frame_len, payload_len);
            if (EpBufferSend(usb_inst, USB_RNDIS_IN_EP,
                             uni_netbuf_data(netbuf), frame_len) != XST_SUCCESS) {
                usb_rndis_tx_disarm(ctx);
                ctx->tx_submit_fail++;
                usb_rndis_record_drop(USB_RNDIS_DROP_TX_SUBMIT, 1U);
                uni_netbuf_release(netbuf);
                continue;
            }
        } else {
            hdr = (rndis_data_packet_t *)uni_netbuf_push(netbuf, sizeof(*hdr));
            if (hdr == NULL) {
                ctx->tx_submit_fail++;
                usb_rndis_record_drop(USB_RNDIS_DROP_TX_SUBMIT, 1U);
                uni_netbuf_release(netbuf);
                continue;
            }

            frame_len = uni_netbuf_data_len(netbuf);
            memset(hdr, 0, sizeof(*hdr));
            hdr->MessageType = REMOTE_NDIS_PACKET_MSG;
            hdr->MessageLength = frame_len;
            hdr->DataOffset = sizeof(*hdr) - 8U;
            hdr->DataLength = frame_len - sizeof(*hdr);

            usb_rndis_tx_cache_prepare(netbuf, frame_len);
            if (usb_inst == NULL) {
                ctx->tx_submit_fail++;
                usb_rndis_record_drop(USB_RNDIS_DROP_TX_SUBMIT, 1U);
                (void)uni_netbuf_pull(netbuf, sizeof(*hdr));
                uni_netbuf_release(netbuf);
                continue;
            }
            usb_rndis_tx_drain_completion(ctx);
            usb_rndis_tx_arm(ctx, frame_len, payload_len);
            if (EpBufferSend(usb_inst, USB_RNDIS_IN_EP,
                             uni_netbuf_data(netbuf), frame_len) != XST_SUCCESS) {
                usb_rndis_tx_disarm(ctx);
                ctx->tx_submit_fail++;
                usb_rndis_record_drop(USB_RNDIS_DROP_TX_SUBMIT, 1U);
                (void)uni_netbuf_pull(netbuf, sizeof(*hdr));
                uni_netbuf_release(netbuf);
                continue;
            }
        }
        ctx->tx_submit_pkts++;
        ctx->tx_submit_bytes += payload_len;
        wait_start = xTaskGetTickCount();
        if (usb_rndis_wait_tx_complete(ctx) == 0) {
            wait_ticks = xTaskGetTickCount() - wait_start;
            ctx->tx_wait_total_ms += (uint32_t)wait_ticks * (uint32_t)portTICK_PERIOD_MS;
            io_printf("usb rndis: tx timeout\r\n");
            usb_rndis_tx_wait_for_recovery(ctx);
        } else {
            wait_ticks = xTaskGetTickCount() - wait_start;
            ctx->tx_wait_total_ms += (uint32_t)wait_ticks * (uint32_t)portTICK_PERIOD_MS;
        }

        if (!u560_usb_net_is_ecm()) {
            (void)uni_netbuf_pull(netbuf, sizeof(*hdr));
        }
        uni_netbuf_release(netbuf);
    }

    vTaskDelete(NULL);
}

int u560_usb_rndis_netif_start(struct netif *bridge_netif)
{
    ip4_addr_t any_addr;

    if (!u560_usb_profile_uses_rndis()) {
        return 0;
    }

    if (g_usb_rndis_ctx.started != 0) {
        return 0;
    }

    if (uni_netbuf_init() != 0) {
        return -1;
    }

#if (U560_USB_RNDIS_RX_ZEROCOPY_ACTIVE == 1)
    if (usb_rndis_prepare_rx_buffers() != 0) {
        io_printf("usb rndis: rx zerocopy prepare failed\r\n");
        return -1;
    }
#endif

    memset(&g_usb_rndis_ctx, 0, sizeof(g_usb_rndis_ctx));

    /*
     * USB enumeration can finish before this deferred start runs (main() now
     * calls u560_usb_init() first and this runs from the boot continuation
     * task).  The memset above would discard usb_ready/host_connected that the
     * USB/RNDIS event path already set, which keeps the netif link down and
     * silently drops every outbound packet.  Re-seed both from the live USB
     * state; later events keep updating them as usual.
     */
    g_usb_rndis_ctx.usb_ready =
        (UsbHandleInfo.xUsbInitState == USB_INIT_DONE) ? 1 : 0;
    g_usb_rndis_ctx.host_connected =
        (RndisHandleInfo.packet_filter != 0U) ? 1 : 0;
    io_printf("usb rndis: start usb_ready=%d host_connected=%d\r\n",
              g_usb_rndis_ctx.usb_ready,
              g_usb_rndis_ctx.host_connected);

#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1)
    if (!u560_usb_net_is_ecm()) {
#if U560_USB_RNDIS_TX_SG_ENABLE
        taskENTER_CRITICAL();
        usb_rndis_tx_pipeline_init(&g_usb_rndis_ctx.tx_pipeline);
#else
        uint8_t *buffers[USB_RNDIS_TX_SLOT_COUNT];
        uint32_t i;
        for (i = 0U; i < USB_RNDIS_TX_SLOT_COUNT; ++i) buffers[i] = usb_rndis_tx_slot_buffer(i);
        taskENTER_CRITICAL();
        usb_rndis_tx_pipeline_init(&g_usb_rndis_ctx.tx_pipeline, buffers);
#endif
        g_usb_rndis_ctx.tx_pipeline_enabled = 1U;
        taskEXIT_CRITICAL();
    }
#endif
    g_usb_rndis_ctx.bridge_netif = bridge_netif;
    g_usb_rndis_ctx.rx_queue = xQueueCreate(USB_RNDIS_RX_QUEUE_LEN, sizeof(usb_rndis_rx_event));
    g_usb_rndis_ctx.tx_queue = xQueueCreate(USB_RNDIS_TX_QUEUE_LEN, sizeof(uni_packet_info_t *));
    g_usb_rndis_ctx.tx_done_sem = xSemaphoreCreateBinary();
    if ((g_usb_rndis_ctx.rx_queue == NULL) ||
        (g_usb_rndis_ctx.tx_queue == NULL) ||
        (g_usb_rndis_ctx.tx_done_sem == NULL)) {
        return -1;
    }

#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1) && \
    (U560_USB_RNDIS_TX_PBUF_QUEUE_ENABLE == 1)
    if (u560_usb_net_is_ecm() == 0)
    {
        g_usb_rndis_ctx.tx_frame_queue = xQueueCreate(U560_USB_RNDIS_TX_PBUF_QUEUE_LEN,
                                                     sizeof(usb_rndis_tx_frame));
#if U560_USB_RNDIS_TX_ACK_QUEUE_ACTIVE
        if (g_usb_rndis_ctx.tx_frame_queue != NULL)
            g_usb_rndis_ctx.tx_ack_queue = xQueueCreate(U560_USB_RNDIS_TX_ACK_QUEUE_LEN,
                                                       sizeof(usb_rndis_tx_frame));
#endif
        if (g_usb_rndis_ctx.tx_frame_queue == NULL
#if U560_USB_RNDIS_TX_ACK_QUEUE_ACTIVE
            || g_usb_rndis_ctx.tx_ack_queue == NULL
#endif
            )
        {
            usb_rndis_tx_frame_queue_destroy(&g_usb_rndis_ctx);
            vQueueDelete(g_usb_rndis_ctx.rx_queue);
            vQueueDelete(g_usb_rndis_ctx.tx_queue);
            vSemaphoreDelete(g_usb_rndis_ctx.tx_done_sem);
            g_usb_rndis_ctx.rx_queue = NULL;
            g_usb_rndis_ctx.tx_queue = NULL;
            g_usb_rndis_ctx.tx_done_sem = NULL;
            return -1;
        }
    }
#endif

    IP4_ADDR(&any_addr, 0, 0, 0, 0);

#if (U560_USB_RNDIS_MODE == U560_USB_RNDIS_MODE_STANDALONE)
    {
        ip4_addr_t ip, mask, gw;
        IP4_ADDR(&ip, 192, 168, 7, 1);
        IP4_ADDR(&mask, 255, 255, 255, 0);
        IP4_ADDR(&gw, 0, 0, 0, 0);

        if (netif_add(&g_usb_rndis_ctx.netif,
                      &ip, &mask, &gw,
                      NULL,
                      usb_rndis_netif_init,
                      tcpip_input) == NULL) {
            usb_rndis_tx_frame_queue_destroy(&g_usb_rndis_ctx);
            return -1;
        }
    }
#else
    if (netif_add(&g_usb_rndis_ctx.netif,
                  &any_addr,
                  &any_addr,
                  &any_addr,
                  NULL,
                  usb_rndis_netif_init,
                  tcpip_input) == NULL) {
            usb_rndis_tx_frame_queue_destroy(&g_usb_rndis_ctx);
            return -1;
    }
#endif

    netif_set_up(&g_usb_rndis_ctx.netif);
    netif_set_link_down(&g_usb_rndis_ctx.netif);
    (void)u560_netmgr_register_netif_ex(&g_usb_rndis_ctx.netif,
                                        U560_NETIF_KIND_USB_RNDIS,
                                        "usb-rndis",
                                        U560_NETIF_ROLE_LAN,
                                        0);

#if (U560_USB_RNDIS_MODE == U560_USB_RNDIS_MODE_STANDALONE)
    {
        int dhcp_ret = usb_rndis_dhcp_start(&g_usb_rndis_ctx.netif);
        if (dhcp_ret != 0) {
            io_printf("usb rndis: dhcp server start FAILED (%d)\r\n", dhcp_ret);
            usb_rndis_tx_frame_queue_destroy(&g_usb_rndis_ctx);
            return -1;
        }
    }
#endif

#if (U560_USB_RNDIS_MODE == U560_USB_RNDIS_MODE_STANDALONE)
    nat_enable(&g_usb_rndis_ctx.netif);
#else
    if ((bridge_netif != NULL) && (g_usb_rndis_ctx.bridge_attached == 0)) {
        bridgeif_add_port(bridge_netif, &g_usb_rndis_ctx.netif);
        g_usb_rndis_ctx.bridge_attached = 1;
    }
#endif

    g_usb_rndis_ctx.started = 1;
    if (xTaskCreate(usb_rndis_input_task,
                    "usb_rndis_rx",
                    USB_RNDIS_RX_TASK_STACK,
                    &g_usb_rndis_ctx,
                    USB_RNDIS_TASK_PRIO - 4,
                    &g_usb_rndis_ctx.rx_task) != pdPASS) {
        g_usb_rndis_ctx.started = 0;
        usb_rndis_tx_frame_queue_destroy(&g_usb_rndis_ctx);
        return -1;
    }

    if (xTaskCreate(usb_rndis_tx_task,
                    "usb_rndis_tx",
                    USB_RNDIS_TX_TASK_STACK,
                    &g_usb_rndis_ctx,
                    USB_RNDIS_TASK_PRIO - 2,
                    &g_usb_rndis_ctx.tx_task) != pdPASS) {
        g_usb_rndis_ctx.started = 0;
        vTaskDelete(g_usb_rndis_ctx.rx_task);
        g_usb_rndis_ctx.rx_task = NULL;
        usb_rndis_tx_frame_queue_destroy(&g_usb_rndis_ctx);
        return -1;
    }

#if (U560_USB_RNDIS_MODE == U560_USB_RNDIS_MODE_STANDALONE)
    io_printf("usb rndis: netif started as %c%c%d (standalone 192.168.7.1/24)\r\n",
              g_usb_rndis_ctx.netif.name[0],
              g_usb_rndis_ctx.netif.name[1],
              g_usb_rndis_ctx.netif.num);
#else
    io_printf("usb rndis: netif started as %c%c%d (bridge port)\r\n",
              g_usb_rndis_ctx.netif.name[0],
              g_usb_rndis_ctx.netif.name[1],
              g_usb_rndis_ctx.netif.num);
#endif
    return 0;
}

int u560_usb_rndis_netif_is_ready(void)
{
    return (g_usb_rndis_ctx.started != 0) ? 1 : 0;
}

int u560_usb_rndis_netif_is_usb_ready(void)
{
    return (g_usb_rndis_ctx.usb_ready != 0) ? 1 : 0;
}

void u560_usb_rndis_netif_set_usb_ready(int ready)
{
    int new_state = (ready != 0) ? 1 : 0;

    if (g_usb_rndis_ctx.usb_ready != new_state) {
        io_printf("usb rndis: usb_ready=%d\r\n", new_state);
    }
    g_usb_rndis_ctx.usb_ready = new_state;
    usb_rndis_tx_wake(&g_usb_rndis_ctx, ulPortInterruptNesting != 0U);
}

void u560_usb_rndis_netif_set_host_connected(int connected)
{
    int new_state = (connected != 0) ? 1 : 0;

    if (g_usb_rndis_ctx.host_connected != new_state) {
        io_printf("usb rndis: host_connected=%d\r\n", new_state);
    }
    g_usb_rndis_ctx.host_connected = new_state;
    usb_rndis_tx_wake(&g_usb_rndis_ctx, ulPortInterruptNesting != 0U);
}

int u560_usb_rndis_netif_is_host_connected(void)
{
    return (g_usb_rndis_ctx.host_connected != 0) ? 1 : 0;
}

int u560_usb_rndis_netif_rx_submit(const uint8_t *buffer, uint32_t length)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    usb_rndis_rx_event evt;
    uni_netbuf *netbuf;

    if ((g_usb_rndis_ctx.started == 0) || (g_usb_rndis_ctx.rx_queue == NULL)) {
        return -1;
    }

    g_usb_rndis_ctx.rx_submit_pkts++;
    g_usb_rndis_ctx.rx_submit_bytes += length;

    netbuf = usb_rndis_rx_netbuf_from_buffer(buffer);
    if (netbuf != NULL) {
        uni_netbuf_retain_from_isr(netbuf);
    }

    evt.buffer = buffer;
    evt.length = (uint16_t)length;
    if (xQueueSendFromISR(g_usb_rndis_ctx.rx_queue, &evt, &xHigherPriorityTaskWoken) == pdPASS) {
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
        return 0;
    } else {
        usb_rndis_rx_release_buffer_from_isr(buffer);
        g_usb_rndis_ctx.rx_queue_drop++;
        usb_rndis_record_drop(USB_RNDIS_DROP_RX, 1U);
    }
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    return -1;
}

void u560_usb_rndis_netif_tx_complete_from_isr(uint32_t requested_bytes,
                                                uint32_t bytes_txed)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    UBaseType_t saved_mask = taskENTER_CRITICAL_FROM_ISR();
#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1)
    if (g_usb_rndis_ctx.tx_pipeline_enabled) {
        int completed = usb_rndis_tx_pipeline_complete(&g_usb_rndis_ctx.tx_pipeline,
                                                       requested_bytes, bytes_txed);
        if (completed >= 0) {
            const usb_rndis_tx_slot *slot = &g_usb_rndis_ctx.tx_pipeline.slots[completed];
            if (slot->state == USB_TX_DONE) {
                g_usb_rndis_ctx.tx_complete_packets += slot->packet_count;
                g_usb_rndis_ctx.tx_complete_bytes += slot->payload_bytes;
            } else {
                g_usb_rndis_ctx.tx_complete_short++;
            }
            g_usb_rndis_ctx.tx_dma_active = 0U;
            g_usb_rndis_ctx.tx_complete++;
            if (!g_usb_rndis_ctx.tx_pipeline.count) g_usb_rndis_ctx.tx_pipeline_miss++;
#if U560_NET_PATH_DIAG_ENABLE
            {
                usb_rndis_netif_ctx *ctx = &g_usb_rndis_ctx;
                usb_rndis_tx_pipeline *p = &ctx->tx_pipeline;
                unsigned queued = 0U, filling = 0U, i;
                if (!p->count) {
                    QueueHandle_t queue = ctx->tx_frame_queue ? ctx->tx_frame_queue : ctx->tx_queue;
                    if (queue != NULL) queued = uxQueueMessagesWaitingFromISR(queue);
#if U560_USB_RNDIS_TX_ACK_QUEUE_ACTIVE
                    if (ctx->tx_ack_queue != NULL) queued += uxQueueMessagesWaitingFromISR(ctx->tx_ack_queue);
#endif
                    queued += ctx->tx_carry_valid || ctx->tx_ack_pending_valid;
#if (U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE == 1)
                    queued += ctx->tx_ack_pending != NULL;
#endif
                    for (i = 0U; i < USB_RNDIS_TX_SLOT_COUNT; ++i)
                        filling += p->slots[i].state == USB_TX_FILLING;
                }
                usb_rndis_tx_diag_complete(&ctx->tx_diag, __get_CNTPCT(), p->epoch,
                    p->count, p->halted || !ctx->usb_ready ||
                    !usb_rndis_host_connected_effective() || usb_dc_faulted() ||
                    requested_bytes != bytes_txed, queued, filling);
            }
#endif
            (void)usb_rndis_tx_kick_locked(&g_usb_rndis_ctx, xTaskGetTickCountFromISR(), 1);
            if (g_usb_rndis_ctx.tx_task != NULL)
                vTaskNotifyGiveFromISR(g_usb_rndis_ctx.tx_task, &xHigherPriorityTaskWoken);
        } else {
            g_usb_rndis_ctx.tx_complete_ignored++;
        }
        taskEXIT_CRITICAL_FROM_ISR(saved_mask);
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
        return;
    }
#endif

    if ((g_usb_rndis_ctx.tx_done_sem != NULL) &&
        (g_usb_rndis_ctx.tx_dma_active != 0U) &&
        (requested_bytes == g_usb_rndis_ctx.tx_inflight_length) &&
        (bytes_txed == requested_bytes)) {
        g_usb_rndis_ctx.tx_dma_active = 0U;
        g_usb_rndis_ctx.tx_completed_generation =
            g_usb_rndis_ctx.tx_inflight_generation;
        g_usb_rndis_ctx.tx_complete++;
        g_usb_rndis_ctx.tx_complete_packets++;
        g_usb_rndis_ctx.tx_complete_bytes += g_usb_rndis_ctx.tx_inflight_payload;
        xSemaphoreGiveFromISR(g_usb_rndis_ctx.tx_done_sem, &xHigherPriorityTaskWoken);
    } else if (g_usb_rndis_ctx.tx_dma_active &&
               requested_bytes == g_usb_rndis_ctx.tx_inflight_length &&
               bytes_txed < requested_bytes) {
        g_usb_rndis_ctx.tx_complete_short++;
    } else {
        g_usb_rndis_ctx.tx_complete_ignored++;
    }
    taskEXIT_CRITICAL_FROM_ISR(saved_mask);
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

void usb_rndis_get_rx_zerocopy_stats(usb_rndis_rx_zerocopy_stats_snapshot *snapshot)
{
    if (snapshot == NULL) {
        return;
    }

    snapshot->rx_submit_pkts = g_usb_rndis_ctx.rx_submit_pkts;
    snapshot->rx_submit_bytes = g_usb_rndis_ctx.rx_submit_bytes;
    snapshot->rx_zerocopy_hits = g_usb_rndis_zc_stats.rx_zerocopy_hits;
    snapshot->rx_zerocopy_lwip_inline_hits =
        g_usb_rndis_zc_stats.rx_zerocopy_lwip_inline_hits;
    snapshot->rx_zerocopy_lwip_borrowed_hits =
        g_usb_rndis_zc_stats.rx_zerocopy_lwip_borrowed_hits;
    snapshot->rx_zerocopy_fallbacks = g_usb_rndis_zc_stats.rx_zerocopy_fallbacks;
    snapshot->rx_zerocopy_pressure_fallbacks =
        g_usb_rndis_zc_stats.rx_zerocopy_pressure_fallbacks;
    snapshot->rx_zerocopy_lwip_forced_fallbacks =
        g_usb_rndis_zc_stats.rx_zerocopy_lwip_forced_fallbacks;
    snapshot->rx_zerocopy_lwip_budget_fallbacks =
        g_usb_rndis_zc_stats.rx_zerocopy_lwip_budget_fallbacks;
    snapshot->rx_zerocopy_bridge_eth_forward_hits =
        g_usb_rndis_zc_stats.rx_zerocopy_bridge_eth_forward_hits;
    snapshot->rx_zerocopy_bridge_local_control_hits =
        g_usb_rndis_zc_stats.rx_zerocopy_bridge_local_control_hits;
    snapshot->rx_zerocopy_release_count = g_usb_rndis_zc_stats.rx_zerocopy_release_count;
    snapshot->rx_zerocopy_short_drop = g_usb_rndis_zc_stats.rx_zerocopy_short_drop;
    snapshot->rx_zerocopy_proto_drop = g_usb_rndis_zc_stats.rx_zerocopy_proto_drop;
    snapshot->rx_zerocopy_alloc_fail = g_usb_rndis_zc_stats.rx_zerocopy_alloc_fail;
}

void usb_rndis_get_tx_path_stats(usb_rndis_tx_path_stats_snapshot *snapshot)
{
    if (snapshot == NULL) {
        return;
    }

    *snapshot = g_usb_rndis_tx_path_stats;
}

void usb_rndis_get_rx_small_stats(usb_rndis_rx_small_stats_snapshot *snapshot)
{
    if (snapshot == NULL) return;
    taskENTER_CRITICAL();
    *snapshot = g_usb_rndis_rx_small_stats;
    taskEXIT_CRITICAL();
    snapshot->frame_max = usb_rndis_virtio_small_frame_max();
}

void usb_rndis_get_drop_stats(usb_rndis_drop_stats_snapshot *snapshot)
{
    if (snapshot != NULL) {
        taskENTER_CRITICAL();
        *snapshot = g_usb_rndis_drops;
        taskEXIT_CRITICAL();
    }
}

void usb_rndis_get_tx_pipeline_stats(usb_rndis_tx_pipeline_stats *snapshot)
{
    if (snapshot == NULL) return;
    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->active = -1;
    taskENTER_CRITICAL();
    snapshot->submit_packets = g_usb_rndis_ctx.tx_submit_pkts;
    snapshot->submit_bytes = g_usb_rndis_ctx.tx_submit_bytes;
    snapshot->completions = g_usb_rndis_ctx.tx_complete;
    snapshot->complete_packets = g_usb_rndis_ctx.tx_complete_packets;
    snapshot->complete_bytes = g_usb_rndis_ctx.tx_complete_bytes;
    snapshot->complete_short = g_usb_rndis_ctx.tx_complete_short;
    snapshot->complete_ignored = g_usb_rndis_ctx.tx_complete_ignored;
    snapshot->link_ready = g_usb_rndis_ctx.started && g_usb_rndis_ctx.usb_ready &&
        usb_rndis_host_connected_effective() && !usb_dc_faulted();
    {
        QueueHandle_t queue = g_usb_rndis_ctx.tx_queue;
#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1)
        if (g_usb_rndis_ctx.tx_frame_queue != NULL) queue = g_usb_rndis_ctx.tx_frame_queue;
#endif
        if (queue != NULL) {
            snapshot->queue_depth = uxQueueMessagesWaiting(queue);
            snapshot->queue_capacity = snapshot->queue_depth + uxQueueSpacesAvailable(queue);
        }
    }
#if (U560_USB_RNDIS_TX_AGGR_ENABLE == 1)
    if (g_usb_rndis_ctx.tx_pipeline_enabled) {
        unsigned i;
        snapshot->enabled = 1U;
        snapshot->host_max_transfer = rndis_get_host_max_transfer();
        snapshot->transfer_budget = usb_rndis_tx_transfer_budget(snapshot->host_max_transfer);
        snapshot->late_seal = U560_USB_RNDIS_TX_LATE_SEAL_ENABLE;
#if U560_USB_RNDIS_TX_ACK_QUEUE_ACTIVE
        if (g_usb_rndis_ctx.tx_ack_queue != NULL) {
            snapshot->ack_capacity = U560_USB_RNDIS_TX_ACK_QUEUE_LEN;
            snapshot->ack_queued = uxQueueMessagesWaiting(g_usb_rndis_ctx.tx_ack_queue);
            snapshot->ack_peak = g_usb_rndis_ctx.tx_ack_peak;
            snapshot->ack_enqueued = g_usb_rndis_ctx.tx_ack_enqueued;
            snapshot->ack_dequeued = g_usb_rndis_ctx.tx_ack_dequeued;
            snapshot->ack_dropped = g_usb_rndis_ctx.tx_ack_dropped;
        }
#endif
        snapshot->task_submits = g_usb_rndis_ctx.tx_task_submits;
        snapshot->isr_submits = g_usb_rndis_ctx.tx_isr_submits;
        snapshot->extend_builds = g_usb_rndis_ctx.tx_extend_builds;
        snapshot->ready_peak = g_usb_rndis_ctx.tx_ready_peak;
        snapshot->ready = g_usb_rndis_ctx.tx_pipeline.count;
        snapshot->active = g_usb_rndis_ctx.tx_pipeline.active;
        snapshot->halted = g_usb_rndis_ctx.tx_pipeline.halted;
        snapshot->ready_miss = g_usb_rndis_ctx.tx_pipeline_miss;
        snapshot->submit_transfers = g_usb_rndis_ctx.tx_submit_transfers;
#if U560_USB_RNDIS_TX_BATCH_PUBLISH_ACTIVE
        snapshot->producer_batch_limit = U560_USB_RNDIS_TX_BATCH_MAX;
        snapshot->batch_commits = g_usb_rndis_ctx.tx_batch_commits;
        snapshot->batch_staged = g_usb_rndis_ctx.tx_batch_staged;
        snapshot->batch_published = g_usb_rndis_ctx.tx_batch_published;
        snapshot->batch_waits = g_usb_rndis_ctx.tx_batch_waits;
        snapshot->batch_timeouts = g_usb_rndis_ctx.tx_batch_timeouts;
        snapshot->batch_dropped = g_usb_rndis_ctx.tx_batch_dropped;
        snapshot->batch_queue_peak = g_usb_rndis_ctx.tx_batch_queue_peak;
        snapshot->batch_max = g_usb_rndis_ctx.tx_batch_max;
#endif
#if U560_NET_PATH_DIAG_ENABLE
        snapshot->diag_enabled = 1U;
        snapshot->counter_hz = __get_CNTFRQ();
        snapshot->diag = g_usb_rndis_ctx.tx_diag.stats;
#endif
        for (i = 0U; i < USB_RNDIS_TX_SLOT_COUNT; ++i)
            snapshot->busy += g_usb_rndis_ctx.tx_pipeline.slots[i].state != USB_TX_FREE;
    }
#endif
    taskEXIT_CRITICAL();
}
