#include "virtio_netif.h"

#include <string.h>

#include "basic_io.h"
#include "lwip/etharp.h"
#include "lwip/ethip6.h"
#include "lwip/pbuf.h"
#include "lwip/snmp.h"
#include "lwip/stats.h"
#include "lwip/sys.h"
#include "lwip/tcpip.h"
#include "netif/ethernet.h"
#include "u560_fast_nat.h"
#if defined(ENABLE_U560_WIFI) && (ENABLE_U560_WIFI == 1)
#include "netif_port.h"
#endif
#include "usb_rndis_netif.h"
#define VIRTIO_IFNAME0                  'v'
#define VIRTIO_IFNAME1                  'i'
#define NETIF_INPUT_TASK_STACK_SIZE     2048U
/* Forward at priority 10; the bounded RX producer runs three levels above. */
#define NETIF_INPUT_TASK_PRIORITY       (configMAX_PRIORITIES - 6)

#ifndef U560_USB_RNDIS_RX_ZEROCOPY_TRACE_ENABLE
#define U560_USB_RNDIS_RX_ZEROCOPY_TRACE_ENABLE 0
#endif

typedef struct {
    struct pbuf_custom pc;
    uni_netbuf *netbuf;
} virtio_rx_cookie;

typedef char virtio_rx_cookie_fits_in_uni_netbuf[
    (sizeof(virtio_rx_cookie) <= UNI_NETBUF_COOKIE_SIZE) ? 1 : -1];

static virtio_netif_zerocopy_stats_snapshot g_virtio_netif_zc_stats;
static virtio_netif_wifi_loss_stats g_virtio_netif_wifi_loss_stats;
static virtio_netif_ctx *g_virtio_netif_primary_ctx;
static struct netif *g_virtio_traffic_netif;
static virtio_netif_tx_hook_t g_virtio_netif_tx_hook;
static void *g_virtio_netif_tx_hook_arg;
static uint64_t g_virtio_traffic_tx_bytes;
static uint64_t g_virtio_traffic_rx_bytes;
static const uint8_t g_virtio_netif_fallback_peer_mac[6] = {
    0xbbU, 0xbbU, 0xbbU, 0xbbU, 0xbbU, 0xbbU
};

static uint32_t g_loss_sample_ms;
static uint32_t g_loss_last_idle;
static uint32_t g_loss_last_runtime;
static uint32_t g_loss_report_ms;
static uint8_t g_loss_runtime_ready;

#define VIRTIO_NETIF_LOSS_INC(member) \
    ((void)__atomic_fetch_add(&g_virtio_netif_wifi_loss_stats.member, 1U, __ATOMIC_RELAXED))
#define VIRTIO_NETIF_LOSS_ADD(member, value) \
    ((void)__atomic_fetch_add(&g_virtio_netif_wifi_loss_stats.member, (value), __ATOMIC_RELAXED))

static void virtio_netif_note_not_visible_netbuf(const uni_netbuf *netbuf);
static err_t virtio_netif_linkoutput(struct netif *netif, struct pbuf *p);
static void virtio_netif_pbuf_free(struct pbuf *p);
static void virtio_netif_forward_task(void *arg);
static uni_netbuf *virtio_netif_try_reuse_netbuf(const struct pbuf *p, uint16_t hdr_len);
static void virtio_netif_trace_reuse_netbuf(const uni_netbuf *netbuf,
                                            uint16_t hdr_len,
                                            uint32_t total_len);
static void virtio_netif_invoke_tx_hook(struct netif *netif,
                                        const uint8_t *frame,
                                        uint16_t frame_len);

static void virtio_netif_loss_init(void)
{
    memset(&g_virtio_netif_wifi_loss_stats, 0, sizeof(g_virtio_netif_wifi_loss_stats));
    g_virtio_netif_wifi_loss_stats.idle_min_permille = 1000U;
    g_loss_report_ms = 0U;
}

#if defined(ENABLE_U560_WIFI) && (ENABLE_U560_WIFI == 1)
static void virtio_netif_loss_snapshot(virtio_netif_wifi_loss_stats *snapshot)
{
#define VIRTIO_NETIF_LOSS_TAKE(member) do { \
    snapshot->member = __atomic_exchange_n(&g_virtio_netif_wifi_loss_stats.member, \
                                           0U, __ATOMIC_RELAXED); \
} while (0)
    VIRTIO_NETIF_LOSS_TAKE(q1_wifi_no_desc_try);
    VIRTIO_NETIF_LOSS_TAKE(q1_wifi_no_desc_drop);
    VIRTIO_NETIF_LOSS_TAKE(q1_wifi_alloc_drop);
    VIRTIO_NETIF_LOSS_TAKE(q1_wifi_submit_drop);
    VIRTIO_NETIF_LOSS_TAKE(q1_wifi_rate_drop);
    VIRTIO_NETIF_LOSS_TAKE(wifi_rx_packets);
    VIRTIO_NETIF_LOSS_TAKE(wifi_rx_mem_drop);
    VIRTIO_NETIF_LOSS_TAKE(wifi_rx_other_drop);
    VIRTIO_NETIF_LOSS_TAKE(wifi_dl_packets);
    VIRTIO_NETIF_LOSS_TAKE(wifi_dl_pool_drop);
    VIRTIO_NETIF_LOSS_TAKE(wifi_dl_other_drop);
    VIRTIO_NETIF_LOSS_TAKE(wifi_dl_flow_drop[0]);
    VIRTIO_NETIF_LOSS_TAKE(wifi_dl_flow_drop[1]);
    VIRTIO_NETIF_LOSS_TAKE(wifi_txbuf_timeout);
    VIRTIO_NETIF_LOSS_TAKE(sdio_credit_timeout);
    VIRTIO_NETIF_LOSS_TAKE(sdio_credit_frames);
#undef VIRTIO_NETIF_LOSS_TAKE
    taskENTER_CRITICAL();
    snapshot->idle_min_permille = g_virtio_netif_wifi_loss_stats.idle_min_permille;
    g_virtio_netif_wifi_loss_stats.idle_min_permille = 1000U;
    taskEXIT_CRITICAL();
}

static int virtio_netif_loss_has_drop(const virtio_netif_wifi_loss_stats *wifi)
{
    return (wifi->wifi_rx_mem_drop + wifi->wifi_rx_other_drop +
            wifi->q1_wifi_alloc_drop + wifi->q1_wifi_submit_drop +
            wifi->q1_wifi_rate_drop + wifi->wifi_dl_flow_drop[0] +
            wifi->wifi_dl_flow_drop[1] + wifi->wifi_dl_pool_drop +
            wifi->wifi_dl_other_drop + wifi->wifi_txbuf_timeout) != 0U;
}

void virtio_netif_wifi_loss_poll(void)
{
    virtio_netif_ctx *ctx = g_virtio_netif_primary_ctx;
    virtio_netif_wifi_loss_stats wifi;
    uni_netbuf_pool_stats_snapshot main_stats, normal_stats;
    uint32_t now, main_min, normal_min, q0_min, q1_min, txbuf_min;
    uint32_t forward_peak[2], ul_drop, dl_drop, dl_packets, rate1000;

    if ((ctx == NULL) || !ctx->running)
        return;
    now = sys_now();
    if ((uint32_t)(now - g_loss_report_ms) < 10000U)
        return;
    g_loss_report_ms = now;

    uni_netbuf_get_pool_stats(&main_stats, &normal_stats);
    uni_netbuf_get_window_low(&main_min, &normal_min);
    virtio_net_get_window_low(ctx->virtio_dev, &q0_min, &q1_min);
    txbuf_min = net_buf_tx_window_min();
    virtio_netif_loss_snapshot(&wifi);
    taskENTER_CRITICAL();
    forward_peak[0] = ctx->forward.window_peak[0];
    forward_peak[1] = ctx->forward.window_peak[1];
    ctx->forward.window_peak[0] = ctx->forward.count_by_class[0];
    ctx->forward.window_peak[1] = ctx->forward.count_by_class[1];
    taskEXIT_CRITICAL();

    if (!virtio_netif_loss_has_drop(&wifi))
        return;
    ul_drop = wifi.wifi_rx_mem_drop + wifi.wifi_rx_other_drop +
              wifi.q1_wifi_alloc_drop + wifi.q1_wifi_submit_drop +
              wifi.q1_wifi_rate_drop;
    if (ul_drop != 0U)
    {
        rate1000 = (wifi.wifi_rx_packets != 0U) ?
                   (uint32_t)(((uint64_t)ul_drop * 100000U) / wifi.wifi_rx_packets) : 0U;
        io_printf("wifi-loss 10s UL: in=%lu drop=%lu rate=%lu.%03lu%% mem=%lu rx=%lu q1_alloc=%lu sub=%lu limit=%lu no_desc_try=%lu no_desc=%lu idle_min=%lu.%lu%% main_free_min=%lu/%lu normal_free_min=%lu/%lu desc_free_min=%lu/%u\r\n",
                  (unsigned long)wifi.wifi_rx_packets, (unsigned long)ul_drop,
                  (unsigned long)(rate1000 / 1000U), (unsigned long)(rate1000 % 1000U),
                  (unsigned long)wifi.wifi_rx_mem_drop, (unsigned long)wifi.wifi_rx_other_drop,
                  (unsigned long)wifi.q1_wifi_alloc_drop, (unsigned long)wifi.q1_wifi_submit_drop,
                  (unsigned long)wifi.q1_wifi_rate_drop, (unsigned long)wifi.q1_wifi_no_desc_try,
                  (unsigned long)wifi.q1_wifi_no_desc_drop,
                  (unsigned long)(wifi.idle_min_permille / 10U),
                  (unsigned long)(wifi.idle_min_permille % 10U),
                  (unsigned long)main_min, (unsigned long)main_stats.total,
                  (unsigned long)normal_min, (unsigned long)normal_stats.total,
                  (unsigned long)q1_min, (unsigned int)ctx->virtio_dev->tx_queue.num);
    }

    dl_drop = wifi.wifi_dl_flow_drop[0] + wifi.wifi_dl_flow_drop[1] +
              wifi.wifi_dl_pool_drop + wifi.wifi_dl_other_drop +
              wifi.wifi_txbuf_timeout;
    if (dl_drop != 0U)
    {
        dl_packets = wifi.wifi_dl_packets + wifi.wifi_dl_flow_drop[0] +
                     wifi.wifi_dl_flow_drop[1] + wifi.wifi_dl_pool_drop +
                     wifi.wifi_dl_other_drop;
        rate1000 = (dl_packets != 0U) ?
                   (uint32_t)(((uint64_t)dl_drop * 100000U) / dl_packets) : 0U;
        io_printf("wifi-loss 10s DL: in=%lu drop=%lu rate=%lu.%03lu%% swq=%lu/%lu main=%lu other=%lu txbuf=%lu credit=%lu/%lu idle_min=%lu.%lu%% main_free_min=%lu/%lu normal_free_min=%lu/%lu q0_avail_min=%lu/%u fwd_peak=%lu/%lu/%u txbuf_free_min=%lu/%lu\r\n",
                  (unsigned long)dl_packets, (unsigned long)dl_drop,
                  (unsigned long)(rate1000 / 1000U), (unsigned long)(rate1000 % 1000U),
                  (unsigned long)wifi.wifi_dl_flow_drop[0], (unsigned long)wifi.wifi_dl_flow_drop[1],
                  (unsigned long)wifi.wifi_dl_pool_drop, (unsigned long)wifi.wifi_dl_other_drop,
                  (unsigned long)wifi.wifi_txbuf_timeout, (unsigned long)wifi.sdio_credit_timeout,
                  (unsigned long)wifi.sdio_credit_frames,
                  (unsigned long)(wifi.idle_min_permille / 10U),
                  (unsigned long)(wifi.idle_min_permille % 10U),
                  (unsigned long)main_min, (unsigned long)main_stats.total,
                  (unsigned long)normal_min, (unsigned long)normal_stats.total,
                  (unsigned long)q0_min, VIRTIO_NET_RX_BUFFERS,
                  (unsigned long)forward_peak[0], (unsigned long)forward_peak[1],
                  U560_NET_FORWARD_QUEUE_LEN,
                  (unsigned long)txbuf_min,
                  (unsigned long)net_buf_tx_total_count());
    }
}

#endif

static void virtio_netif_note_wifi_q1_no_desc(int dropped)
{
    VIRTIO_NETIF_LOSS_INC(q1_wifi_no_desc_try);
    if (dropped != 0)
        VIRTIO_NETIF_LOSS_INC(q1_wifi_no_desc_drop);
}

static void virtio_netif_idle_sample(uint32_t now)
{
    if ((uint32_t)(now - g_loss_sample_ms) < 1000U) return;
    g_loss_sample_ms = now;

#if (configGENERATE_RUN_TIME_STATS == 1)
    {
        uint32_t runtime = portGET_RUN_TIME_COUNTER_VALUE();
        uint32_t idle = ulTaskGetIdleRunTimeCounterEx();
        uint32_t runtime_delta = runtime - g_loss_last_runtime;

        if (g_loss_runtime_ready && (runtime_delta != 0U))
        {
            uint32_t idle_permille = (uint32_t)(((uint64_t)(idle - g_loss_last_idle) * 1000U) /
                                                runtime_delta);
            taskENTER_CRITICAL();
            if (idle_permille < g_virtio_netif_wifi_loss_stats.idle_min_permille)
                g_virtio_netif_wifi_loss_stats.idle_min_permille = idle_permille;
            taskEXIT_CRITICAL();
        }
        g_loss_last_runtime = runtime;
        g_loss_last_idle = idle;
        g_loss_runtime_ready = 1U;
    }
#endif
}

static void virtio_netif_note_wifi_dl_other_drop(void)
{
    VIRTIO_NETIF_LOSS_INC(wifi_dl_other_drop);
}

void virtio_netif_note_wifi_rx(void)
{
    VIRTIO_NETIF_LOSS_INC(wifi_rx_packets);
}
void virtio_netif_note_wifi_rx_mem_drop(void)
{
    VIRTIO_NETIF_LOSS_INC(wifi_rx_mem_drop);
}
void virtio_netif_note_wifi_rx_other_drop(void) { VIRTIO_NETIF_LOSS_INC(wifi_rx_other_drop); }
void virtio_netif_note_wifi_txbuf_timeout(void)
{
    VIRTIO_NETIF_LOSS_INC(wifi_txbuf_timeout);
}
void virtio_netif_note_wifi_dl_packet(void) { VIRTIO_NETIF_LOSS_INC(wifi_dl_packets); }

void virtio_netif_note_rate_drop(uint8_t downlink)
{
    if (downlink != 0U)
        VIRTIO_NETIF_LOSS_INC(wifi_dl_other_drop);
    else VIRTIO_NETIF_LOSS_INC(q1_wifi_rate_drop);
}
void virtio_netif_note_sdio_credit_timeout(uint32_t frames)
{
    VIRTIO_NETIF_LOSS_INC(sdio_credit_timeout);
    VIRTIO_NETIF_LOSS_ADD(sdio_credit_frames, frames);
}

int virtio_netif_set_rate(struct netif *netif, uint32_t rx_rate, uint32_t tx_rate)
{
    virtio_netif_ctx *ctx;
    SYS_ARCH_DECL_PROTECT(lev);

    if ((netif == NULL) || (netif->state == NULL) ||
        (netif->linkoutput != virtio_netif_linkoutput))
    {
        return -1;
    }

    ctx = (virtio_netif_ctx *)netif->state;
    SYS_ARCH_PROTECT(lev);
    memset(&ctx->rx_rate, 0, sizeof(ctx->rx_rate));
    memset(&ctx->tx_rate, 0, sizeof(ctx->tx_rate));
    ctx->rx_rate.bytes_per_second = rx_rate;
    ctx->tx_rate.bytes_per_second = tx_rate;
    ctx->rx_rate.last_ms = sys_now();
    ctx->tx_rate.last_ms = ctx->rx_rate.last_ms;
    SYS_ARCH_UNPROTECT(lev);
    return 0;
}

#define VIRTIO_NETIF_RATE_BURST_MS 200U

static int virtio_netif_rate_allow(virtio_netif_rate_t *rate, uint32_t len)
{
    uint32_t now;
    uint32_t elapsed_ms;
    uint64_t burst_capacity;
    uint64_t cost = (uint64_t)len;
    int allowed = 1;
    SYS_ARCH_DECL_PROTECT(lev);

    SYS_ARCH_PROTECT(lev);
    if (rate->bytes_per_second == 0U)
    {
        allowed = 0;
    }
    else if (rate->bytes_per_second != VIRTIO_NETIF_RATE_UNLIMITED)
    {
        now = sys_now();
        elapsed_ms = (uint32_t)(now - rate->last_ms);

        /* Keep the burst small so the effective average stays close to the configured limit. */
        burst_capacity = ((uint64_t)rate->bytes_per_second * VIRTIO_NETIF_RATE_BURST_MS) / 1000U;
        if (burst_capacity < (uint64_t)VIRTIO_NET_MAX_PACKET_SIZE)
        {
            burst_capacity = (uint64_t)VIRTIO_NET_MAX_PACKET_SIZE;
        }

        rate->credit += ((uint64_t)elapsed_ms * (uint64_t)rate->bytes_per_second) / 1000U;
        rate->last_ms = now;

        if (rate->credit > burst_capacity)
        {
            rate->credit = burst_capacity;
        }

        if (rate->credit < cost)
        {
            allowed = 0;
        }
        else
        {
            rate->credit -= cost;
        }
    }
    SYS_ARCH_UNPROTECT(lev);
    return allowed;
}

int virtio_netif_register_tx_hook(virtio_netif_tx_hook_t hook, void *arg)
{
    SYS_ARCH_DECL_PROTECT(lev);

    SYS_ARCH_PROTECT(lev);
    g_virtio_netif_tx_hook = hook;
    g_virtio_netif_tx_hook_arg = arg;
    SYS_ARCH_UNPROTECT(lev);
    return 0;
}

static void virtio_netif_invoke_tx_hook(struct netif *netif,
                                        const uint8_t *frame,
                                        uint16_t frame_len)
{
    virtio_netif_tx_hook_t hook;
    void *arg;
    SYS_ARCH_DECL_PROTECT(lev);

    if ((netif == NULL) || (frame == NULL) || (frame_len == 0U))
    {
        return;
    }

    SYS_ARCH_PROTECT(lev);
    hook = g_virtio_netif_tx_hook;
    arg = g_virtio_netif_tx_hook_arg;
    SYS_ARCH_UNPROTECT(lev);

    if (hook != NULL)
    {
        uni_netbuf_cpu_read_range_len(frame, frame_len);
        hook(netif, frame, frame_len, arg);
    }
}

static void virtio_netif_add_traffic_bytes(struct netif *netif,
                                           uint32_t len,
                                           uint8_t tx)
{
    SYS_ARCH_DECL_PROTECT(lev);

    SYS_ARCH_PROTECT(lev);
    if (netif == g_virtio_traffic_netif)
    {
        if (tx != 0U)
        {
            g_virtio_traffic_tx_bytes += (uint64_t)len;
        }
        else
        {
            g_virtio_traffic_rx_bytes += (uint64_t)len;
        }
    }
    SYS_ARCH_UNPROTECT(lev);
}

int virtio_netif_get_traffic_bytes(struct netif *netif,
                                   uint64_t *tx_bytes,
                                   uint64_t *rx_bytes)
{
    SYS_ARCH_DECL_PROTECT(lev);
    int ret = -1;

    if ((netif == NULL) || (tx_bytes == NULL) || (rx_bytes == NULL))
    {
        return -1;
    }

    SYS_ARCH_PROTECT(lev);
    if (netif == g_virtio_traffic_netif)
    {
        *tx_bytes = g_virtio_traffic_tx_bytes;
        *rx_bytes = g_virtio_traffic_rx_bytes;
        ret = 0;
    }
    SYS_ARCH_UNPROTECT(lev);

    return ret;
}

int virtio_netif_get_total_traffic_bytes(uint64_t *tx_bytes,
                                         uint64_t *rx_bytes)
{
    SYS_ARCH_DECL_PROTECT(lev);

    if ((tx_bytes == NULL) || (rx_bytes == NULL))
    {
        return -1;
    }

    SYS_ARCH_PROTECT(lev);
    *tx_bytes = g_virtio_traffic_tx_bytes;
    *rx_bytes = g_virtio_traffic_rx_bytes;
    SYS_ARCH_UNPROTECT(lev);

    return 0;
}

void virtio_netif_restore_total_traffic_bytes(uint64_t tx_bytes,
                                              uint64_t rx_bytes)
{
    SYS_ARCH_DECL_PROTECT(lev);

    SYS_ARCH_PROTECT(lev);
    g_virtio_traffic_tx_bytes += tx_bytes;
    g_virtio_traffic_rx_bytes += rx_bytes;
    SYS_ARCH_UNPROTECT(lev);
}

err_t virtio_netif_init(struct netif *netif)
{
    virtio_netif_ctx *ctx;
    virtio_net_device *virtio_dev;
    int ret;

    if (netif == NULL)
    {
        return ERR_ARG;
    }

    g_virtio_traffic_netif = netif;

    ctx = (virtio_netif_ctx *)pvPortMalloc(sizeof(*ctx));
    if (ctx == NULL)
    {
        io_printf("virtio: context allocation failed\r\n");
        return ERR_MEM;
    }
    memset(ctx, 0, sizeof(*ctx));
    virtio_netif_loss_init();
    ctx->rx_rate.bytes_per_second = VIRTIO_NETIF_RATE_UNLIMITED;
    ctx->tx_rate.bytes_per_second = VIRTIO_NETIF_RATE_UNLIMITED;

    virtio_dev = (virtio_net_device *)pvPortMalloc(sizeof(*virtio_dev));
    if (virtio_dev == NULL)
    {
        io_printf("virtio: device allocation failed\r\n");
        vPortFree(ctx);
        return ERR_MEM;
    }

    ret = virtio_net_init(virtio_dev);
    if (ret != 0)
    {
        vPortFree(virtio_dev);
        vPortFree(ctx);
        return ERR_IF;
    }

    ctx->netif = netif;
    ctx->virtio_dev = virtio_dev;
    ctx->running = 1;
    u560_forward_init(&ctx->forward);
    ctx->stopped = xSemaphoreCreateCounting(2, 0);
    ctx->rx_sem = xSemaphoreCreateBinary();
    if (ctx->rx_sem == NULL || ctx->stopped == NULL)
    {
        io_printf("virtio: task synchronization allocation failed\r\n");
        if (ctx->rx_sem != NULL) vSemaphoreDelete(ctx->rx_sem);
        if (ctx->stopped != NULL) vSemaphoreDelete(ctx->stopped);
        virtio_net_cleanup(virtio_dev);
        vPortFree(virtio_dev);
        vPortFree(ctx);
        return ERR_MEM;
    }

    netif->state = ctx;
    netif->name[0] = VIRTIO_IFNAME0;
    netif->name[1] = VIRTIO_IFNAME1;
    netif->hwaddr_len = ETHARP_HWADDR_LEN;
    memcpy(netif->hwaddr, virtio_dev->mac, ETHARP_HWADDR_LEN);
    netif->mtu = 1500U;
    netif->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET |
                   NETIF_FLAG_LINK_UP | NETIF_FLAG_MLD6;
    netif->output     = etharp_output;
    netif->output_ip6 = ethip6_output;
    netif->linkoutput = virtio_netif_linkoutput;
    g_virtio_netif_primary_ctx = ctx;

    if (xTaskCreate(virtio_netif_forward_task, "net_forward",
                    NETIF_INPUT_TASK_STACK_SIZE, ctx, NETIF_INPUT_TASK_PRIORITY,
                    &ctx->forward_task_handle) != pdPASS ||
        xTaskCreate(virtio_netif_input_task, "cp_rx", 1024U, ctx,
                    NETIF_INPUT_TASK_PRIORITY + 3U, &ctx->input_task_handle) != pdPASS)
    {
        io_printf("virtio: RX/forward task creation failed\r\n");
        virtio_netif_cleanup(ctx);
        return ERR_MEM;
    }

    return ERR_OK;
}

static err_t virtio_netif_linkoutput(struct netif *netif, struct pbuf *p)
{
    virtio_netif_ctx *ctx;
    uni_packet_info_t *pkt;
    uni_netbuf *netbuf;
    uint8_t *buffer;
    struct pbuf *q;
    uint32_t total_len = 0U;
    uint32_t offset = 0U;
    int ret;

    if ((netif == NULL) || (netif->state == NULL) || (p == NULL))
    {
        return ERR_ARG;
    }

    ctx = (virtio_netif_ctx *)netif->state;
    total_len = p->tot_len;
    p->flags &= (u8_t)~PBUF_FLAG_VI_TX_SENT;
    g_virtio_netif_zc_stats.tx_linkoutput_calls++;

    if (total_len > VIRTIO_NET_MAX_PACKET_SIZE)
    {
        LINK_STATS_INC(link.memerr);
        uni_netbuf_note_direction_drop(UNI_NETBUF_DIR_UP);
        LINK_STATS_INC(link.drop);
        return ERR_MEM;
    }

    if (!virtio_netif_rate_allow(&ctx->tx_rate, total_len))
    {
        VIRTIO_NETIF_LOSS_INC(q1_wifi_rate_drop);
        uni_netbuf_note_direction_drop(UNI_NETBUF_DIR_UP);
        LINK_STATS_INC(link.drop);
        return ERR_OK;
    }

    netbuf = virtio_netif_try_reuse_netbuf(p, ctx->virtio_dev->hdr_len);
    if (netbuf != NULL)
    {
        buffer = uni_netbuf_data(netbuf);
        if (buffer == NULL)
        {
            uni_netbuf_release(netbuf);
            uni_netbuf_note_direction_drop(UNI_NETBUF_DIR_UP);
            LINK_STATS_INC(link.drop);
            return ERR_IF;
        }
        virtio_netif_trace_reuse_netbuf(netbuf, ctx->virtio_dev->hdr_len, total_len);
        ret = virtio_net_tx_owned(ctx->virtio_dev, netbuf, total_len);
        if (ret != 0)
        {
            VIRTIO_NETIF_LOSS_INC(q1_wifi_submit_drop);
            if (ret == VIRTIO_NET_TX_NO_DESC)
            {
                virtio_netif_note_wifi_q1_no_desc(1);
            }
            uni_netbuf_release(netbuf);
            uni_netbuf_note_direction_drop(UNI_NETBUF_DIR_UP);
            LINK_STATS_INC(link.drop);
            return ERR_IF;
        }

        virtio_netif_invoke_tx_hook(netif, buffer, (uint16_t)total_len);
        LINK_STATS_INC(link.xmit);
        snmp_add_ifoutoctets(netif, total_len);
        virtio_netif_add_traffic_bytes(netif, total_len, 1U);
        p->flags |= PBUF_FLAG_VI_TX_SENT;
        return ERR_OK;
    }

    pkt = uni_netbuf_packet_alloc_ex(NULL,
                                     (uint32_t)ctx->virtio_dev->hdr_len + total_len,
                                     UNI_NETBUF_F_DEVICE_VISIBLE |
                                     UNI_NETBUF_F_PREFER_NORMAL,
                                     UNI_NETBUF_CLASS_FAST_FORWARD);
    if (pkt == NULL)
    {
        VIRTIO_NETIF_LOSS_INC(q1_wifi_alloc_drop);
        LINK_STATS_INC(link.memerr);
        uni_netbuf_note_direction_drop(UNI_NETBUF_DIR_UP);
        LINK_STATS_INC(link.drop);
        return ERR_MEM;
    }

    netbuf = uni_netbuf_from_packet(pkt);
    uni_netbuf_reset(netbuf,
                     (uint16_t)(uni_netbuf_pad_size(netbuf) + ctx->virtio_dev->hdr_len),
                     (uint16_t)total_len);
    buffer = pkt->data_ptr;
    if (buffer == NULL)
    {
        uni_netbuf_packet_free(pkt);
        VIRTIO_NETIF_LOSS_INC(q1_wifi_alloc_drop);
        LINK_STATS_INC(link.memerr);
        uni_netbuf_note_direction_drop(UNI_NETBUF_DIR_UP);
        LINK_STATS_INC(link.drop);
        return ERR_MEM;
    }

    for (q = p; q != NULL; q = q->next)
    {
        uni_netbuf_cpu_read_range_len(q->payload, q->len);
        memcpy(buffer + offset, q->payload, q->len);
        offset += q->len;
    }
    uni_netbuf_note_tx_fallback_copy(total_len);

    ret = virtio_net_tx_owned(ctx->virtio_dev, netbuf, total_len);

    if (ret != 0)
    {
        VIRTIO_NETIF_LOSS_INC(q1_wifi_submit_drop);
        if (ret == VIRTIO_NET_TX_NO_DESC)
        {
            virtio_netif_note_wifi_q1_no_desc(1);
        }
        uni_netbuf_packet_free(pkt);
        uni_netbuf_note_direction_drop(UNI_NETBUF_DIR_UP);
        LINK_STATS_INC(link.drop);
        return ERR_IF;
    }

    virtio_netif_invoke_tx_hook(netif, buffer, (uint16_t)total_len);
    LINK_STATS_INC(link.xmit);
    snmp_add_ifoutoctets(netif, total_len);
    virtio_netif_add_traffic_bytes(netif, total_len, 1U);
    p->flags |= PBUF_FLAG_VI_TX_SENT;
    return ERR_OK;
}

int virtio_netif_tx_netbuf(struct netif *netif, uni_netbuf *netbuf, uint16_t len)
{
    virtio_netif_ctx *ctx;
    uint8_t *payload;
    uint8_t *expected_payload;
    int ret;

    if ((netif == NULL) || (netif->state == NULL) || (netbuf == NULL) || (len == 0U))
    {
        return -1;
    }

    ctx = (virtio_netif_ctx *)netif->state;
    g_virtio_netif_zc_stats.tx_direct_calls++;

    if (((uni_netbuf_flags(netbuf) & UNI_NETBUF_F_DEVICE_VISIBLE) == 0U) ||
        (uni_netbuf_data_len(netbuf) < len))
    {
        return -1;
    }

    if (uni_netbuf_phys_capacity(netbuf) < ((uint32_t)ctx->virtio_dev->hdr_len + len))
    {
        return -1;
    }

    payload = uni_netbuf_data(netbuf);
    expected_payload = uni_netbuf_phys_data(netbuf);
    if ((payload == NULL) || (expected_payload == NULL))
    {
        return -1;
    }

    expected_payload += ctx->virtio_dev->hdr_len;
    if (payload != expected_payload)
    {
        g_virtio_netif_zc_stats.tx_direct_fail_unaligned++;
        return -1;
    }

    if (!virtio_netif_rate_allow(&ctx->tx_rate, len))
    {
        /* Report consumption so fast NAT does not retry via linkoutput. */
        VIRTIO_NETIF_LOSS_INC(q1_wifi_rate_drop);
        uni_netbuf_note_direction_drop(UNI_NETBUF_DIR_UP);
        LINK_STATS_INC(link.drop);
        return VIRTIO_NETIF_TX_RATE_DROPPED;
    }

    /*
     * The caller releases its reference right after a successful return.
     * Keep one extra reference here so TX reclaim owns the buffer lifetime.
     */
    uni_netbuf_retain(netbuf);
    virtio_netif_trace_reuse_netbuf(netbuf, ctx->virtio_dev->hdr_len, len);
    ret = virtio_net_tx_owned(ctx->virtio_dev, netbuf, len);
    if (ret != 0)
    {
        g_virtio_netif_zc_stats.tx_direct_fail_submit++;
        if (ret == VIRTIO_NET_TX_NO_DESC)
        {
            virtio_netif_note_wifi_q1_no_desc(0);
        }
        uni_netbuf_release(netbuf);
        return ret;
    }

    virtio_netif_invoke_tx_hook(netif, payload, len);
    g_virtio_netif_zc_stats.tx_direct_hits++;
    LINK_STATS_INC(link.xmit);
    snmp_add_ifoutoctets(netif, len);
    virtio_netif_add_traffic_bytes(netif, len, 1U);
    return 0;
}

static uni_netbuf *virtio_netif_try_reuse_netbuf(const struct pbuf *p, uint16_t hdr_len)
{
    uni_packet_info_t *pkt;
    uni_netbuf *netbuf;
    uint8_t *payload;

    g_virtio_netif_zc_stats.tx_reuse_attempts++;

    if ((p == NULL) || (p->payload == NULL) || (p->next != NULL) || (p->len != p->tot_len))
    {
        g_virtio_netif_zc_stats.tx_reuse_fail_not_single++;
        return NULL;
    }

    payload = (uint8_t *)p->payload;
    pkt = (uni_packet_info_t *)uni_netbuf_desc_from_data(payload);
    if (pkt == NULL)
    {
        g_virtio_netif_zc_stats.tx_reuse_fail_not_uni++;
        return NULL;
    }

    netbuf = uni_netbuf_from_packet(pkt);
    if (netbuf == NULL)
    {
        g_virtio_netif_zc_stats.tx_reuse_fail_not_uni++;
        return NULL;
    }

    if (uni_netbuf_data(netbuf) != payload)
    {
        g_virtio_netif_zc_stats.tx_reuse_fail_data_mismatch++;
        return NULL;
    }

    if (uni_netbuf_data_len(netbuf) != p->tot_len)
    {
        g_virtio_netif_zc_stats.tx_reuse_fail_len_mismatch++;
        return NULL;
    }

    if ((uni_netbuf_flags(netbuf) & UNI_NETBUF_F_DEVICE_VISIBLE) == 0U)
    {
        g_virtio_netif_zc_stats.tx_reuse_fail_not_device_visible++;
        virtio_netif_note_not_visible_netbuf(netbuf);
        return NULL;
    }

    /*
     * Do not reuse USB RX posted buffers for virtio TX zero-copy.
     *
     * Those buffers back the fixed RNDIS posted-slot ring. Reusing them on the
     * USB->WAN normal path ties USB RX slot lifetime to virtio TX reclaim. Once
     * reclaim is delayed, the posted-slot pool is gradually pinned and RNDIS
     * starts reporting "rx zerocopy slot exhausted"/"rx buffer exhausted".
     *
     * Falling back to the copy path here is intentional: stability of the RX
     * posted pool is more important than squeezing one extra copy out of the
     * normal path.
     */
    if (uni_netbuf_class_type(netbuf) == UNI_NETBUF_CLASS_RX_POSTED)
    {
        g_virtio_netif_zc_stats.tx_reuse_fail_rx_posted++;
        return NULL;
    }

    if (uni_netbuf_phys_capacity(netbuf) < ((uint32_t)hdr_len + p->tot_len))
    {
        g_virtio_netif_zc_stats.tx_reuse_fail_capacity++;
        return NULL;
    }

    /* linkoutput() returns before TX reclaim, so keep an extra reference. */
    uni_netbuf_retain(netbuf);
    return netbuf;
}

static void virtio_netif_note_not_visible_netbuf(const uni_netbuf *netbuf)
{
    if (netbuf == NULL)
    {
        return;
    }

    switch (uni_netbuf_pool_type(netbuf))
    {
        case UNI_NETBUF_POOL_MAIN:
            g_virtio_netif_zc_stats.tx_reuse_fail_not_visible_main_pool++;
            break;
        case UNI_NETBUF_POOL_NORMAL:
            g_virtio_netif_zc_stats.tx_reuse_fail_not_visible_normal_pool++;
            break;
        default:
            break;
    }

    switch (uni_netbuf_class_type(netbuf))
    {
        case UNI_NETBUF_CLASS_FAST_FORWARD:
            g_virtio_netif_zc_stats.tx_reuse_fail_not_visible_fast_forward++;
            break;
        case UNI_NETBUF_CLASS_RX_POSTED:
            g_virtio_netif_zc_stats.tx_reuse_fail_not_visible_rx_posted++;
            break;
        default:
            break;
    }

    switch (uni_netbuf_live_owner(netbuf))
    {
        case UNI_NETBUF_OWNER_USB:
            g_virtio_netif_zc_stats.tx_reuse_fail_not_visible_owner_usb++;
            break;
        case UNI_NETBUF_OWNER_LWIP:
            g_virtio_netif_zc_stats.tx_reuse_fail_not_visible_owner_lwip++;
            break;
        default:
            break;
    }
}

static void virtio_netif_trace_reuse_netbuf(const uni_netbuf *netbuf,
                                            uint16_t hdr_len,
                                            uint32_t total_len)
{
    uintptr_t expected_payload;
    uintptr_t payload;
    uint32_t aligned;

    if (netbuf == NULL)
    {
        return;
    }

    expected_payload = (uintptr_t)uni_netbuf_phys_data((uni_netbuf *)netbuf) + hdr_len;
    payload = (uintptr_t)uni_netbuf_data((uni_netbuf *)netbuf);
    aligned = (payload == expected_payload) ? 1U : 0U;

    g_virtio_netif_zc_stats.tx_reuse_hits++;
    if (aligned != 0U)
    {
        g_virtio_netif_zc_stats.tx_reuse_aligned_hits++;
    }
    else
    {
        g_virtio_netif_zc_stats.tx_reuse_misaligned_hits++;
    }

#if (U560_USB_RNDIS_RX_ZEROCOPY_TRACE_ENABLE == 1)
    {
        static uint32_t s_reuse_hits;
        static uint32_t s_misalign_hits;

        s_reuse_hits++;
        if (aligned == 0U)
        {
            s_misalign_hits++;
        }

        if ((s_reuse_hits <= 4U) || ((s_reuse_hits & 0xFFU) == 0U) || (aligned == 0U))
        {
            io_printf("virtio zc: reuse=%lu len=%lu aligned=%lu misalign=%lu\r\n",
                      (unsigned long)s_reuse_hits,
                      (unsigned long)total_len,
                      (unsigned long)aligned,
                      (unsigned long)s_misalign_hits);
        }
    }
#else
    (void)total_len;
#endif
}

void virtio_netif_get_zerocopy_stats(virtio_netif_zerocopy_stats_snapshot *snapshot)
{
    virtio_netif_ctx *ctx;

    if (snapshot == NULL)
    {
        return;
    }

    *snapshot = g_virtio_netif_zc_stats;
    ctx = g_virtio_netif_primary_ctx;
    if ((ctx != NULL) && (ctx->virtio_dev != NULL))
    {
        snapshot->tx_direct_fail_no_desc = ctx->virtio_dev->profile.tx_no_desc_count;
        snapshot->tx_direct_fail_bad_head = ctx->virtio_dev->profile.tx_bad_head_count;
        snapshot->tx_direct_fail_add_chain = ctx->virtio_dev->profile.tx_add_fail_count;
    }
}

void virtio_netif_get_forward_stats(uint32_t stats[5])
{
    virtio_netif_ctx *ctx;
    memset(stats, 0, sizeof(uint32_t) * 5U);
    taskENTER_CRITICAL();
    ctx = g_virtio_netif_primary_ctx;
    if (ctx != NULL)
    {
        stats[0] = ctx->forward.count;
        stats[1] = ctx->forward.peak;
        stats[2] = ctx->forward.rejected[0] + ctx->forward.pool_drop[0];
        stats[3] = ctx->forward.rejected[1] + ctx->forward.pool_drop[1];
        stats[4] = ctx->forward.max_wait_ms;
    }
    taskEXIT_CRITICAL();
}

/* Classify before RX replacement allocation; forwarding admission and retries
 * remain in the input task so pool pressure does not discard valid packets. */
static int virtio_netif_classify_rx(void *arg, const uint8_t *frame, uint32_t len, unsigned event)
{
    (void)arg;
    if (event != VIRTIO_RX_CHECK) return 0;
    return u560_forward_is_ack(frame, len) ? VIRTIO_RX_ADMIT_ACK : 1;
}

void virtio_netif_input_task(void *arg)
{
    virtio_netif_ctx *ctx = arg;
    int ret = VIRTIO_RX_EMPTY;
    while (ctx->running)
    {
        unsigned batch;
        unsigned queued = 0U;
        unsigned queue_waited = 0U;
        if (ret == VIRTIO_RX_EMPTY)
            (void)xSemaphoreTake(ctx->rx_sem, pdMS_TO_TICKS(100));
        for (batch = 0; ctx->running && batch < U560_NET_FORWARD_BATCH_MAX; batch++)
        {
            uni_netbuf *nb;
            uint8_t *frame;
            uint32_t len;
            unsigned ack, retry;
            int pushed;

            ret = virtio_net_rx_take_admit(ctx->virtio_dev, &nb, &frame, &len,
                                          virtio_netif_classify_rx, ctx);
            if (ret == VIRTIO_RX_EMPTY || ret == VIRTIO_RX_ERROR ||
                ret == VIRTIO_RX_RETRY) break;
            if (ret == VIRTIO_RX_DROPPED)
            {
                continue;
            }
            ack = u560_forward_is_ack(frame, len);
            for (retry = 0U; ; retry++)
            {
                taskENTER_CRITICAL();
                pushed = ctx->running && u560_forward_allow(&ctx->forward, ack, sys_now()) &&
                         u560_forward_push(&ctx->forward, nb, ack, sys_now());
                taskEXIT_CRITICAL();
                if (pushed || !ctx->running || retry == U560_NET_FORWARD_RETRY_MAX)
                {
                    break;
                }
                if (retry == 0U)
                {
                    /* Publish progress before yielding with a packet in hand. */
                    xTaskNotifyGive(ctx->forward_task_handle);
                    virtio_net_rx_kick_flush(ctx->virtio_dev);
                }
                queue_waited = 1U;
                vTaskDelay(1);
            }
            if (!pushed)
            {
                taskENTER_CRITICAL();
                ctx->forward.rejected[ack]++;
                VIRTIO_NETIF_LOSS_INC(wifi_dl_flow_drop[ack]);
                taskEXIT_CRITICAL();
                uni_netbuf_note_direction_drop(UNI_NETBUF_DIR_DOWN);
                uni_netbuf_release(nb);
            }
            else
            {
                queued++;
            }
            ret = VIRTIO_RX_PACKET;
        }
        if (queued != 0U) xTaskNotifyGive(ctx->forward_task_handle);
        virtio_net_rx_kick_flush(ctx->virtio_dev);
        if (ctx->running && (ret == VIRTIO_RX_ERROR || ret == VIRTIO_RX_RETRY ||
            (batch == U560_NET_FORWARD_BATCH_MAX && queued == 0U && !queue_waited)))
        {
            /* Let buffer owners run on refill pressure or a batch of drops. */
            vTaskDelay(1);
        }
    }
    xSemaphoreGive(ctx->stopped);
    vTaskSuspend(NULL);
}

static void virtio_netif_forward_task(void *arg)
{
    virtio_netif_ctx *ctx = (virtio_netif_ctx *)arg;
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1) && U560_USB_RNDIS_TX_BATCH_PUBLISH_ACTIVE
    uint32_t batch_rx_count;
#endif

    uint32_t drained;
    uint32_t batch_limit;

    uni_netbuf_get_window_low(NULL, NULL);
    if (ctx != NULL)
        virtio_net_get_window_low(ctx->virtio_dev, NULL, NULL);
#if defined(ENABLE_U560_WIFI) && (ENABLE_U560_WIFI == 1)
    (void)net_buf_tx_window_min();
#endif

    while ((ctx != NULL) && (ctx->running != 0))
    {
        virtio_netif_idle_sample(sys_now());

        taskENTER_CRITICAL();
        drained = ctx->forward.count;
        taskEXIT_CRITICAL();
        if (drained == 0U) (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(10000U));
        batch_limit = U560_NET_FORWARD_HIGH_BATCH_MAX;
        drained = 0U;
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1) && U560_USB_RNDIS_TX_BATCH_PUBLISH_ACTIVE
        batch_rx_count = 0U;
        (void)usb_rndis_tx_batch_begin();
#endif

        while (ctx->running && drained < batch_limit)
        {
            uni_netbuf *netbuf;
            virtio_rx_cookie *cookie;
            struct pbuf *p;
            uint8_t *rx_payload;
            uint32_t rx_len;
            u560_fast_nat_result_t fast_nat_result;
            int ret;

#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1) && U560_USB_RNDIS_TX_BATCH_PUBLISH_ACTIVE
            /* Bound producer work independently of a single USB transfer:
             * SG can publish a queue-sized group for the higher-priority TX
             * task to split across several DMA requests. */
            if (batch_rx_count >= U560_USB_RNDIS_TX_BATCH_MAX) {
                usb_rndis_tx_batch_commit();
                (void)usb_rndis_tx_batch_begin();
                batch_rx_count = 0U;
            }
#endif
            taskENTER_CRITICAL();
            netbuf = u560_forward_pop(&ctx->forward, sys_now());
            taskEXIT_CRITICAL();
            if (netbuf == NULL)
            {
                break;
            }
            drained++;
            rx_payload = uni_netbuf_data(netbuf);
            rx_len = uni_netbuf_data_len(netbuf);
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1) && U560_USB_RNDIS_TX_BATCH_PUBLISH_ACTIVE
            batch_rx_count++;
#endif

            snmp_add_ifinoctets(ctx->netif, rx_len);

            if (!virtio_netif_rate_allow(&ctx->rx_rate, rx_len))
            {
                virtio_netif_note_wifi_dl_other_drop();
                uni_netbuf_release(netbuf);
                uni_netbuf_note_direction_drop(UNI_NETBUF_DIR_DOWN);
                LINK_STATS_INC(link.drop);
                continue;
            }

            /* UI traffic counts only frames admitted by the rate limiter. */
            virtio_netif_add_traffic_bytes(ctx->netif, rx_len, 0U);

            if (rx_len >= 14U)
            {
                uint16_t eth_type = (uint16_t)(((uint16_t)rx_payload[12] << 8) | rx_payload[13]);

                /* Capture peer MAC from the source MAC field of the first
                 * unicast frame.  Written once; subsequent frames are ignored.
                 * Source MAC is bytes [6..11] of the Ethernet header.
                 * Bit 0 of byte[6] == 1 means multicast source — skip it. */
                if ((!ctx->peer_mac_valid) && ((rx_payload[6] & 0x01U) == 0U))
                {
                    memcpy(ctx->peer_mac, &rx_payload[6], 6U);
                    ctx->peer_mac_valid = 1U; /* release-after-write: single flag */
                }

                if (eth_type == 0x0806U)
                {
                    ctx->virtio_dev->rx_arp++;
                }
                else if ((eth_type == 0x0800U) || (eth_type == 0x86DDU))
                {
                    ctx->virtio_dev->rx_ip++;
                }
                else
                {
                    ctx->virtio_dev->rx_other++;
                }
            }
            else
            {
                ctx->virtio_dev->rx_other++;
            }

            fast_nat_result = u560_fast_nat_classify_and_forward(netbuf,
                                                                 rx_payload,
                                                                 rx_len,
                                                                 ctx->netif);
            if (fast_nat_result == U560_FAST_NAT_HIT)
            {
                LINK_STATS_INC(link.recv);
                continue;
            }

#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1) && U560_USB_RNDIS_TX_BATCH_PUBLISH_ACTIVE
            /* Publish earlier fast-NAT frames before a slow-path output can
             * bypass them. No core lock is held here. Restart after it. */
            usb_rndis_tx_batch_commit();
            batch_rx_count = 0U;
#endif
            /* lwIP may checksum/read/write the complete packet. */
            uni_netbuf_cpu_read_all(netbuf);
            cookie = (virtio_rx_cookie *)uni_netbuf_cookie_ptr(netbuf);
            memset(cookie, 0, sizeof(*cookie));
            cookie->netbuf = netbuf;
            cookie->pc.custom_free_function = virtio_netif_pbuf_free;
            uni_netbuf_set_live_owner(netbuf, UNI_NETBUF_OWNER_LWIP);
            p = pbuf_alloced_custom(PBUF_RAW,
                                    (u16_t)rx_len,
                                    PBUF_REF,
                                    &cookie->pc,
                                    rx_payload,
                                    (u16_t)uni_netbuf_data_capacity(netbuf));
            if (p == NULL)
            {
                virtio_netif_note_wifi_dl_other_drop();
                uni_netbuf_release(netbuf);
                LINK_STATS_INC(link.memerr);
                uni_netbuf_note_direction_drop(UNI_NETBUF_DIR_DOWN);
                LINK_STATS_INC(link.drop);
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1) && U560_USB_RNDIS_TX_BATCH_PUBLISH_ACTIVE
                (void)usb_rndis_tx_batch_begin();
#endif
                continue;
            }

#if LWIP_TCPIP_CORE_LOCKING
            ret = ERR_TIMEOUT;
            if (xSemaphoreTake(lock_tcpip_core, pdMS_TO_TICKS(10)) == pdTRUE)
            {
                ret = ctx->running ? ethernet_input(p, ctx->netif) : ERR_IF;
                UNLOCK_TCPIP_CORE();
            }
            else
            {
                static uint32_t core_timeouts;
                core_timeouts++;
                if ((core_timeouts & (core_timeouts - 1U)) == 0U)
                    io_printf("virtio: core lock timeout count=%lu\r\n", (unsigned long)core_timeouts);
            }
            if (ret != ERR_OK)
#else
            if (ctx->netif->input(p, ctx->netif) != ERR_OK)
#endif
            {
                virtio_netif_note_wifi_dl_other_drop();
                pbuf_free(p);
                uni_netbuf_note_direction_drop(UNI_NETBUF_DIR_DOWN);
                LINK_STATS_INC(link.drop);
            }
            else
            {
                LINK_STATS_INC(link.recv);
            }
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1) && U560_USB_RNDIS_TX_BATCH_PUBLISH_ACTIVE
            (void)usb_rndis_tx_batch_begin();
#endif
        }
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1) && U560_USB_RNDIS_TX_BATCH_PUBLISH_ACTIVE
        usb_rndis_tx_batch_commit();
#endif
    }

    xSemaphoreGive(ctx->stopped);
    vTaskSuspend(NULL);
}

int virtio_netif_get_peer_mac(struct netif *netif, uint8_t mac_out[6])
{
    const virtio_netif_ctx *ctx;

    if ((netif == NULL) || (mac_out == NULL) || (netif->state == NULL))
    {
        return -1;
    }

    ctx = (const virtio_netif_ctx *)netif->state;
    if (!ctx->peer_mac_valid)
    {
        return -1;
    }

    memcpy(mac_out, ctx->peer_mac, 6U);
    return 0;
}

int virtio_netif_get_peer_mac_or_fallback(struct netif *netif, uint8_t mac_out[6])
{
    if (mac_out == NULL)
    {
        return -1;
    }

    if (virtio_netif_get_peer_mac(netif, mac_out) == 0)
    {
        return 0;
    }

    memcpy(mac_out, g_virtio_netif_fallback_peer_mac, sizeof(g_virtio_netif_fallback_peer_mac));
    return 0;
}

static void virtio_netif_pbuf_free(struct pbuf *p)
{
    virtio_rx_cookie *cookie = (virtio_rx_cookie *)p;
    uni_netbuf_release(cookie->netbuf);
}

void virtio_netif_notify_rx(virtio_netif_ctx *ctx)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    if ((ctx != NULL) && ctx->running && (ctx->rx_sem != NULL))
    {
        xSemaphoreGiveFromISR(ctx->rx_sem, &xHigherPriorityTaskWoken);
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }
}

void virtio_netif_cleanup(virtio_netif_ctx *ctx)
{
    uni_netbuf *nb;
    unsigned count = 0;
    if (ctx == NULL) return;
    ctx->running = 0;
    if (ctx->rx_sem != NULL) xSemaphoreGive(ctx->rx_sem);
    if (ctx->input_task_handle != NULL)
    {
        count++;
    }
    if (ctx->forward_task_handle != NULL)
    {
        xTaskNotifyGive(ctx->forward_task_handle);
        count++;
    }
    while (count != 0U)
    {
        if (xSemaphoreTake(ctx->stopped, pdMS_TO_TICKS(1000)) == pdTRUE) count--;
        else io_printf("virtio: waiting for RX/forward shutdown\r\n");
    }
    if (ctx->input_task_handle != NULL) vTaskDelete(ctx->input_task_handle);
    if (ctx->forward_task_handle != NULL) vTaskDelete(ctx->forward_task_handle);
    while ((nb = u560_forward_pop(&ctx->forward, sys_now())) != NULL)
    {
        uni_netbuf_note_direction_drop(UNI_NETBUF_DIR_DOWN);
        uni_netbuf_release(nb);
    }
    taskENTER_CRITICAL();
    if (g_virtio_netif_primary_ctx == ctx) g_virtio_netif_primary_ctx = NULL;
    if (ctx->netif != NULL && ctx->netif->state == ctx) ctx->netif->state = NULL;
    taskEXIT_CRITICAL();
    if (ctx->rx_sem != NULL) vSemaphoreDelete(ctx->rx_sem);
    if (ctx->stopped != NULL) vSemaphoreDelete(ctx->stopped);
    if (ctx->virtio_dev != NULL)
    {
        virtio_net_cleanup(ctx->virtio_dev);
        vPortFree(ctx->virtio_dev);
    }
    vPortFree(ctx);
}
