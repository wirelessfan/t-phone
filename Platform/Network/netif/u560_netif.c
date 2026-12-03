/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_netif.c
Description : U560 network interface and bridge management.
History:
***************************************************************************/

#include "u560_netif.h"
#include "u560_lwip_init.h"
#include "u560_netmgr.h"
#include "dhcp_server.h"
#include "u560_ra_server.h"
#include "mod_network_config.h"
#include "nand_lfs_port.h"
#include "lfs.h"
#include "nat.h"
#include "net_config.h"

#include "basic_io.h"

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "lwip/ip4_addr.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/tcpip.h"
#include "netif/etharp.h"
#include "netif/ethernet.h"
#include "netif/bridgeif.h"  
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
#include "usb_rndis_core.h"
#include "usb_rndis_netif.h"
#endif

#if LWIP_IPV6
#include "lwip/ethip6.h"
#endif
#include <stdint.h>
#include <stdio.h>
#include <stddef.h>
#include <string.h>

/* Minimal mirror of bridgeif's internal private state — only the fields we
 * need to walk the port list and access the FDB pointer.  The layout must
 * stay in sync with bridgeif_private_t in bridgeif.c. */
typedef struct {
    struct netif *bridge;
    struct netif *port_netif;
    uint8_t       port_num;
} u560_br_port_t;

typedef struct {
    struct netif  *netif;
    uint8_t        ethaddr[6];
    uint8_t        max_ports;
    uint8_t        num_ports;
    u560_br_port_t *ports;
    uint16_t       max_fdbs_entries;
    void          *fdbs;
    uint16_t       max_fdbd_entries;
    void          *fdbd;
} u560_br_priv_t;

#define U560_BR_MAX_PORTS_SANITY 8u

#ifdef CONFIG_NET_NAT_HASH
extern void u560_idle_hook_register(void (*hook)(void *), void *arg);
#endif

static int u560_netif_ptr_is_sane(const void *ptr)
{
    uintptr_t addr = (uintptr_t)ptr;

    if (addr == 0u) {
        return 0;
    }

    if ((addr >= 0x20000000u) && (addr < 0x20900000u)) {
        return 1;
    }
    if ((addr >= 0x51700000u) && (addr < 0x52000000u)) {
        return 1;
    }
    if ((addr >= 0x60200000u) && (addr < 0x60300000u)) {
        return 1;
    }
    if ((addr >= 0x80800000u) && (addr < 0x80900000u)) {
        return 1;
    }

    return 0;
}

static u560_br_priv_t *u560_netif_get_bridge_priv(void)
{
    u560_br_priv_t *br = (u560_br_priv_t *)g_br_lan_netif.state;

    if (!u560_netif_ptr_is_sane(br)) {
        return NULL;
    }
    if ((br->max_ports == 0u) || (br->max_ports > U560_BR_MAX_PORTS_SANITY)) {
        return NULL;
    }
    if (br->num_ports > br->max_ports) {
        return NULL;
    }
    if (!u560_netif_ptr_is_sane(br->ports)) {
        return NULL;
    }

    return br;
}

static int u560_netif_is_usb_or_wifi_port(const struct netif *netif)
{
    if (netif == NULL) {
        return 0;
    }

    if ((netif->name[0] == 'u') || ((netif->name[0] == 'r') && (netif->name[1] == 'n'))) {
        return 1;
    }

    if (netif->name[0] == 'w') {
        return 1;
    }

    return 0;
}

static const char *u560_netif_port_conn_type(const struct netif *netif)
{
    char n0;
    char n1;

    if (netif == NULL) {
        return "ETH";
    }

    n0 = netif->name[0];
    n1 = netif->name[1];

    if (n0 == 'w') {
        return "WLAN";
    }
    if ((n0 == 'u') || ((n0 == 'r') && (n1 == 'n'))) {
        return "USB";
    }

    return "ETH";
}

static int u560_netif_wlan_sta_associated(const uint8_t mac[6])
{
    (void)mac;
    return 0;
}

static int u560_netif_get_connected_client_info(const uint8_t mac[6],
                                           char *conn_type,
                                           size_t conn_type_len)
{
    const char *type = "WLAN";
    int connected = u560_netif_wlan_sta_associated(mac);
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
    /* USB link state outlives an idle host's bridge FDB entry. */
    static const uint8_t ecm_host_mac[6] = { 0x20U, 0x89U, 0x84U,
                                              0x6aU, 0x96U, 0xabU };
    if (u560_usb_rndis_netif_is_usb_ready() &&
        u560_usb_rndis_netif_is_host_connected() &&
        ((memcmp(mac, usb_rndis_get_mac_address(), 6U) == 0) ||
         (memcmp(mac, ecm_host_mac, sizeof(ecm_host_mac)) == 0)))
    {
        connected = 1;
        type = "USB";
    }
#endif
    if (!connected) {
        return 0;
    }

    if ((conn_type != NULL) && (conn_type_len > 0u)) {
        strncpy(conn_type, type, conn_type_len - 1u);
        conn_type[conn_type_len - 1u] = '\0';
    }
    return 1;
}



struct netif g_br_lan_netif;
struct netif g_wifi_netif;


static void u560_netif_set_default_boot_addr(ip4_addr_t *ip, ip4_addr_t *mask, ip4_addr_t *gw)
{
    IP4_ADDR(ip, MOD_LAN_OCTET0, MOD_LAN_OCTET1,
             MOD_DHCP_DEFAULT_SUBNET, MOD_LAN_HOST_ADDR);
    IP4_ADDR(mask, MOD_LAN_MASK_OCTET0, MOD_LAN_MASK_OCTET1,
             MOD_LAN_MASK_OCTET2, MOD_LAN_MASK_OCTET3);
    *gw = *ip;
}

bridgeif_initdata_t br_init = {
     .ethaddr.addr = { 0x02u, 0x00u, 0xBBu, 0x00u, 0x00u, 0x01u },
    .max_ports = 4,                // 桥接最大端口数（LAN1+LAN2）
    .max_fdb_dynamic_entries = 16, // MAC 动态条目数
    .max_fdb_static_entries = 128 // MAC 静态条目数

};



err_t u560_netif_init(void)
{
    u560_lwip_ensure_ready();
    return ERR_OK;
}
err_t u560_netif_start(void)
{
    ip4_addr_t lan_ip;
    ip4_addr_t lan_mask;
    ip4_addr_t lan_gw;

    u560_netif_set_default_boot_addr(&lan_ip, &lan_mask, &lan_gw);

    if (netif_add(&g_br_lan_netif, &lan_ip, &lan_mask, &lan_gw, &br_init,
                  bridgeif_init, netif_input) == NULL) {
        return ERR_IF;
    }
    io_printf("[u560_netif] bridge direct mode=%u\r\n",
              (unsigned)BRIDGEIF_PORT_NETIFS_OUTPUT_DIRECT);
    //netif_set_default(&g_br_lan_netif);

#if LWIP_IPV6
    netif_create_ip6_linklocal_address(&g_br_lan_netif, 1);
    g_br_lan_netif.ip6_autoconfig_enabled = 0;
#if LWIP_IPV6_SEND_ROUTER_SOLICIT
    g_br_lan_netif.rs_count = 0;
#endif
#endif

    if (u560_netmgr_register_netif_ex(&g_br_lan_netif,
                                      U560_NETIF_KIND_BR_LAN,
                                      "br-lan",
                                      U560_NETIF_ROLE_LAN,
                                      1) != 0) {
        return ERR_IF;
    }

    netif_set_up(&g_br_lan_netif);
    netif_set_link_up(&g_br_lan_netif); 

#if LWIP_IPV6 && LWIP_IPV6_SEND_ROUTER_SOLICIT
    g_br_lan_netif.rs_count = 0;
#endif
    u560_ra_server_attach(&g_br_lan_netif);

    if (dhcp_server_start(&g_br_lan_netif) == 0) {
        io_printf("[u560_netif] DHCP server started on %c%c%d\r\n",
                g_br_lan_netif.name[0], g_br_lan_netif.name[1], g_br_lan_netif.num);
    } else {
        io_printf("[u560_netif] DHCP server start failed on %c%c%d\r\n",
                g_br_lan_netif.name[0], g_br_lan_netif.name[1], g_br_lan_netif.num);
    } 

    nat_enable(&g_br_lan_netif);
    if (net_config_firewall_load() != 0)
    {
        io_printf("[u560_netif] firewall defaults active\r\n");
    }
    net_config_nat_load();

#ifdef CONFIG_NET_NAT_HASH
    u560_idle_hook_register(nat_idle_hook, &g_br_lan_netif);
#endif
    
    return ERR_OK;
}

err_t u560_netif_reconfig_lan_addr(const char *ip_text, const char *mask_text)
{
    ip4_addr_t ip;
    ip4_addr_t mask;
    ip4_addr_t gw;

    if ((ip_text == NULL) || (mask_text == NULL)) {
        return ERR_ARG;
    }

    if (!ip4addr_aton(ip_text, &ip) || !ip4addr_aton(mask_text, &mask)) {
        return ERR_VAL;
    }

    dhcp_server_stop();

    gw = ip;
    LOCK_TCPIP_CORE();
    netif_set_addr(&g_br_lan_netif, &ip, &mask, &gw);
    UNLOCK_TCPIP_CORE();

    if (dhcp_server_start(&g_br_lan_netif) == 0) {
        io_printf("[u560_netif] DHCP server restarted on %c%c%d\r\n",
                g_br_lan_netif.name[0], g_br_lan_netif.name[1], g_br_lan_netif.num);
    } else {
        io_printf("[u560_netif] DHCP server restart failed on %c%c%d\r\n",
                g_br_lan_netif.name[0], g_br_lan_netif.name[1], g_br_lan_netif.num);
    } 
    return ERR_OK;
}

int u560_netif_has_active_client_port(void)
{
    u560_br_priv_t *br;
    uint8_t i;

    if (g_br_lan_netif.state == NULL) {
        return 0;
    }

    br = (u560_br_priv_t *)g_br_lan_netif.state;
    for (i = 0u; i < br->num_ports; i++) {
        struct netif *port_netif = br->ports[i].port_netif;

        if (!u560_netif_is_usb_or_wifi_port(port_netif)) {
            continue;
        }

        if (netif_is_up(port_netif) && netif_is_link_up(port_netif)) {
            return 1;
        }
    }

    return 0;
}

const char *u560_netif_get_conn_type(const uint8_t mac[6])
{
    u560_br_priv_t    *br;
    struct eth_addr    eth_mac;
    bridgeif_portmask_t pmask;
    uint8_t i;

    if (mac == NULL) {
        return "ETH";
    }

    br = u560_netif_get_bridge_priv();
    if ((br == NULL) || !u560_netif_ptr_is_sane(br->fdbd)) {
        return "ETH";
    }
    memcpy(eth_mac.addr, mac, 6u);

    /* bridgeif_fdb_get_dst_ports returns which port(s) should receive frames
     * destined for this MAC — i.e. which port it was *learned* on. */
    pmask = bridgeif_fdb_get_dst_ports(br->fdbd, &eth_mac);
    if (pmask == 0u || pmask == BR_FLOOD) {
        return "ETH"; /* not yet learned — default to ETH */
    }

    /* Find the matching port and map its netif to a connection type */
    for (i = 0u; i < br->num_ports; i++) {
        if ((pmask & ((bridgeif_portmask_t)1u << i)) == 0u) {
            continue;
        }
        struct netif *port_netif = br->ports[i].port_netif;

        if (!u560_netif_ptr_is_sane(port_netif)) {
            continue;
        }
        if (port_netif == NULL) {
            continue;
        }
        /* Match by netif name prefix: vi=virtual(usb rndis), wl=wifi, e0=eth */
        {
            const char n0 = port_netif->name[0];
            const char n1 = port_netif->name[1];
            if (n0 == 'e') {           /* e0 = Ethernet */
                return "ETH";
            } else if (n0 == 'w' || (n0 == 'w' && n1 == 'l')) { /* wl = WiFi */
                return "WLAN";
            } else if (n0 == 'u' || (n0 == 'r' && n1 == 'n')) { /* USB RNDIS */
                return "USB";
            }
        }
    }
    return "ETH";
}

int u560_netif_get_learned_client_info(const uint8_t mac[6],
                                       char *conn_type,
                                       size_t conn_type_len)
{
    u560_br_priv_t     *br;
    struct eth_addr     eth_mac;
    bridgeif_portmask_t pmask;
    uint8_t i;

    if (mac == NULL) {
        return 0;
    }

    br = u560_netif_get_bridge_priv();
    if ((br == NULL) || !u560_netif_ptr_is_sane(br->fdbd)) {
        return u560_netif_get_connected_client_info(mac, conn_type, conn_type_len);
    }

    memcpy(eth_mac.addr, mac, 6u);
    pmask = bridgeif_fdb_get_dst_ports(br->fdbd, &eth_mac);
    if ((pmask == 0u) || (pmask == BR_FLOOD)) {
        return u560_netif_get_connected_client_info(mac, conn_type, conn_type_len);
    }

    for (i = 0u; i < br->num_ports; i++) {
        struct netif *port_netif;
        const char *type;

        if ((pmask & ((bridgeif_portmask_t)1u << i)) == 0u) {
            continue;
        }

        port_netif = br->ports[i].port_netif;
        if (!u560_netif_ptr_is_sane(port_netif) || (port_netif == NULL)) {
            continue;
        }

        if (!netif_is_up(port_netif) || !netif_is_link_up(port_netif)) {
            return 0;
        }

        type = u560_netif_port_conn_type(port_netif);
        if ((strcmp(type, "WLAN") == 0) &&
            (u560_netif_wlan_sta_associated(mac) == 0)) {
            return 0;
        }

        if ((conn_type != NULL) && (conn_type_len > 0u)) {
            strncpy(conn_type, type, conn_type_len - 1u);
            conn_type[conn_type_len - 1u] = '\0';
        }
        return 1;
    }

    return 0;
}

/* Local mirrors of the bridgeif FDB types (must match lwIP's bridgeif_fdb.c) */
typedef struct bridgeif_dfdb_entry_s {
  uint8_t used;
  uint8_t port;
  uint32_t ts;
  struct eth_addr addr;
} bridgeif_dfdb_entry_t;

typedef struct bridgeif_dfdb_s {
  uint16_t max_fdb_entries;
  bridgeif_dfdb_entry_t *fdb;
} bridgeif_dfdb_t;

int u560_netif_get_wlan_fdb_client_count(void)
{
    u560_br_priv_t *br;
    bridgeif_dfdb_t *fdb;
    int count = 0;
    uint16_t i;

    if (g_br_lan_netif.state == NULL) {
        return 0;
    }

    br = (u560_br_priv_t *)g_br_lan_netif.state;
    if (br->fdbd == NULL) {
        return 0;
    }

    fdb = (bridgeif_dfdb_t *)br->fdbd;
    if (fdb == NULL || fdb->fdb == NULL) {
        return 0;
    }

    for (i = 0; i < fdb->max_fdb_entries; i++) {
        bridgeif_dfdb_entry_t *e = &fdb->fdb[i];
        struct netif *port_netif;

        if (!e->used || e->ts == 0) {
            continue;
        }
        if ((uint16_t)e->port >= br->num_ports) {
            continue;
        }
        port_netif = br->ports[e->port].port_netif;
        if (port_netif == NULL) {
            continue;
        }
        if (!netif_is_up(port_netif) || !netif_is_link_up(port_netif)) {
            continue;
        }
        if ((port_netif->name[0] == 'w') &&
            (u560_netif_wlan_sta_associated(e->addr.addr) != 0)) {
            count++;
        }
    }

    return count;
}
