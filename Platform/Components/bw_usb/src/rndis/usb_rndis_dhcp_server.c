/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_rndis_dhcp_server.c
Description : DHCP server for the USB RNDIS interface.
History:
***************************************************************************/

#include "usb_cdc_handle.h"

#if (U560_USB_RNDIS_MODE == U560_USB_RNDIS_MODE_STANDALONE)

#include "usb_rndis_dhcp_server.h"

#include "basic_io.h"
#include "usb_rndis_core.h"

#include "lwipopts.h"
#include "lwip/ip_addr.h"
#include "lwip/err.h"
#include "lwip/udp.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"
#include "lwip/sys.h"
#include "lwip/etharp.h"
#include "lwip/pbuf.h"
#include "lwip/tcpip.h"

#include <string.h>

/* DHCP message type */
#define DHCP_DISCOVER       1
#define DHCP_OFFER          2
#define DHCP_REQUEST        3
#define DHCP_DECLINE        4
#define DHCP_ACK            5
#define DHCP_NAK            6
#define DHCP_RELEASE        7
#define DHCP_INFORM         8
#define DHCP_FORCERENEW     9

#define NUM_DHCP_ENTRY      1
#define DHCP_ENTRY_INDEX    0
#define INFINITE_TIME       0xFFFFFFFF
#define DHCP_LEASE_TIME     (INFINITE_TIME)
#define DHCP_RENEWAL_TIME(T)       ((T) * 1 / 2)
#define DHCP_REBINDING_TIME(T)     ((T) * 7 / 8)

/* DHCP options */
enum DHCP_OPTIONS
{
    DHCP_PAD                    = 0,
    DHCP_SUBNETMASK             = 1,
    DHCP_ROUTER                 = 3,
    DHCP_DNSSERVER              = 6,
    DHCP_HOSTNAME               = 12,
    DHCP_DNSDOMAIN              = 15,
    DHCP_MTU                    = 26,
    DHCP_BROADCAST              = 28,
    DHCP_PERFORMROUTERDISC      = 31,
    DHCP_STATICROUTE            = 33,
    DHCP_NISDOMAIN              = 40,
    DHCP_NISSERVER              = 41,
    DHCP_NTPSERVER              = 42,
    DHCP_VENDOR                 = 43,
    DHCP_IPADDRESS              = 50,
    DHCP_LEASETIME              = 51,
    DHCP_OPTIONSOVERLOADED      = 52,
    DHCP_MESSAGETYPE            = 53,
    DHCP_SERVERID               = 54,
    DHCP_PARAMETERREQUESTLIST   = 55,
    DHCP_MESSAGE                = 56,
    DHCP_MAXMESSAGESIZE         = 57,
    DHCP_RENEWALTIME            = 58,
    DHCP_REBINDTIME             = 59,
    DHCP_CLASSID                = 60,
    DHCP_CLIENTID               = 61,
    DHCP_USERCLASS              = 77,
    DHCP_FQDN                   = 81,
    DHCP_DNSSEARCH              = 119,
    DHCP_CSR                    = 121,
    DHCP_MSCSR                  = 249,
    DHCP_END                    = 255
};

typedef struct
{
    uint8_t  dp_op;
    uint8_t  dp_htype;
    uint8_t  dp_hlen;
    uint8_t  dp_hops;
    uint32_t dp_xid;
    uint16_t dp_secs;
    uint16_t dp_flags;
    uint8_t  dp_ciaddr[4];
    uint8_t  dp_yiaddr[4];
    uint8_t  dp_siaddr[4];
    uint8_t  dp_giaddr[4];
    uint8_t  dp_chaddr[16];
    uint8_t  dp_legacy[192];
    uint8_t  dp_magic[4];
    uint8_t  dp_options[128];
} DHCP_TYPE;

typedef struct dhcp_entry
{
    uint8_t  mac[6];
    uint8_t  addr[4];
    uint8_t  subnet[4];
    uint32_t lease;
} dhcp_entry_t;

typedef struct dhcp_config
{
    uint8_t       addr[4];
    uint8_t       baddr[4];
    uint16_t      port;
    uint8_t       dns1[4];
    uint8_t       dns2[4];
    int           num_entry;
    dhcp_entry_t *entries;
} dhcp_config_t;

static dhcp_entry_t entries[NUM_DHCP_ENTRY] =
{
    /* mac    ip address        subnet mask        lease time */
    { {0}, {192,168,7,10}, {255,255,255,0}, DHCP_LEASE_TIME },
    /*
    { {0}, {192,168,7,11}, {255,255,255,0}, 24 * 60 * 60 },
    { {0}, {192,168,7,12}, {255,255,255,0}, 24 * 60 * 60 }
    */
};

static dhcp_config_t dhcp_config =
{
    {192,168,7,1},
    {192,168,7,255},
    67,
    {223,5,5,5},
    {8,8,8,8},
    NUM_DHCP_ENTRY,
    entries
};

static DHCP_TYPE dhcp_data;
static dhcp_config_t *config = &dhcp_config;
static char magic_cookie[] = {0x63, 0x82, 0x53, 0x63};

static struct udp_pcb *pcb = NULL;
static struct netif *s_netif = NULL;
static int s_running = 0;
static uint8_t s_last_mac[6];
static uint32_t s_last_ip = 0;
static int s_last_valid = 0;

static dhcp_entry_t *entry_by_ip(uint32_t ip)
{
    int i;

    for (i = 0; i < config->num_entry; i++) {
        if (*(uint32_t *)config->entries[i].addr == ip) {
            return &config->entries[i];
        }
    }
    return NULL;
}

static dhcp_entry_t *entry_by_mac(uint8_t *mac)
{
    int i;

    for (i = 0; i < config->num_entry; i++) {
        if (memcmp(config->entries[i].mac, mac, 6) == 0) {
            return &config->entries[i];
        }
    }
    return NULL;
}

static __inline uint8_t is_vacant(dhcp_entry_t *entry)
{
    return memcmp("\0\0\0\0\0\0", entry->mac, 6) == 0;
}

static dhcp_entry_t *vacant_address(void)
{
    int i;

    for (i = 0; i < config->num_entry; i++) {
        if (is_vacant(config->entries + i)) {
            return config->entries + i;
        }
    }
    return NULL;
}

static __inline void free_entry(dhcp_entry_t *entry)
{
    memset(entry->mac, 0, 6);
}

static uint8_t *find_dhcp_option(uint8_t *attrs, int size, uint8_t attr)
{
    int i = 0;

    while ((i + 1) < size) {
        int next = i + attrs[i + 1] + 2;

        if (next > size) {
            return NULL;
        }
        if (attrs[i] == attr) {
            return attrs + i;
        }
        i = next;
    }
    return NULL;
}

static int fill_options(void *dest,
                        uint8_t msg_type,
                        const char *domain,
                        uint32_t dns1,
                        uint32_t dns2,
                        int lease_time,
                        uint32_t serverid,
                        uint32_t router,
                        uint32_t subnet)
{
    uint8_t *ptr = (uint8_t *)dest;

    /* ACK message type */
    *ptr++ = DHCP_MESSAGETYPE;
    *ptr++ = 1;
    *ptr++ = msg_type;

    /* dhcp server identifier */
    *ptr++ = DHCP_SERVERID;
    *ptr++ = 4;
    *(uint32_t *)ptr = serverid;
    ptr += 4;

    /* lease time */
    *ptr++ = DHCP_LEASETIME;
    *ptr++ = 4;
    *ptr++ = (lease_time >> 24) & 0xFF;
    *ptr++ = (lease_time >> 16) & 0xFF;
    *ptr++ = (lease_time >> 8) & 0xFF;
    *ptr++ = (lease_time >> 0) & 0xFF;

    if (lease_time != INFINITE_TIME) {
        /* renew option */
        *ptr++ = DHCP_RENEWALTIME;
        *ptr++ = 4;
        *ptr++ = ((DHCP_RENEWAL_TIME(lease_time)) >> 24) & 0xFF;
        *ptr++ = ((DHCP_RENEWAL_TIME(lease_time)) >> 16) & 0xFF;
        *ptr++ = ((DHCP_RENEWAL_TIME(lease_time)) >> 8) & 0xFF;
        *ptr++ = ((DHCP_RENEWAL_TIME(lease_time)) >> 0) & 0xFF;

        /* rebind option */
        *ptr++ = DHCP_REBINDTIME;
        *ptr++ = 4;
        *ptr++ = ((DHCP_REBINDING_TIME(lease_time)) >> 24) & 0xFF;
        *ptr++ = ((DHCP_REBINDING_TIME(lease_time)) >> 16) & 0xFF;
        *ptr++ = ((DHCP_REBINDING_TIME(lease_time)) >> 8) & 0xFF;
        *ptr++ = ((DHCP_REBINDING_TIME(lease_time)) >> 0) & 0xFF;
    }

    /* subnet mask */
    *ptr++ = DHCP_SUBNETMASK;
    *ptr++ = 4;
    *(uint32_t *)ptr = subnet;
    ptr += 4;

    /* broad cast */
    *ptr++ = DHCP_BROADCAST;
    *ptr++ = 4;
    *(uint32_t *)ptr = *(uint32_t *)config->baddr;
    ptr += 4;

    /* router */
    if (router != 0) {
        *ptr++ = DHCP_ROUTER;
        *ptr++ = 4;
        *(uint32_t *)ptr = router;
        ptr += 4;
    }

    /* domain name */
    if (domain != NULL) {
        int len = strlen(domain);

        *ptr++ = DHCP_DNSDOMAIN;
        *ptr++ = len;
        memcpy(ptr, domain, len);
        ptr += len;
    }

    /* domain name server (DNS) */
    if (dns1 != 0) {
        *ptr++ = DHCP_DNSSERVER;
        *ptr++ = 8;
        *(uint32_t *)ptr = dns1;
        ptr += 4;

        if (dns2 != 0) {
            *(uint32_t *)ptr = dns2;
            ptr += 4;
        }
    }

    /* end */
    *ptr++ = DHCP_END;

    return (int)(ptr - (uint8_t *)dest);
}

static void usb_rndis_dhcp_send(struct udp_pcb *upcb, struct pbuf *pp, u16_t port)
{
    const ip_addr_t *src_ip;

    if ((upcb == NULL) || (pp == NULL) || (s_netif == NULL)) {
        return;
    }

    src_ip = netif_ip_addr4(s_netif);
    (void)udp_sendto_if_src(upcb, pp, IP_ADDR_BROADCAST, port, s_netif, src_ip);
}

static void udp_recv_proc(void *arg, struct udp_pcb *upcb, struct pbuf *p, const ip_addr_t *addr, u16_t port)
{
    uint8_t *ptr;
    dhcp_entry_t *entry;
    struct pbuf *pp;
    int n = (int)p->tot_len;

    (void)arg;
    (void)addr;

    io_printf("usb dhcp: rx udp packet tot_len=%u\r\n", (unsigned)p->tot_len);

    if (n > (int)sizeof(dhcp_data)) {
        n = sizeof(dhcp_data);
    }
    memset(&dhcp_data, 0, sizeof(dhcp_data));
    if (pbuf_copy_partial(p, &dhcp_data, (u16_t)n, 0) != (u16_t)n) {
        pbuf_free(p);
        return;
    }

    switch (dhcp_data.dp_options[2]) {
    case DHCP_DISCOVER:
        /*
            entry = entry_by_mac(dhcp_data.dp_chaddr);
            if (entry == NULL) entry = vacant_address();
            if (entry == NULL) break;
        */
        entry = &config->entries[DHCP_ENTRY_INDEX];

        io_printf("usb dhcp: rx DISCOVER chaddr=%02x:%02x:%02x:%02x:%02x:%02x\r\n",
                  dhcp_data.dp_chaddr[0], dhcp_data.dp_chaddr[1], dhcp_data.dp_chaddr[2],
                  dhcp_data.dp_chaddr[3], dhcp_data.dp_chaddr[4], dhcp_data.dp_chaddr[5]);

        dhcp_data.dp_op = 2;
        dhcp_data.dp_secs = 0;
        dhcp_data.dp_flags = 0;
        *(uint32_t *)dhcp_data.dp_yiaddr = *(uint32_t *)entry->addr;
        memcpy(dhcp_data.dp_magic, magic_cookie, 4);
        memset(dhcp_data.dp_options, 0, sizeof(dhcp_data.dp_options));

        fill_options(dhcp_data.dp_options,
                     DHCP_OFFER,
                     NULL,
                     *(uint32_t *)config->dns1,
                     *(uint32_t *)config->dns2,
                     entry->lease,
                     *(uint32_t *)config->addr,
                     *(uint32_t *)config->addr,
                     *(uint32_t *)entry->subnet);

        pp = pbuf_alloc(PBUF_TRANSPORT, sizeof(dhcp_data), PBUF_POOL);
        if (pp == NULL) {
            break;
        }
        memcpy(pp->payload, &dhcp_data, sizeof(dhcp_data));
        io_printf("usb dhcp: tx OFFER yiaddr=%u.%u.%u.%u\r\n",
                  entry->addr[0], entry->addr[1], entry->addr[2], entry->addr[3]);
        usb_rndis_dhcp_send(upcb, pp, port);
        pbuf_free(pp);
        break;

    case DHCP_REQUEST:
        /* 1. find requested ipaddr in option list */
        ptr = find_dhcp_option(dhcp_data.dp_options, sizeof(dhcp_data.dp_options), DHCP_IPADDRESS);
        if (ptr == NULL) {
            break;
        }
        if (ptr[1] != 4) {
            break;
        }
        ptr += 2;

        /* 2. does hw-address registered? */
        /*
            entry = entry_by_mac(dhcp_data.dp_chaddr);
            if (entry != NULL) free_entry(entry);
        */

        /* 3. find requested ipaddr */
        /*
            entry = entry_by_ip(*(uint32_t *)ptr);
            if (entry == NULL) break;
            if (!is_vacant(entry)) break;
        */
        entry = &config->entries[DHCP_ENTRY_INDEX];

        io_printf("usb dhcp: rx REQUEST chaddr=%02x:%02x:%02x:%02x:%02x:%02x req=%u.%u.%u.%u\r\n",
                  dhcp_data.dp_chaddr[0], dhcp_data.dp_chaddr[1], dhcp_data.dp_chaddr[2],
                  dhcp_data.dp_chaddr[3], dhcp_data.dp_chaddr[4], dhcp_data.dp_chaddr[5],
                  ptr[0], ptr[1], ptr[2], ptr[3]);

        if (get_rndis_ipaddr() != NULL) {
            *(uint32_t *)get_rndis_ipaddr() = *(uint32_t *)ptr;
        }

        /* 4. fill struct fields */
        memcpy(dhcp_data.dp_yiaddr, ptr, 4);
        dhcp_data.dp_op = 2;
        dhcp_data.dp_secs = 0;
        dhcp_data.dp_flags = 0;
        memcpy(dhcp_data.dp_magic, magic_cookie, 4);

        /* 5. fill options */
        memset(dhcp_data.dp_options, 0, sizeof(dhcp_data.dp_options));

        fill_options(dhcp_data.dp_options,
                     DHCP_ACK,
                     NULL,
                     *(uint32_t *)config->dns1,
                     *(uint32_t *)config->dns2,
                     entry->lease,
                     *(uint32_t *)config->addr,
                     *(uint32_t *)config->addr,
                     *(uint32_t *)entry->subnet);

        /* 6. send ACK */
        pp = pbuf_alloc(PBUF_TRANSPORT, sizeof(dhcp_data), PBUF_POOL);
        if (pp == NULL) {
            break;
        }
        memcpy(pp->payload, &dhcp_data, sizeof(dhcp_data));
        io_printf("usb dhcp: tx ACK yiaddr=%u.%u.%u.%u\r\n",
                  ptr[0], ptr[1], ptr[2], ptr[3]);
        usb_rndis_dhcp_send(upcb, pp, port);
        pbuf_free(pp);

        memcpy(s_last_mac, dhcp_data.dp_chaddr, 6);
        memcpy(&s_last_ip, ptr, 4);
        s_last_valid = 1;
        break;

    default:
        break;
    }

    pbuf_free(p);
}

static void dhserv_free(void)
{
    if (pcb == NULL) {
        return;
    }
    udp_remove(pcb);
    pcb = NULL;
}

static err_t dhserv_init(void)
{
    err_t err;

    dhserv_free();
    pcb = udp_new();
    if (pcb == NULL) {
        return ERR_MEM;
    }

    if (s_netif != NULL) {
        udp_bind_netif(pcb, s_netif);
    }
    ip_set_option(pcb, SOF_BROADCAST);
    ip_set_option(pcb, SOF_REUSEADDR);

    err = udp_bind(pcb, IP_ADDR_ANY, config->port);
    if (err != ERR_OK) {
        dhserv_free();
        return err;
    }
    udp_recv(pcb, udp_recv_proc, NULL);

    return ERR_OK;
}

int usb_rndis_dhcp_start(struct netif *netif)
{
    err_t err;

    if (netif == NULL) {
        return -1;
    }

    LOCK_TCPIP_CORE();
    s_netif = netif;
    err = dhserv_init();
    if (err == ERR_OK) {
        s_running = 1;
        s_last_valid = 0;
        memset(s_last_mac, 0, sizeof(s_last_mac));
        s_last_ip = 0;
    } else {
        s_running = 0;
        s_netif = NULL;
    }
    UNLOCK_TCPIP_CORE();

    if (err == ERR_OK) {
        io_printf("usb dhcp: server started on %c%c%d (%u.%u.%u.%u)\r\n",
                  netif->name[0], netif->name[1], netif->num,
                  config->addr[0], config->addr[1], config->addr[2], config->addr[3]);
        return 0;
    }

    io_printf("usb dhcp: server start failed on %c%c%d err=%d\r\n",
              netif->name[0], netif->name[1], netif->num, err);
    return -1;
}

void usb_rndis_dhcp_stop(void)
{
    LOCK_TCPIP_CORE();
    dhserv_free();
    s_netif = NULL;
    s_running = 0;
    s_last_valid = 0;
    memset(s_last_mac, 0, sizeof(s_last_mac));
    s_last_ip = 0;
    UNLOCK_TCPIP_CORE();
}

int usb_rndis_dhcp_is_running(void)
{
    return s_running;
}

static void usb_rndis_dhcp_forcerenew_cb(void *arg)
{
    DHCP_TYPE msg;
    struct pbuf *pp;
    const ip_addr_t *src_ip;
    ip_addr_t dst;
    uint8_t *ptr;

    (void)arg;

    if ((pcb == NULL) || (s_netif == NULL) || !s_last_valid) {
        return;
    }

    memset(&msg, 0, sizeof(msg));
    msg.dp_op = 2;
    msg.dp_htype = 1;
    msg.dp_hlen = 6;
    memcpy(msg.dp_chaddr, s_last_mac, 6);
    memcpy(msg.dp_magic, magic_cookie, 4);
    memcpy(msg.dp_yiaddr, &s_last_ip, 4);

    ptr = msg.dp_options;
    *ptr++ = DHCP_MESSAGETYPE;
    *ptr++ = 1;
    *ptr++ = DHCP_FORCERENEW;
    *ptr++ = DHCP_SERVERID;
    *ptr++ = 4;
    *(uint32_t *)ptr = *(uint32_t *)config->addr;
    ptr += 4;
    *ptr++ = DHCP_END;

    pp = pbuf_alloc(PBUF_TRANSPORT, sizeof(msg), PBUF_POOL);
    if (pp == NULL) {
        return;
    }
    memcpy(pp->payload, &msg, sizeof(msg));

    ip4_addr_set_u32(ip_2_ip4(&dst), s_last_ip);
    IP_SET_TYPE_VAL(dst, IPADDR_TYPE_V4);
    src_ip = netif_ip_addr4(s_netif);
    (void)udp_sendto_if_src(pcb, pp, &dst, 68, s_netif, src_ip);
    pbuf_free(pp);
}

void usb_rndis_dhcp_forcerenew(void)
{
    if (!s_running) {
        return;
    }
    (void)tcpip_callback(usb_rndis_dhcp_forcerenew_cb, NULL);
}

#endif /* U560_USB_RNDIS_MODE == U560_USB_RNDIS_MODE_STANDALONE */
