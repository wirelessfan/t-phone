#include "u560_5gnet.h"

#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "timers.h"

#include "lwip/dns.h"
#include "lwip/dhcp.h"
#include "lwip/dhcp6.h"
#include "lwip/ip4_addr.h"
#include "lwip/ip6_addr.h"
#include "lwip/netif.h"
#include "lwip/nd6.h"
#include "lwip/priv/nd6_priv.h"
#include "lwip/etharp.h"
#include "lwip/tcpip.h"

#include "basic_io.h"
#include "system_time_service.h"
#include "u560_cpcomm.h"
#include "u560_addr.h"
#include "u560_lwip_init.h"
#include "u560_5gnet.h"
#include "u560_netmgr.h"
#include "dhcp_server.h"
#include "u560_netif.h"
#include "u560_ra_server.h"
#include "u560_dhcp6_server.h"
#if defined(ENABLE_U560_ETHERNET) && (ENABLE_U560_ETHERNET == 1)
#include "u560_eth_netif.h"
#endif

#include "sys_monitor.h"
#include "u560_vserial.h"
#include "virtio_amp.h"
#include "virtio_net.h"
#include "virtio_netif.h"
#include "u560_cp_idle_tx_diag.h"

#define U560_5GNET_INIT_TASK_STACK      6144U
#define U560_5GNET_INIT_TASK_PRIO       (configMAX_PRIORITIES - 1)
#define U560_5GNET_BKREADY_TIMEOUT_MS   100U
#define U560_5GNET_IRQ_MASK             (VIRTIO_AMP_INT_VRING | VIRTIO_AMP_INT_CONFIG)
#define U560_5GNET_CPASSERT_MASK        VIRTIO_AMP_CPASSERT_INT
#define U560_5GNET_CPCOMM_MASK          (U560_5GNET_IRQ_MASK | U560_5GNET_CPASSERT_MASK)

/* Backend net_process.c currently replies from 192.168.2.1. */
#define U560_5GNET_STATIC_IP0           192U
#define U560_5GNET_STATIC_IP1           168U
#define U560_5GNET_STATIC_IP2           2U
#define U560_5GNET_STATIC_IP3           2U
#define U560_5GNET_STATIC_GW0           192U
#define U560_5GNET_STATIC_GW1           168U
#define U560_5GNET_STATIC_GW2           2U
#define U560_5GNET_STATIC_GW3           1U
#define U560_5GNET_FALLBACK_DNS0        223U
#define U560_5GNET_FALLBACK_DNS1        5U
#define U560_5GNET_FALLBACK_DNS2        5U
#define U560_5GNET_FALLBACK_DNS3        5U

#define U560_5GNET_FALLBACK1_DNS0       114U
#define U560_5GNET_FALLBACK1_DNS1       114U
#define U560_5GNET_FALLBACK1_DNS2       114U
#define U560_5GNET_FALLBACK1_DNS3       114U

static struct netif g_u560_5gnetif;
static struct dhcp6  g_u560_5gnet_dhcp6;    /* DHCPv6 state bound to g_u560_5gnetif */
static volatile int g_u560_5gnet_ready = 0;
static volatile int g_u560_5gnet_start_pending = 0;
static volatile uint32_t g_u560_5gnet_bkready_seen = 0U;
static TaskHandle_t g_u560_5gnet_init_waiter = NULL;
static int g_u560_5gnet_bkready_hooked = 0;
static int g_u560_5gnet_irq_hooked = 0;
static volatile uint32_t g_u560_5gnet_irq_count = 0U;
static volatile uint32_t g_u560_5gnet_vring_irq_count = 0U;
static volatile uint32_t g_u560_5gnet_config_irq_count = 0U;
static volatile uint32_t g_u560_5gnet_cpassert_seen = 0U;
static volatile uint32_t g_u560_5gnet_cp_crashed = 0U;
static volatile uint32_t g_u560_5gnet_cpassert_magic = 0U;
static volatile uint32_t g_u560_5gnet_cpassert_time = 0U;
static volatile uint32_t g_u560_5gnet_last_pending_mask = 0U;
static char g_u560_5gnet_cpassert_reason[41];
/* DHCPv6 LAN mode: 0 = stateless SLAAC (default), 1 = stateful.
 * Set by mifi_webserver_init() after loading persistent config.
 * Read by u560_5gnet_apply_ipv6_config() when WAN IPv6 connects. */
static uint8_t s_dhcpv6_lan_mode = 0U;
/* One-shot timer used to inject the IPv6 default route ~3 s after WAN up.  */
static TimerHandle_t s_ip6_gw_inject_timer = NULL;
static TimerHandle_t s_cp_crash_timer = NULL;

/* Protected by the lwIP core lock, alongside the applied addresses. */
static uint32_t s_pdp_generation;
static int s_pdp_cid;
static uint8_t s_pdp_families;

int u560_5gnet_get_pdp(u560_5gnet_pdp_t *pdp)
{
    memset(pdp, 0, sizeof(*pdp));
    /* Callers can start before lwIP has created its core mutex. */
    if (g_u560_5gnet_ready == 0)
    {
        return -1;
    }
    LOCK_TCPIP_CORE();
    pdp->generation = s_pdp_generation;
    pdp->cid = s_pdp_cid;
    if ((g_u560_5gnet_ready != 0) && (g_u560_5gnet_cp_crashed == 0U) &&
        netif_is_up(&g_u560_5gnetif) && netif_is_link_up(&g_u560_5gnetif))
    {
        netif_index_to_name(netif_get_index(&g_u560_5gnetif), pdp->ifname);
        if ((s_pdp_families & 1U) && !ip4_addr_isany_val(*netif_ip4_addr(&g_u560_5gnetif)))
        {
            pdp->ipv4_ready = 1U;
            ip_addr_copy_from_ip4(pdp->ipv4, *netif_ip4_addr(&g_u560_5gnetif));
        }
#if LWIP_IPV6
        for (int i = 1; (s_pdp_families & 2U) && (i < LWIP_IPV6_NUM_ADDRESSES); i++)
        {
            if (ip6_addr_isvalid(netif_ip6_addr_state(&g_u560_5gnetif, i)) &&
                ip6_addr_isglobal(netif_ip6_addr(&g_u560_5gnetif, i)))
            {
                pdp->ipv6_ready = 1U;
                ip_addr_copy_from_ip6(pdp->ipv6, *netif_ip6_addr(&g_u560_5gnetif, i));
                break;
            }
        }
#endif
    }
    UNLOCK_TCPIP_CORE();
    return ((pdp->cid > 0) && (pdp->ipv4_ready || pdp->ipv6_ready)) ? 0 : -1;
}

static int u560_5gnet_build_gateway(const ip4_addr_t *ipaddr, ip4_addr_t *gateway);
static void u560_5gnet_print_status(struct netif *netif, const char *source);
static void u560_5gnet_log_route_and_dns(const char *source);
static int u560_5gnet_apply_ipv4_config(const ip4_addr_t *ipaddr,
                                        const ip4_addr_t *netmask,
                                        const ip4_addr_t *gateway,
                                        const char *source);
static void u560_5gnet_apply_default_static_config(void);
static void u560_5gnet_apply_wan_route_and_dns(const ip4_addr_t *gateway);
static BaseType_t u560_5gnet_bkready_handler(uint32_t pending_mask, void *arg);
static BaseType_t u560_5gnet_cpcomm_handler(uint32_t pending_mask, void *arg);
static void u560_5gnet_init_task(void *arg);
static void u560_5gnet_capture_cpassert(virtio_net_device *dev);
static void u560_5gnet_cp_crash_timer_cb(TimerHandle_t xTimer);


static virtio_netif_ctx *u560_5gnet_get_ctx(void)
{
    return (virtio_netif_ctx *)g_u560_5gnetif.state;
}

static int u560_5gnet_build_gateway(const ip4_addr_t *ipaddr, ip4_addr_t *gateway)
{
    uint16_t a;
    uint16_t b;
    uint16_t c;
    uint16_t d;

    if ((ipaddr == NULL) || (gateway == NULL))
    {
        return -1;
    }

    a = ip4_addr1_16(ipaddr);
    b = ip4_addr2_16(ipaddr);
    c = ip4_addr3_16(ipaddr);
    d = ip4_addr4_16(ipaddr);

    if (d == 1U)
    {
        d = 2U;
    }
    else
    {
        d = 1U;
    }

    IP4_ADDR(gateway, a, b, c, d);
    return 0;
}

static void u560_5gnet_print_status(struct netif *netif, const char *source)
{
    char ip[20];
    char mask[20];
    char gw[20];

    if (netif == NULL)
    {
        return;
    }

    LOCK_TCPIP_CORE();
    ip4addr_ntoa_r(netif_ip4_addr(netif), ip, sizeof(ip));
    ip4addr_ntoa_r(netif_ip4_netmask(netif), mask, sizeof(mask));
    ip4addr_ntoa_r(netif_ip4_gw(netif), gw, sizeof(gw));
    UNLOCK_TCPIP_CORE();

    io_printf("u560 5gnet: %s if=%c%c%d dhcp=%d ip=%s mask=%s gw=%s\r\n",
           (source != NULL) ? source : "status",
           netif->name[0],
           netif->name[1],
           netif->num,
           dhcp_supplied_address(netif) ? 1 : 0,
           ip,
           mask,
           gw);
}

static void u560_5gnet_log_route_and_dns(const char *source)
{
    char dns0[20];
    char default_if[8] = "--";

    LOCK_TCPIP_CORE();
    if (netif_default != NULL)
    {
        (void)snprintf(default_if, sizeof(default_if), "%c%c%d",
                       netif_default->name[0], netif_default->name[1], netif_default->num);
    }
    ipaddr_ntoa_r(dns_getserver(0), dns0, sizeof(dns0));
    UNLOCK_TCPIP_CORE();

    io_printf("u560 5gnet: %s default_if=%s dns0=%s \r\n",
              (source != NULL) ? source : "route",
              default_if,
              dns0);
}

static int u560_5gnet_apply_ipv4_config(const ip4_addr_t *ipaddr,
                                        const ip4_addr_t *netmask,
                                        const ip4_addr_t *gateway,
                                        const char *source)
{
    if ((g_u560_5gnet_ready == 0) ||
        (ipaddr == NULL) ||
        (netmask == NULL) ||
        (gateway == NULL))
    {
        return -1;
    }

    LOCK_TCPIP_CORE();
    netif_set_addr(&g_u560_5gnetif, ipaddr, netmask, gateway);
    UNLOCK_TCPIP_CORE();

    u560_5gnet_print_status(&g_u560_5gnetif, source);
    return 0;
}

static void u560_5gnet_apply_default_static_config(void)
{
    ip4_addr_t ipaddr;
    ip4_addr_t netmask;
    ip4_addr_t gateway;

    IP4_ADDR(&ipaddr, U560_5GNET_STATIC_IP0, U560_5GNET_STATIC_IP1, U560_5GNET_STATIC_IP2, U560_5GNET_STATIC_IP3);
    IP4_ADDR(&netmask, 255, 255, 255, 0);
    IP4_ADDR(&gateway, U560_5GNET_STATIC_GW0, U560_5GNET_STATIC_GW1, U560_5GNET_STATIC_GW2, U560_5GNET_STATIC_GW3);

    (void)u560_5gnet_apply_ipv4_config(&ipaddr, &netmask, &gateway, "static");
}

static void u560_5gnet_apply_wan_route_and_dns(const ip4_addr_t *gateway)
{
    ip_addr_t dns_addr;

    (void)gateway;

    LOCK_TCPIP_CORE();
    netif_set_default(&g_u560_5gnetif);

    IP_ADDR4(&dns_addr,
             U560_5GNET_FALLBACK_DNS0,
             U560_5GNET_FALLBACK_DNS1,
             U560_5GNET_FALLBACK_DNS2,
             U560_5GNET_FALLBACK_DNS3);
    dns_setserver(0, &dns_addr);

    IP_ADDR4(&dns_addr,
             U560_5GNET_FALLBACK1_DNS0,
             U560_5GNET_FALLBACK1_DNS1,
             U560_5GNET_FALLBACK1_DNS2,
             U560_5GNET_FALLBACK1_DNS3);
    dns_setserver(1, &dns_addr);
    UNLOCK_TCPIP_CORE();

    u560_5gnet_log_route_and_dns("wan route updated");

    /* Restore gateway advertisement now that IPv4 WAN is available, then
     * notify existing lease holders to renew so they receive the updated
     * upstream DNS and the restored gateway option. */
    dhcp_server_set_wan_mode(DHCP_SERVER_WAN_IPV4);
    dhcp_server_forcerenew_all();
}

static BaseType_t u560_5gnet_bkready_handler(uint32_t pending_mask, void *arg)
{
    BaseType_t higher_priority_task_woken = pdFALSE;

    (void)arg;

    if ((pending_mask & VIRTIO_AMP_NET_BKREADY) == 0U)
    {
        return pdFALSE;
    }

    g_u560_5gnet_bkready_seen = 1U;
    if (g_u560_5gnet_init_waiter != NULL)
    {
        vTaskNotifyGiveFromISR(g_u560_5gnet_init_waiter, &higher_priority_task_woken);
    }

    return higher_priority_task_woken;
}

static BaseType_t u560_5gnet_cpcomm_handler(uint32_t pending_mask, void *arg)
{
    virtio_netif_ctx *ctx = u560_5gnet_get_ctx();
    virtio_net_device *dev = (ctx != NULL) ? ctx->virtio_dev : NULL;
    uint32_t relevant = pending_mask & U560_5GNET_IRQ_MASK;
    uint32_t cpassert = pending_mask & U560_5GNET_CPASSERT_MASK;

    (void)arg;

    if ((pending_mask == 0U) || (dev == NULL))
    {
        return pdFALSE;
    }

    if (g_u560_5gnet_cp_crashed != 0U)
    {
        return pdFALSE;
    }

    g_u560_5gnet_irq_count++;
    g_u560_5gnet_last_pending_mask = pending_mask;
    if ((relevant & VIRTIO_AMP_INT_VRING) != 0U)
    {
        g_u560_5gnet_vring_irq_count++;
    }
    if ((relevant & VIRTIO_AMP_INT_CONFIG) != 0U)
    {
        g_u560_5gnet_config_irq_count++;
    }
    if (cpassert != 0U)
    {
        BaseType_t timer_woken = pdFALSE;

        g_u560_5gnet_cpassert_seen++;

        if (g_u560_5gnet_cp_crashed == 0U)
        {
            g_u560_5gnet_cp_crashed = 1U;
            u560_5gnet_capture_cpassert(dev);

            if (s_cp_crash_timer != NULL)
            {
                (void)xTimerStartFromISR(s_cp_crash_timer, &timer_woken);
            }
        }

        return timer_woken;
    }

    if (relevant != 0U)
    {
        virtio_net_handle_interrupt_status(dev, relevant);
        /* VRING 中断同样覆盖 TX 完成回收（如转发 ACK）；仅当 RX used ring
         * 确有未消费条目时才唤醒输入任务，避免 TX-only 中断空唤醒。 */
        if (virtio_net_rx_pending(dev) != 0)
        {
            virtio_netif_notify_rx(ctx);
        }
#if U560_NET_PATH_DIAG_ENABLE
        else
        {
            /* TX-reclaim-only 中断：丢弃 handle_interrupt_status 刚锚定的
             * IRQ 时间戳，否则 IRQ->取包时延会虚增到下一个 RX 中断。 */
            virtio_net_rx_diag_irq_skip(&dev->rx_diag);
        }
#endif
    }
    return pdFALSE;
}

static void u560_5gnet_capture_cpassert(virtio_net_device *dev)
{
    virtio_amp_cp_assert_info info;

    if (dev == NULL)
    {
        return;
    }

    if (virtio_amp_read_cp_assert_info(&dev->transport, &info) != 0)
    {
        return;
    }

    g_u560_5gnet_cpassert_magic = info.magic;
    g_u560_5gnet_cpassert_time = info.time;
    if (info.valid != 0U)
    {
        memcpy(g_u560_5gnet_cpassert_reason, info.reason_str, sizeof(g_u560_5gnet_cpassert_reason));
    }
    else
    {
        g_u560_5gnet_cpassert_reason[0] = '\0';
    }
}

static void u560_5gnet_init_task(void *arg)
{
    ip4_addr_t any_addr;
    virtio_transport_config transport_config;
    virtio_netif_ctx *ctx;
    virtio_net_device *dev;
    uint32_t bkready_seen;
    int bkready_hook_ret;
    int irq_hook_ret;
    int register_ret;

    (void)arg;

    if (u560_lwip_ensure_ready() != 0)
    {
        io_printf("u560 5gnet: lwip init failed\r\n");
        g_u560_5gnet_ready = 0;
        g_u560_5gnet_start_pending = 0;
        vTaskDelete(NULL);
        return;
    }

    g_u560_5gnet_bkready_seen = 0U;
    g_u560_5gnet_init_waiter = xTaskGetCurrentTaskHandle();
    if (g_u560_5gnet_bkready_hooked == 0)
    {
        bkready_hook_ret = u560_cpcomm_register_handler(VIRTIO_AMP_NET_BKREADY,
                                                        u560_5gnet_bkready_handler,
                                                        NULL);
        if (bkready_hook_ret == 0)
        {
            g_u560_5gnet_bkready_hooked = 1;
        }
        else
        {
            io_printf("u560 5gnet: cpcomm bkready hook failed (%d)\r\n", bkready_hook_ret);
        }
    }

    virtio_amp_init_config(&transport_config,
                           U560_VIRTIO_AMP_REGS_BASE,
                           U560_VIRTIO_AMP_AP2CP_INT_BASE,
                           U560_VIRTIO_AMP_CP2AP_INT_BASE,
                           U560_VIRTIO_AMP_SET_OFFSET,
                           U560_TOPRAM_VIRTIO_VRING_BASE,
                           U560_TOPRAM_VIRTIO_VRING_SIZE,
                           U560_VIRTIO_SHM_BASE,
                           U560_VIRTIO_SHM_SIZE);
    virtio_net_set_default_transport_config(&transport_config);

    IP4_ADDR(&any_addr, 0, 0, 0, 0);
    LOCK_TCPIP_CORE();
    if (netif_add(&g_u560_5gnetif, &any_addr, &any_addr, &any_addr, NULL, virtio_netif_init, tcpip_input) == NULL)
    {
        UNLOCK_TCPIP_CORE();
        virtio_net_clear_default_transport_config();
        g_u560_5gnet_init_waiter = NULL;
        io_printf("u560 5gnet: netif_add failed\r\n");
        g_u560_5gnet_ready = 0;
        g_u560_5gnet_start_pending = 0;
        vTaskDelete(NULL);
        return;
    }
    UNLOCK_TCPIP_CORE();
    virtio_net_clear_default_transport_config();

    ctx = (virtio_netif_ctx *)g_u560_5gnetif.state;
    dev = (ctx != NULL) ? ctx->virtio_dev : NULL;

    if (u560_cp_idle_tx_diag_init() != 0)
    {
        io_printf("u560 5gnet: CP idle TX diagnostic hook failed\\r\\n");
    }

    if (g_u560_5gnet_irq_hooked == 0)
    {
        irq_hook_ret = u560_cpcomm_register_handler(U560_5GNET_CPCOMM_MASK, u560_5gnet_cpcomm_handler, NULL);
        if (irq_hook_ret == 0)
        {
            g_u560_5gnet_irq_hooked = 1;
            io_printf("u560 5gnet: cpcomm irq mask 0x%lx hooked\r\n", (unsigned long)U560_5GNET_CPCOMM_MASK);
        }
        else
        {
            g_u560_5gnet_irq_hooked = 0;
            io_printf("u560 5gnet: cpcomm irq hook failed (%d), using poll fallback\r\n", irq_hook_ret);
        }
    }

    LOCK_TCPIP_CORE();
    netif_set_up(&g_u560_5gnetif);
    netif_set_link_up(&g_u560_5gnetif);
    /* Bind the static DHCPv6 state block so the daemon can run on this
     * interface.  The actual mode (stateless / stateful) is selected later
     * when an IPv6 address is available. */
    dhcp6_set_struct(&g_u560_5gnetif, &g_u560_5gnet_dhcp6);
    UNLOCK_TCPIP_CORE();

    register_ret = u560_netmgr_register_netif_ex(&g_u560_5gnetif,
                                                 U560_NETIF_KIND_5GNET,
                                                 "5gnet",
                                                 U560_NETIF_ROLE_WAN,
                                                 0);
    if (register_ret != 0)
    {
        io_printf("u560 5gnet: netmgr register failed (%d)\r\n", register_ret);
    }

    g_u560_5gnet_ready = 1;

    if (s_cp_crash_timer == NULL)
    {
        s_cp_crash_timer = xTimerCreate("cpcrash",
                                         pdMS_TO_TICKS(1U),
                                         pdFALSE,
                                         NULL,
                                         u560_5gnet_cp_crash_timer_cb);
    }

    u560_5gnet_apply_default_static_config();
    /* Keep this as io_printf: a plain printf("literal") may be folded to puts(). */
    io_printf("u560 5gnet: AUTO_DL_MARKER_VIRTIO_NET branch ready\r\n");

    if (g_u560_5gnet_bkready_seen == 0U)
    {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(U560_5GNET_BKREADY_TIMEOUT_MS));
    }
    g_u560_5gnet_init_waiter = NULL;
    bkready_seen = g_u560_5gnet_bkready_seen;
    io_printf("u560 5gnet: backend %s BKREADY after RESET\r\n",
           (bkready_seen != 0U) ? "reported" : "did not report");

    if (dev != NULL)
    {
        io_printf("u560 5gnet: virtio-net @0x%08lx version=%lu mac=%02x:%02x:%02x:%02x:%02x:%02x\r\n",
               (unsigned long)dev->base,
               (unsigned long)dev->version,
               dev->mac[0], dev->mac[1], dev->mac[2],
               dev->mac[3], dev->mac[4], dev->mac[5]);
    }

    g_u560_5gnet_start_pending = 0;
    vTaskDelete(NULL);
}

int u560_5gnet_start(void)
{
    if ((g_u560_5gnet_ready != 0) || (g_u560_5gnet_start_pending != 0))
    {
        return 0;
    }

    g_u560_5gnet_start_pending = 1;
    if (xTaskCreate(u560_5gnet_init_task,
                    "5gnet_init",
                    U560_5GNET_INIT_TASK_STACK,
                    NULL,
                    U560_5GNET_INIT_TASK_PRIO,
                    NULL) != pdPASS)
    {
        g_u560_5gnet_start_pending = 0;
        return -1;
    }

    return 0;
}

int u560_5gnet_is_ready(void)
{
    return g_u560_5gnet_ready ? 1 : 0;
}

struct netif *u560_5gnet_get_netif(void)
{
    if (g_u560_5gnet_ready == 0)
    {
        return NULL;
    }

    return &g_u560_5gnetif;
}

virtio_net_device *u560_5gnet_get_device(void)
{
    virtio_netif_ctx *ctx;

    if (g_u560_5gnet_ready == 0)
    {
        return NULL;
    }

    ctx = (virtio_netif_ctx *)g_u560_5gnetif.state;
    if (ctx == NULL)
    {
        return NULL;
    }

    return ctx->virtio_dev;
}

void u560_5gnet_get_diag(u560_5gnet_diag_t *diag)
{
    if (diag == NULL)
    {
        return;
    }

    diag->ready = (uint32_t)((g_u560_5gnet_ready != 0) ? 1U : 0U);
    diag->start_pending = (uint32_t)((g_u560_5gnet_start_pending != 0) ? 1U : 0U);
    diag->bkready_seen = g_u560_5gnet_bkready_seen;
    diag->bkready_hooked = (uint32_t)((g_u560_5gnet_bkready_hooked != 0) ? 1U : 0U);
    diag->irq_hooked = (uint32_t)((g_u560_5gnet_irq_hooked != 0) ? 1U : 0U);
    diag->irq_count = g_u560_5gnet_irq_count;
    diag->vring_irq_count = g_u560_5gnet_vring_irq_count;
    diag->config_irq_count = g_u560_5gnet_config_irq_count;
    diag->cpassert_seen = g_u560_5gnet_cpassert_seen;
    diag->cpassert_magic = g_u560_5gnet_cpassert_magic;
    diag->cpassert_time = g_u560_5gnet_cpassert_time;
    diag->last_pending_mask = g_u560_5gnet_last_pending_mask;
    memcpy(diag->cpassert_reason, g_u560_5gnet_cpassert_reason, sizeof(diag->cpassert_reason));
}

/*
 * u560_5gnet_on_ip_ready_apply — configure the WAN netif with addresses from
 * the cellular network.
 *
 * IPv4 path (if ipv4 is non-empty):
 *   - Parse the assigned /30-style address.
 *   - Derive gateway by flipping the last octet (x.y.z.1 <-> x.y.z.2).
 *   - Set addr / netmask / gateway on the lwIP netif.
 *
 * IPv6 path (if ipv6 is non-empty, must be a global unicast address):
 *   - Slot 0: link-local address generated from the MAC via Modified EUI-64
 *             (netif_create_ip6_linklocal_address).
 *   - Slot 1: global unicast address obtained from the network, set directly
 *             to IP6_ADDR_PREFERRED so it is immediately usable without DAD.
 *   - Gateway: the modem is a transparent L2 forwarder with no link-local
 *              address of its own.  The real IPv6 default router is the
 *              upstream ISP router.  After setting up the global address,
 *              nd6_restart_netif() restarts the Router Solicitation cycle;
 *              the ISP router replies with an RA which nd6_input() processes
 *              to populate default_router_list[] automatically.
 *   - SLAAC / DHCPv6: stateless autoconfiguration (SLAAC + DHCPv6-stateless
 *             for DNS/config only) is enabled by default.  When the caller
 *             passes ip_type == "IPV4V6" or "IPV6" the function switches to
 *             stateless.  Stateful DHCPv6 can be requested at runtime by
 *             calling u560_5gnet_enable_dhcp6_stateful().
 */

/*
 * u560_5gnet_parse_ip6_str - accept both standard colon-hex notation and the
 * 16-octet dotted-decimal format that some modems return via AT+CGCONTRDP
 * (e.g. "36.8.132.13.149.48.158.227.24.165.214.243.207.67.87.208").
 *
 * Returns non-zero on success (same convention as ip6addr_aton).
 */
static int u560_5gnet_parse_ip6_str(const char *ipv6_str, ip6_addr_t *out)
{
    /* Fast path: standard colon-hex notation */
    if (ip6addr_aton(ipv6_str, out))
    {
        return 1;
    }

    /* Slow path: 16 decimal octets separated by '.' */
    unsigned int b[16];
    const char *p = ipv6_str;
    int i;

    for (i = 0; i < 16; i++)
    {
        unsigned int val = 0;
        int digits = 0;
        while (*p >= '0' && *p <= '9')
        {
            val = val * 10u + (unsigned int)(*p - '0');
            p++;
            digits++;
        }
        if (digits == 0 || val > 255u)
        {
            return 0;
        }
        b[i] = val;
        if (i < 15)
        {
            if (*p != '.')
            {
                return 0;
            }
            p++;
        }
    }
    if (*p != '\0')
    {
        return 0; /* trailing garbage */
    }

    /* Pack 16 bytes into four 32-bit words (network byte order, use PP_HTONL) */
    IP6_ADDR(out,
        PP_HTONL((b[0]  << 24) | (b[1]  << 16) | (b[2]  << 8) | b[3]),
        PP_HTONL((b[4]  << 24) | (b[5]  << 16) | (b[6]  << 8) | b[7]),
        PP_HTONL((b[8]  << 24) | (b[9]  << 16) | (b[10] << 8) | b[11]),
        PP_HTONL((b[12] << 24) | (b[13] << 16) | (b[14] << 8) | b[15])
    );
    return 1;
}

/*
 * u560_5gnet_inject_ip6_gw_tcpip_cb — runs in tcpip_thread context.
 *
 * The LTE modem never replies to RS/RA (the actual IPv6 default router lives
 * inside the LTE P-GW, accessed via GTP-U — not Ethernet NDP).  We therefore
 * inject a synthetic nd6 default-router entry whose MAC is taken from virtio
 * backend's Ethernet MAC or fallback to fixed MAC.
 * EUI-64 is used to build a plausible link-local address as the nd6 key.
 */
static void u560_5gnet_inject_ip6_gw_tcpip_cb(void *arg)
{
    struct netif        *netif = (struct netif *)arg;
    uint8_t              peer_mac[6];
    ip6_addr_t           ll_gw6;
    const u8_t          *m;
    s8_t                 ri;

    /* Already inside tcpip_thread — no LOCK needed. */
    if ((netif == NULL) ||
        !ip6_addr_isvalid(netif_ip6_addr_state(netif, 1)))
    {
        return;
    }

    /* Primary: source MAC of first received frame — works in IPv6-only mode.
     * This is the virtio backend's Ethernet MAC, valid for any IP version. */
    if (virtio_netif_get_peer_mac(netif, peer_mac) != 0)
    {
        io_printf("u560 5gnet: IPv6 gw inject: peer MAC unknown, "
                    "using fallback bb:bb:bb:bb:bb:bb\r\n");
    }
    (void)virtio_netif_get_peer_mac_or_fallback(netif, peer_mac);

    /* Derive EUI-64 link-local from gateway MAC — this becomes the nd6 key.
     * The MAC stored in ne->lladdr is what actually determines the L2 dest. */
    m = (const u8_t *)peer_mac;
    IP6_ADDR(&ll_gw6,
             PP_HTONL(0xfe800000UL),
             0UL,
             PP_HTONL(((u32_t)(m[0] ^ 0x02U) << 24) |
                       ((u32_t) m[1]           << 16) |
                       ((u32_t) m[2]           <<  8) | 0xffUL),
             PP_HTONL((0xfeUL                  << 24) |
                       ((u32_t) m[3]           << 16) |
                       ((u32_t) m[4]           <<  8) | (u32_t)m[5]));
    ip6_addr_assign_zone(&ll_gw6, IP6_UNICAST, netif);

    ri = nd6_new_router_pub(&ll_gw6, netif);
    if (ri < 0) {
        io_printf("u560 5gnet: IPv6 gw inject: nd6_new_router failed\r\n");
        return;
    }

    default_router_list[ri].invalidation_timer = 0xffffffffU; /* Infinite lifetime */
    {
        struct nd6_neighbor_cache_entry *ne = default_router_list[ri].neighbor_entry;
        if (ne != NULL) {
            memcpy(ne->lladdr, peer_mac, (size_t)netif->hwaddr_len);
            ne->state = ND6_REACHABLE;
            ne->counter.reachable_time = 0xffffffffU; /* Infinite reachable time */
        }
    }

    io_printf("u560 5gnet: IPv6 default router injected slot=%d "
              "mac=%02x:%02x:%02x:%02x:%02x:%02x\r\n",
              (int)ri,
              m[0], m[1], m[2], m[3], m[4], m[5]);
}

static void u560_5gnet_gw6_inject_timer_cb(TimerHandle_t xTimer)
{
    (void)xTimer;
    (void)tcpip_callback(u560_5gnet_inject_ip6_gw_tcpip_cb, &g_u560_5gnetif);
}

static void u560_5gnet_cp_crash_timer_cb(TimerHandle_t xTimer)
{
    (void)xTimer;
    LOCK_TCPIP_CORE();
    netif_set_link_down(&g_u560_5gnetif);
    UNLOCK_TCPIP_CORE();

    io_printf("u560 5gnet: WAN link down due to CP crash:%s\r\n", g_u560_5gnet_cpassert_reason);

    if (sys_monitor_modem_crash_recovery_enabled() != 0)
    {
        io_printf("u560 5gnet: modem crash recovery -> system reboot\r\n");
        sys_monitor_silent_reboot();
    }
}

/* -----------------------------------------------------------------------
 * u560_ip6_route_hook  (LWIP_HOOK_IP6_ROUTE)
 *
 * Both WAN (vi2 = g_u560_5gnetif) and LAN (br1 = g_br_lan_netif) use the
 * same operator-assigned /64 prefix.  Without this hook lwIP's ip6_route()
 * returns whichever netif appears first in NETIF_FOREACH for any destination
 * in that /64 — which may be vi2.  ip6_forward() then detects that the
 * outgoing interface equals the incoming interface (vi2) and silently drops
 * the packet ("do not bounce back on incoming interface"), so internet replies
 * to LAN clients are never forwarded to br1.
 *
 * Policy enforced here:
 *   • dest exactly matches vi2's global address  →  vi2  (local delivery)
 *   • dest is in the shared /64                 →  br1  (LAN forwarding)
 *   • dest is outside the shared /64            →  NULL (default routing)
 * ----------------------------------------------------------------------- */
struct netif *u560_ip6_route_hook(const ip6_addr_t *src, const ip6_addr_t *dest)
{
    (void)src;

    /* Gate: br1 must have a valid global IPv6 address (slot 1).
     * During early start-up, or if IPv6 WAN config has not arrived yet,
     * fall through to lwIP's default routing. */
    if (!ip6_addr_isvalid(netif_ip6_addr_state(&g_br_lan_netif, 1)))
    {
        return NULL;
    }

    /* Is dest in the shared /64?  If not, let default routing handle it. */
    if (!ip6_addr_netcmp(dest, netif_ip6_addr(&g_br_lan_netif, 1)))
    {
        return NULL;
    }

    /* dest is in the shared /64.
     * If it exactly matches vi2's own global address, route to vi2. */
    if (ip6_addr_isvalid(netif_ip6_addr_state(&g_u560_5gnetif, 1)) &&
        ip6_addr_nethostcmp(dest, netif_ip6_addr(&g_u560_5gnetif, 1)))
    {
        return (netif_is_up(&g_u560_5gnetif) &&
                netif_is_link_up(&g_u560_5gnetif))
               ? &g_u560_5gnetif : NULL;
    }

    /* Everything else in this /64 (LAN clients, br1's own address, …) → br1. */
    return (netif_is_up(&g_br_lan_netif) &&
            netif_is_link_up(&g_br_lan_netif))
           ? &g_br_lan_netif : NULL;
}

int u560_nd6_na_is_router(const struct netif *netif)
{
    return (netif == &g_br_lan_netif) &&
           netif_is_up(&g_br_lan_netif) &&
           netif_is_link_up(&g_br_lan_netif) &&
           ip6_addr_isvalid(netif_ip6_addr_state(&g_br_lan_netif, 0));
}

/*
 * u560_5gnet_remove_ipv6_config — remove the WAN global IPv6 address.
 *
 * Called when the network signals that the IPv6 address has been withdrawn
 * (e.g. PDP context reset).  The link-local address (slot 0) is kept so that
 * NDP/ND6 housekeeping continues to work.  Slot 1 (global unicast) is
 * invalidated, IPv6 DNS entries are cleared, and the LAN RA / DHCPv6 servers
 * are stopped.
 */
static void u560_5gnet_remove_ipv6_config(void)
{
    if (s_ip6_gw_inject_timer != NULL)
    {
        (void)xTimerStop(s_ip6_gw_inject_timer, 0);
    }

    /* Stop LAN servers before touching the WAN address so they do not
     * send any more RAs or DHCPv6 replies with a stale prefix. */
    u560_ra_server_deprecate_prefix(1); /* full teardown; also withdraw router */
    u560_ra_server_stop();
    u560_dhcp6_server_stop();

    LOCK_TCPIP_CORE();

    /* Invalidate slot 1 (global unicast); keep slot 0 (link-local). */
    if (ip6_addr_isvalid(netif_ip6_addr_state(&g_u560_5gnetif, 1)))
    {
        netif_ip6_addr_set_state(&g_u560_5gnetif, 1, IP6_ADDR_INVALID);
        io_printf("u560 5gnet: IPv6 global addr removed (slot 1)\r\n");
    }
    nd6_cleanup_netif(&g_u560_5gnetif);

    /* Clear any IPv6 DNS entries. */
    {
        u8_t di;
        for (di = 0U; di < DNS_MAX_SERVERS; di++)
        {
            const ip_addr_t *srv = dns_getserver(di);
            if ((srv != NULL) && IP_IS_V6(srv))
            {
                dns_setserver(di, NULL);
            }
        }
    }

    UNLOCK_TCPIP_CORE();

    io_printf("u560 5gnet: IPv6 config removed\r\n");
}

static void u560_5gnet_apply_ipv6_config(const char *ipv6_str)
{
    ip6_addr_t  global_addr;
    s8_t        chosen_idx;
    int         slot1_was_valid;

    if ((ipv6_str == NULL) || (ipv6_str[0] == '\0'))
    {
        return;
    }

    if (!u560_5gnet_parse_ip6_str(ipv6_str, &global_addr))
    {
        io_printf("u560 5gnet: IPv6 parse failed: %s\r\n", ipv6_str);
        return;
    }

    {
        char parsed_str[IP6ADDR_STRLEN_MAX];
        ip6addr_ntoa_r(&global_addr, parsed_str, sizeof(parsed_str));
        io_printf("u560 5gnet: IPv6 parsed: %s -> %s\r\n", ipv6_str, parsed_str);
    }

    if (!ip6_addr_isglobal(&global_addr))
    {
        io_printf("u560 5gnet: IPv6 addr is not global unicast, skipping: %s\r\n", ipv6_str);
        return;
    }

    LOCK_TCPIP_CORE();

    /* --- Slot 0: link-local ---
     * Only generate from MAC if not already a valid link-local address.
     * Re-creating it on every IP-ready event would reset the EUI-64 address
     * unnecessarily and restart DAD. */
    if (!ip6_addr_isvalid(netif_ip6_addr_state(&g_u560_5gnetif, 0)) ||
        !ip6_addr_islinklocal(netif_ip6_addr(&g_u560_5gnetif, 0)))
    {
        netif_create_ip6_linklocal_address(&g_u560_5gnetif, 1 /* from MAC */);
        netif_ip6_addr_set_state(&g_u560_5gnetif, 0, IP6_ADDR_PREFERRED);
    }

    /* --- Slot 1: global unicast ---
     * If slot 1 already holds a valid address (e.g. address changed after
     * handover), invalidate it first so netif_add_ip6_address() can reuse
     * the slot without exhausting the address table. */
    ip6_addr_assign_zone(&global_addr, IP6_UNICAST, &g_u560_5gnetif);
    slot1_was_valid = ip6_addr_isvalid(netif_ip6_addr_state(&g_u560_5gnetif, 1));
    if (slot1_was_valid)
    {
        netif_ip6_addr_set_state(&g_u560_5gnetif, 1, IP6_ADDR_INVALID);
        nd6_cleanup_netif(&g_u560_5gnetif);
    }

    chosen_idx = -1;
    if (netif_add_ip6_address(&g_u560_5gnetif, &global_addr, &chosen_idx) == ERR_OK &&
        chosen_idx >= 0)
    {
        /* Mark preferred immediately; no DAD needed on a P2P cellular link */
        netif_ip6_addr_set_state(&g_u560_5gnetif, chosen_idx, IP6_ADDR_PREFERRED);
        char addr_str[IP6ADDR_STRLEN_MAX];
        ip6addr_ntoa_r(&global_addr, addr_str, sizeof(addr_str));
        io_printf("u560 5gnet: IPv6 global addr %s: %s (slot %d)\r\n",
                  slot1_was_valid ? "updated" : "set", addr_str, (int)chosen_idx);
    }
    else
    {
        io_printf("u560 5gnet: netif_add_ip6_address failed for %s\r\n", ipv6_str);
        UNLOCK_TCPIP_CORE();
        return;
    }

    /* --- Enable SLAAC + stateless DHCPv6 (RFC 3736) for DNS config --- */
    if (netif_dhcp6_data(&g_u560_5gnetif) == NULL)
    {
        dhcp6_set_struct(&g_u560_5gnetif, &g_u560_5gnet_dhcp6);
    }
    (void)dhcp6_enable_stateless(&g_u560_5gnetif);

    nd6_restart_netif(&g_u560_5gnetif);

    UNLOCK_TCPIP_CORE();

    /* --- Set IPv6 fallback DNS --- */
    {
        ip_addr_t dns6;
        /* China Telecom: 2400:3200::1 */
        IP6_ADDR(ip_2_ip6(&dns6), PP_HTONL(0x24003200UL), 0UL, 0UL, PP_HTONL(1UL));
        IP_SET_TYPE_VAL(dns6, IPADDR_TYPE_V6);

        LOCK_TCPIP_CORE();
        if (ip4_addr_isany_val(*netif_ip4_addr(&g_u560_5gnetif)))
        {
            /* IPv6-only: set both DNS slots to IPv6 */
            ip_addr_t dns6b;
            dns_setserver(0, &dns6);
            IP6_ADDR(ip_2_ip6(&dns6b), PP_HTONL(0x20014860UL), PP_HTONL(0x4860UL), 0UL, PP_HTONL(0x8888UL));
            IP_SET_TYPE_VAL(dns6b, IPADDR_TYPE_V6);
            dns_setserver(1, &dns6b);
        }
        else
        {
            /* Dual-stack: keep slots 0/1 for IPv4 DNS, use upper slots for IPv6. */
            dns_setserver(2, &dns6);
        }
        UNLOCK_TCPIP_CORE();
    }

    /* --- Start or restart RA server and DHCPv6 server on LAN ---
     * Extract /64 prefix from the WAN global address (upper 64 bits).
     * When the address changes (slot1_was_valid), stop existing servers
     * before re-starting so they pick up the new prefix. */
    {
        ip6_addr_t prefix64;
        ip6_addr_copy(prefix64, global_addr);
        prefix64.addr[2] = 0;
        prefix64.addr[3] = 0;

        if (slot1_was_valid)
        {
            u560_ra_server_deprecate_prefix(0); /* prefix changing; keep router alive */
            u560_ra_server_stop();
            if (s_dhcpv6_lan_mode)
            {
                u560_dhcp6_server_stop();
            }
        }

        u560_ra_server_start(&g_br_lan_netif, &prefix64, (int)s_dhcpv6_lan_mode);
        if (s_dhcpv6_lan_mode)
        {
            (void)u560_dhcp6_server_start(&g_br_lan_netif, &prefix64, 100U, 200U);
            u560_dhcp6_server_set_stateful(1);
        }
    }

    /* Schedule ARP-bootstrap of the IPv6 default route 300 ms from now.
     * The LTE modem does not respond to RS; the route is injected statically
     */ 
    if (s_ip6_gw_inject_timer == NULL) {
        s_ip6_gw_inject_timer = xTimerCreate("gw6inj",
                                              pdMS_TO_TICKS(300U),
                                              pdFALSE,
                                              NULL,
                                              u560_5gnet_gw6_inject_timer_cb);
    }
    if (s_ip6_gw_inject_timer != NULL) {
        xTimerStart(s_ip6_gw_inject_timer, 0);
    }
}

/*
 * Switch the WAN interface to stateful DHCPv6 (IA_NA) instead of the default
 * SLAAC + stateless-DHCPv6.  Call after u560_cellular_manager_on_ip_ready()
 * when stateful mode is required (e.g. from web UI setting).
 */
void u560_5gnet_enable_dhcp6_stateful(void)
{
    if (g_u560_5gnet_ready == 0)
    {
        return;
    }

    LOCK_TCPIP_CORE();
    dhcp6_disable(&g_u560_5gnetif);
    if (netif_dhcp6_data(&g_u560_5gnetif) == NULL)
    {
        dhcp6_set_struct(&g_u560_5gnetif, &g_u560_5gnet_dhcp6);
    }
    (void)dhcp6_enable_stateful(&g_u560_5gnetif);
    UNLOCK_TCPIP_CORE();

    /* Switch RA to stateful (M=1) and start DHCPv6 server on LAN */
    u560_ra_server_set_stateful(1);
    {
        ip6_addr_t prefix64;
        const ip6_addr_t *wan_addr = netif_ip6_addr(&g_u560_5gnetif, 1);
        if (wan_addr != NULL)
        {
            ip6_addr_copy(prefix64, *wan_addr);
            prefix64.addr[2] = 0;
            prefix64.addr[3] = 0;
            (void)u560_dhcp6_server_start(&g_br_lan_netif, &prefix64, 100U, 200U);
            /* MUST set stateful=1 so dhcp6_server_recv() accepts SOLICIT/REQUEST.
             * Without this call s_stateful stays 0 and all client messages are
             * silently dropped (the !s_stateful guard in dhcp6_server_recv). */
            u560_dhcp6_server_set_stateful(1);
        }
    }

    io_printf("u560 5gnet: switched to stateful DHCPv6\r\n");
}

int u560_net_session_ready(const char *apn,
                                        const char *ip_type,
                                        int cid,
                                        const char *ipv4,
                                        const char *ipv6)
{
    int ipv4_ok = 0;
    int ipv6_ok = 0;
    int dhcp_force_renew = 0;

    (void)apn;
    (void)ip_type;
    (void)cid;

    if (g_u560_5gnet_ready == 0)
    {
        return -1;
    }

    LOCK_TCPIP_CORE();
    s_pdp_generation++;
    s_pdp_cid = cid;
    s_pdp_families = 0U;
    UNLOCK_TCPIP_CORE();

    /* ---- IPv4 ---- */
    if ((ipv4 != NULL) && (ipv4[0] != '\0'))
    {
        ip4_addr_t ipaddr4;
        ip4_addr_t netmask4;
        ip4_addr_t gateway4;

        if (!ip4addr_aton(ipv4, &ipaddr4))
        {
            io_printf("u560 5gnet: IPv4 parse failed: %s\r\n", ipv4);
        }
        else
        {
            IP4_ADDR(&netmask4, 255, 255, 255, 0);
            if (u560_5gnet_build_gateway(&ipaddr4, &gateway4) != 0)
            {
                io_printf("u560 5gnet: IPv4 gateway build failed\r\n");
            }
            else if (u560_5gnet_apply_ipv4_config(&ipaddr4, &netmask4, &gateway4, "dial") != 0)
            {
                u560_system_time_notify_network_ready(0);
                io_printf("u560 5gnet: failed to apply IPv4 %s\r\n", ipv4);
            }
            else
            {
                u560_5gnet_apply_wan_route_and_dns(&gateway4);
                u560_system_time_notify_network_ready(1);
                /* Apply UI-configured MTU to both WAN and LAN interfaces so
                 * the RA MTU option and lwIP path MTU match the user setting. */
                {
                    u16_t ui_mtu = 1500U;
                    LOCK_TCPIP_CORE();
                    g_u560_5gnetif.mtu    = ui_mtu;
                    g_br_lan_netif.mtu    = ui_mtu;
#if defined(ENABLE_U560_ETHERNET) && (ENABLE_U560_ETHERNET == 1)
                    g_eth_netif.mtu       = ui_mtu;
#endif
                    UNLOCK_TCPIP_CORE();
                }
                io_printf("u560 5gnet: applied IPv4 %s\r\n", ipv4);
                ipv4_ok = 1;
            }
        }
    }
    else if (ipv4 != NULL)
    {
        /* IPv4 address removed: reset WAN netif address to 0.0.0.0 and
         * clear IPv4 DNS entries. DHCP stays in local no-WAN mode until
         * IPv4 returns or IPv6-only is confirmed. */
        ip4_addr_t zero;
        ip4_addr_set_any(&zero);
        LOCK_TCPIP_CORE();
        netif_set_addr(&g_u560_5gnetif, &zero, &zero, &zero);
        {
            u8_t di;
            for (di = 0U; di < DNS_MAX_SERVERS; di++)
            {
                const ip_addr_t *srv = dns_getserver(di);
                if ((srv != NULL) && IP_IS_V4(srv))
                {
                    dns_setserver(di, NULL);
                }
            }
        }
        UNLOCK_TCPIP_CORE();
        io_printf("u560 5gnet: IPv4 address removed\r\n");
        dhcp_server_set_wan_mode(DHCP_SERVER_WAN_NO_WAN);
        dhcp_force_renew = 1;
    }

    /* ---- IPv6 ---- */
    if ((ipv6 != NULL) && (ipv6[0] != '\0'))
    {
        u560_5gnet_apply_ipv6_config(ipv6);
        ipv6_ok = 1;
    }
    else if (ipv6 != NULL)
    {
        io_printf("u560 5gnet: IPv6 global address removed\r\n");
        /* IPv6 address removed: clear global addr (slot 1), stop LAN servers */
        u560_5gnet_remove_ipv6_config();
    }

    /* IPv6-only: netif_set_default and network-ready notification were not
     * triggered by the IPv4 path.  Set them now so routing and NTP work. */
    if ((ipv4_ok == 0) && (ipv6_ok == 1))
    {
        LOCK_TCPIP_CORE();
        netif_set_default(&g_u560_5gnetif);
        UNLOCK_TCPIP_CORE();
        u560_system_time_notify_network_ready(1);
        u560_5gnet_log_route_and_dns("wan route updated (ipv6-only)");

        /* Suppress the IPv4 default-gateway option in DHCP replies so that
         * LAN clients do not receive IPv4 gateway/DNS options for an
         * IPv6-only WAN path.
         * Force-renew existing leases so they immediately pick up the change. */
        dhcp_server_set_wan_mode(DHCP_SERVER_WAN_IPV6_ONLY);
        dhcp_force_renew = 1;
    }

    if ((ipv4_ok == 0) && (ipv6_ok == 0))
    {
        u560_system_time_notify_network_ready(0);
        dhcp_server_set_wan_mode(DHCP_SERVER_WAN_NO_WAN);
        dhcp_server_forcerenew_all();
        return -2;
    }

    if (dhcp_force_renew != 0)
    {
        dhcp_server_forcerenew_all();
    }

    LOCK_TCPIP_CORE();
    s_pdp_families = (ipv4_ok ? 1U : 0U) | (ipv6_ok ? 2U : 0U);
    UNLOCK_TCPIP_CORE();

    return 0;
}

/*
 * Set the DHCPv6 LAN distribution mode.
 * 0 = stateless SLAAC (default), 1 = stateful (DHCPv6 IA_NA pool).
 * Call from mifi_webserver_init() after loading persistent config so the
 * correct mode is used when WAN IPv6 comes up.
 */
void u560_5gnet_set_dhcpv6_lan_mode(uint8_t mode)
{
    s_dhcpv6_lan_mode = mode;
}
