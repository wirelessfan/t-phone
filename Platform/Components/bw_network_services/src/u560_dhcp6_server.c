/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_dhcp6_server.c
Description : DHCPv6 server for lwIP network interfaces.
History:
***************************************************************************/

/*
 * Minimal stateful DHCPv6 server (RFC 3315).
 *
 * Supported message types:
 *   SOLICIT   -> ADVERTISE
 *   REQUEST   -> REPLY
 *   RENEW     -> REPLY
 *   RELEASE   -> REPLY (marks lease free)
 *
 * Address pool: prefix::<pool_start> .. prefix::<pool_end>
 * e.g. pool_start=100, pool_end=200 -> prefix::64 .. prefix::c8
 *
 * The server DUID is type 3 (DUID-LL) derived from the LAN interface MAC.
 */

#include "u560_dhcp6_server.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "lwip/udp.h"
#include "lwip/pbuf.h"
#include "lwip/ip_addr.h"
#include "lwip/ip6_addr.h"
#include "lwip/netif.h"
#include "lwip/tcpip.h"
#include "lwip/dns.h"
#include "lwip/mld6.h"
#include "lwip/inet.h"

#include "basic_io.h"

/* DHCPv6 ports */
#define DHCP6_SERVER_PORT   547U
#define DHCP6_CLIENT_PORT   546U

/* DHCPv6 message types */
#define DHCP6_SOLICIT       1U
#define DHCP6_ADVERTISE     2U
#define DHCP6_REQUEST       3U
#define DHCP6_REPLY         7U
#define DHCP6_RELEASE       8U
#define DHCP6_RENEW                    5U
#define DHCP6_INFORMATION_REQUEST      11U

/* DHCPv6 option codes */
#define DHCP6_OPT_CLIENTID  1U
#define DHCP6_OPT_SERVERID  2U
#define DHCP6_OPT_IA_NA     3U
#define DHCP6_OPT_IAADDR    5U
#define DHCP6_OPT_STATUS    13U
#define DHCP6_OPT_DNS       23U

/* DUID type */
#define DUID_TYPE_LL        3U
#define DUID_HW_ETHERNET    1U

/* Status codes */
#define DHCP6_STATUS_SUCCESS  0U

/* Lease entry */
#define DHCP6_MAX_LEASES    11U    /* pool_end - pool_start + 1 max */

typedef struct {
    u8_t  client_duid[32];
    u8_t  client_duid_len;
    u8_t  in_use;
    u32_t iaid;
    u16_t suffix;           /* host-part suffix of the assigned address */
} dhcp6_lease_t;

/* ---- Module state ---- */
static struct udp_pcb  *s_pcb        = NULL;
static struct netif    *s_lan_netif  = NULL;
static ip6_addr_t       s_prefix;
static u16_t            s_pool_start = 100U;
static u16_t            s_pool_end   = 110U;
static dhcp6_lease_t    s_leases[DHCP6_MAX_LEASES];
static int              s_running    = 0;
static int              s_stateful   = 0;
static ip6_addr_t       s_all_agents;    /* ff02::1:2, saved for mld6_leavegroup */

/* Server DUID buffer (DUID-LL, type=3) */
static u8_t  s_server_duid[10];   /* 2 type + 2 hw_type + 6 MAC */
static u8_t  s_server_duid_len = 0;

/* Lease duration (seconds) */
#define VALID_LIFETIME_S     3600UL
#define PREFERRED_LIFETIME_S 3600UL

/* ---- Helpers ---- */

static void build_server_duid(struct netif *netif)
{
    s_server_duid[0] = 0;
    s_server_duid[1] = DUID_TYPE_LL;
    s_server_duid[2] = 0;
    s_server_duid[3] = DUID_HW_ETHERNET;
    memcpy(&s_server_duid[4], netif->hwaddr,
           (netif->hwaddr_len <= 6U) ? netif->hwaddr_len : 6U);
    s_server_duid_len = (u8_t)(4U + 6U);
}

/* Find existing lease for (client_duid, iaid) */
static dhcp6_lease_t *lease_find(const u8_t *duid, u8_t duid_len, u32_t iaid)
{
    u16_t i;
    for (i = 0; i < DHCP6_MAX_LEASES; i++)
    {
        if (s_leases[i].in_use
            && s_leases[i].iaid == iaid
            && s_leases[i].client_duid_len == duid_len
            && (memcmp(s_leases[i].client_duid, duid, duid_len) == 0))
        {
            return &s_leases[i];
        }
    }
    return NULL;
}

/* Allocate a new lease */
static dhcp6_lease_t *lease_alloc(const u8_t *duid, u8_t duid_len, u32_t iaid)
{
    u16_t i;
    u16_t suffix;

    /* Find a free suffix */
    for (suffix = s_pool_start; suffix <= s_pool_end; suffix++)
    {
        int used = 0;
        for (i = 0; i < DHCP6_MAX_LEASES; i++)
        {
            if (s_leases[i].in_use && s_leases[i].suffix == suffix)
            {
                used = 1;
                break;
            }
        }
        if (!used)
        {
            break;
        }
    }
    if (suffix > s_pool_end)
    {
        return NULL; /* pool exhausted */
    }

    /* Find a free slot */
    for (i = 0; i < DHCP6_MAX_LEASES; i++)
    {
        if (!s_leases[i].in_use)
        {
            s_leases[i].in_use = 1;
            s_leases[i].iaid   = iaid;
            s_leases[i].suffix = suffix;
            s_leases[i].client_duid_len = (duid_len <= 32U) ? (u8_t)duid_len : 32U;
            memcpy(s_leases[i].client_duid, duid, s_leases[i].client_duid_len);
            return &s_leases[i];
        }
    }
    return NULL;
}

/* Build the IPv6 address for a lease */
static void lease_to_addr(const dhcp6_lease_t *lease, ip6_addr_t *out)
{
    ip6_addr_copy(*out, s_prefix);
    out->addr[2] = 0;
    out->addr[3] = lwip_htonl((u32_t)lease->suffix);
}

/* ---- Option writing helpers ---- */

/* Write a big-endian u16 */
static void put16(u8_t *p, u16_t v)
{
    p[0] = (u8_t)(v >> 8);
    p[1] = (u8_t)(v & 0xFFU);
}

/* Write a big-endian u32 */
static void put32(u8_t *p, u32_t v)
{
    p[0] = (u8_t)(v >> 24);
    p[1] = (u8_t)((v >> 16) & 0xFFU);
    p[2] = (u8_t)((v >> 8)  & 0xFFU);
    p[3] = (u8_t)(v & 0xFFU);
}

/* ---- Message builder ---- */

/*
 * Build and send ADVERTISE or REPLY.
 * msg_type   : DHCP6_ADVERTISE or DHCP6_REPLY
 * xid        : 3-byte transaction ID from client
 * client_duid/len: client DUID bytes
 * lease      : the assigned lease (may be NULL for error replies)
 * dst        : client IPv6 address
 * dst_port   : client port (546)
 */
static void dhcp6_send_reply(u8_t msg_type,
                             const u8_t xid[3],
                             const u8_t *client_duid, u8_t client_duid_len,
                             u32_t iaid,
                             const dhcp6_lease_t *lease,
                             const ip_addr_t *dst)
{
    /* Estimate max size:
     *   4  header
     *  +6  server-id opt header (4) + duid (10) = 14
     *  +6  client-id opt header (4) + duid (up to 32) = 36
     *  +4+28 IA_NA option
     *  +4+28 IAADDR option
     *  = ~110 bytes
     */
    const u16_t buf_size = 160U;
    struct pbuf *p;
    u8_t *b;
    u16_t pos = 0;
    ip6_addr_t addr6;

    p = pbuf_alloc(PBUF_TRANSPORT, buf_size, PBUF_RAM);
    if (p == NULL)
    {
        return;
    }
    b = (u8_t *)p->payload;
    memset(b, 0, buf_size);

    /* Header: msg-type (1) + transaction-id (3) */
    b[pos++] = msg_type;
    b[pos++] = xid[0];
    b[pos++] = xid[1];
    b[pos++] = xid[2];

    /* Server ID option */
    put16(&b[pos], DHCP6_OPT_SERVERID);            pos += 2;
    put16(&b[pos], (u16_t)s_server_duid_len);       pos += 2;
    memcpy(&b[pos], s_server_duid, s_server_duid_len);
    pos += s_server_duid_len;

    /* Client ID option */
    put16(&b[pos], DHCP6_OPT_CLIENTID);             pos += 2;
    put16(&b[pos], (u16_t)client_duid_len);          pos += 2;
    memcpy(&b[pos], client_duid, client_duid_len);
    pos += client_duid_len;

    /* IA_NA option (only when we have a lease) */
    if (lease != NULL)
    {
        lease_to_addr(lease, &addr6);

        /* IA_NA: opt=3, len=12 + size of IAADDR option */
        const u16_t iaaddr_len = 16U + 4U + 4U;  /* addr(16) + pref_lt(4) + valid_lt(4) */
        const u16_t iana_val_len = 4U + 4U + 4U + 4U + iaaddr_len; /* IAID+T1+T2+opt5 */

        put16(&b[pos], DHCP6_OPT_IA_NA);           pos += 2;
        put16(&b[pos], iana_val_len);               pos += 2;
        put32(&b[pos], iaid);                       pos += 4;
        put32(&b[pos], (u32_t)(PREFERRED_LIFETIME_S / 2)); pos += 4; /* T1 */
        put32(&b[pos], (u32_t)(PREFERRED_LIFETIME_S * 4 / 5)); pos += 4; /* T2 */

        /* IAADDR sub-option */
        put16(&b[pos], DHCP6_OPT_IAADDR);          pos += 2;
        put16(&b[pos], iaaddr_len);                 pos += 2;
        memcpy(&b[pos], addr6.addr, 16);            pos += 16;
        put32(&b[pos], (u32_t)PREFERRED_LIFETIME_S); pos += 4;
        put32(&b[pos], (u32_t)VALID_LIFETIME_S);    pos += 4;
    }

#if 0
    /* DNS option 23: only in REPLY carrying a valid address assignment.
     * Omit DNS from ADVERTISE (offer only) so Windows does not add the same
     * server twice (ADVERTISE+REPLY both honoured by Windows DHCPv6 client).
     * Also omit from RELEASE reply (lease==NULL, teardown only). */
    if ((msg_type == DHCP6_REPLY) && (lease != NULL))
    {
        u8_t di;
        u16_t dns_count = 0;
        u16_t dns_opt_len_pos;
        put16(&b[pos], DHCP6_OPT_DNS);      pos += 2;
        dns_opt_len_pos = pos;              pos += 2; /* length placeholder */
        for (di = 0; di < DNS_MAX_SERVERS; di++) {
            const ip_addr_t *srv = dns_getserver(di);
            if (srv != NULL && IP_IS_V6(srv) && !ip6_addr_isany(ip_2_ip6(srv))) {
                if ((pos + 16U) <= buf_size) {
                    char dns_str[40];
                    ip6addr_ntoa_r(ip_2_ip6(srv), dns_str, sizeof(dns_str));
                    io_printf("u560 dhcp6: reply dns[%u]=%s\r\n", (unsigned)di, dns_str);
                    memcpy(&b[pos], ip_2_ip6(srv)->addr, 16U);
                    pos += 16U;
                    dns_count++;
                }
            }
        }
        if (dns_count > 0U) {
            put16(&b[dns_opt_len_pos], (u16_t)(dns_count * 16U));
        } else {
            pos -= 4U; /* no IPv6 DNS: drop option header */
            io_printf("u560 dhcp6: reply - no IPv6 DNS found (dns_count=0)\r\n");
        }
    }
#endif

    /* Trim pbuf to actual size */
    (void)pbuf_realloc(p, pos);

    (void)udp_sendto_if(s_pcb, p, dst,
                        DHCP6_CLIENT_PORT, s_lan_netif);
    pbuf_free(p);
}

/* ---- Stateless reply (INFORMATION-REQUEST -> REPLY with DNS only) ---- */
static void dhcp6_send_info_reply(const u8_t xid[3],
                                   const u8_t *client_duid, u8_t client_duid_len,
                                   const ip_addr_t *dst)
{
    const u16_t buf_size = 96U;
    struct pbuf *p;
    u8_t *b;
    u16_t pos = 0;

    p = pbuf_alloc(PBUF_TRANSPORT, buf_size, PBUF_RAM);
    if (p == NULL) return;
    b = (u8_t *)p->payload;
    memset(b, 0, buf_size);

    /* Header: msg-type (1) + transaction-id (3) */
    b[pos++] = DHCP6_REPLY;
    b[pos++] = xid[0]; b[pos++] = xid[1]; b[pos++] = xid[2];

    /* Server ID */
    put16(&b[pos], DHCP6_OPT_SERVERID);           pos += 2;
    put16(&b[pos], (u16_t)s_server_duid_len);      pos += 2;
    memcpy(&b[pos], s_server_duid, s_server_duid_len);
    pos += s_server_duid_len;

    /* Client ID (include if present) */
    if ((client_duid != NULL) && (client_duid_len > 0U)) {
        put16(&b[pos], DHCP6_OPT_CLIENTID);        pos += 2;
        put16(&b[pos], (u16_t)client_duid_len);    pos += 2;
        memcpy(&b[pos], client_duid, client_duid_len);
        pos += client_duid_len;
    }

    /* No DNS option: IPv6 DNS is already provided via RA RDNSS option
     * (RFC 6106), which covers all client types (Windows, Android, Linux).
     * Providing DNS here too causes Windows to list the same address twice
     * in ipconfig /all. */

    (void)pbuf_realloc(p, pos);
    (void)udp_sendto_if(s_pcb, p, dst, DHCP6_CLIENT_PORT, s_lan_netif);
    pbuf_free(p);
}

/* ---- Option-parsing helpers ---- */

static u16_t get16(const u8_t *p)
{
    return (u16_t)(((u16_t)p[0] << 8) | p[1]);
}

static u32_t get32(const u8_t *p)
{
    return ((u32_t)p[0] << 24) | ((u32_t)p[1] << 16)
         | ((u32_t)p[2] << 8)  |  (u32_t)p[3];
}

/* ---- UDP receive callback ---- */

static void dhcp6_server_recv(void *arg, struct udp_pcb *pcb,
                              struct pbuf *p, const ip_addr_t *addr, u16_t port)
{
    u8_t msg_type;
    u8_t xid[3];
    const u8_t *buf;
    u16_t len;
    u16_t pos;

    /* Parsed option fields */
    const u8_t *client_duid     = NULL;
    u8_t        client_duid_len = 0;
    u32_t       iaid            = 0;
    int         have_iana       = 0;

    dhcp6_lease_t *lease;

    (void)arg;
    (void)pcb;
    (void)port;

    if ((p == NULL) || (p->len < 4U))
    {
        pbuf_free(p);
        return;
    }

    buf = (const u8_t *)p->payload;
    len = p->len;

    msg_type = buf[0];
    xid[0]   = buf[1];
    xid[1]   = buf[2];
    xid[2]   = buf[3];

    /* Only handle relevant message types */
    if ((msg_type != DHCP6_SOLICIT)
        && (msg_type != DHCP6_REQUEST)
        && (msg_type != DHCP6_RENEW)
        && (msg_type != DHCP6_RELEASE)
        && (msg_type != DHCP6_INFORMATION_REQUEST))
    {
        pbuf_free(p);
        return;
    }

    /* Parse options */
    pos = 4U;
    while ((pos + 4U) <= len)
    {
        u16_t opt_code = get16(&buf[pos]);
        u16_t opt_len  = get16(&buf[pos + 2]);
        pos += 4U;

        if ((pos + opt_len) > len)
        {
            break;
        }

        if (opt_code == DHCP6_OPT_CLIENTID)
        {
            client_duid     = &buf[pos];
            client_duid_len = (u8_t)((opt_len <= 32U) ? opt_len : 32U);
        }
        else if (opt_code == DHCP6_OPT_IA_NA && opt_len >= 4U)
        {
            iaid      = get32(&buf[pos]);
            have_iana = 1;
        }

        pos += opt_len;
    }

    /* Stateless info reply: DNS only, no address assignment */
    if (msg_type == DHCP6_INFORMATION_REQUEST)
    {
        dhcp6_send_info_reply(xid, client_duid, client_duid_len, addr);
        pbuf_free(p);
        return;
    }

    if ((client_duid == NULL) || !have_iana)
    {
        pbuf_free(p);
        return;
    }

    /* Address assignment requires stateful mode */
    if (!s_stateful)
    {
        pbuf_free(p);
        return;
    }

    if (msg_type == DHCP6_RELEASE)
    {
        lease = lease_find(client_duid, client_duid_len, iaid);
        if (lease != NULL)
        {
            lease->in_use = 0;
        }
        /* Send reply with no IA_NA */
        dhcp6_send_reply(DHCP6_REPLY, xid, client_duid, client_duid_len,
                         iaid, NULL, addr);
        pbuf_free(p);
        return;
    }

    /* Solicit / Request / Renew: find or allocate lease */
    lease = lease_find(client_duid, client_duid_len, iaid);
    if (lease == NULL)
    {
        lease = lease_alloc(client_duid, client_duid_len, iaid);
    }

    if (lease == NULL)
    {
        io_printf("u560 dhcp6_server: pool exhausted\r\n");
        pbuf_free(p);
        return;
    }

    {
        ip6_addr_t assigned;
        char addr_str[IP6ADDR_STRLEN_MAX];
        lease_to_addr(lease, &assigned);
        ip6addr_ntoa_r(&assigned, addr_str, sizeof(addr_str));
        io_printf("u560 dhcp6_server: %s %s to client (iaid=0x%08lx)\r\n",
                  (msg_type == DHCP6_SOLICIT) ? "offer" : "assign",
                  addr_str, (unsigned long)iaid);
    }

    if (msg_type == DHCP6_SOLICIT)
    {
        dhcp6_send_reply(DHCP6_ADVERTISE, xid, client_duid, client_duid_len,
                         iaid, lease, addr);
    }
    else
    {
        dhcp6_send_reply(DHCP6_REPLY, xid, client_duid, client_duid_len,
                         iaid, lease, addr);
    }

    pbuf_free(p);
}

/* ---- Public API ---- */

int u560_dhcp6_server_start(struct netif *lan_netif,
                            const ip6_addr_t *prefix,
                            u16_t pool_start,
                            u16_t pool_end)
{
    ip_addr_t bind_addr;

    if ((lan_netif == NULL) || (prefix == NULL) || (pool_start > pool_end))
    {
        return -1;
    }
    if (s_running)
    {
        u560_dhcp6_server_stop();
    }

    s_lan_netif  = lan_netif;
    s_pool_start = pool_start;
    s_pool_end   = pool_end;
    memset(s_leases, 0, sizeof(s_leases));

    /* Store prefix with lower 64 bits zeroed */
    ip6_addr_copy(s_prefix, *prefix);
    s_prefix.addr[2] = 0;
    s_prefix.addr[3] = 0;

    build_server_duid(lan_netif);

    LOCK_TCPIP_CORE();

    s_pcb = udp_new_ip_type(IPADDR_TYPE_V6);
    if (s_pcb == NULL)
    {
        UNLOCK_TCPIP_CORE();
        return -2;
    }

    /* Bind to :: on port 547 (any IPv6 address on the LAN netif).          *
     * DO NOT bind to the multicast address — lwIP requires the PCB to be  *
     * bound to a unicast / any address to match incoming packets reliably. */
    memset(&bind_addr, 0, sizeof(bind_addr));
    IP_SET_TYPE_VAL(bind_addr, IPADDR_TYPE_V6);
    if (udp_bind(s_pcb, &bind_addr, DHCP6_SERVER_PORT) != ERR_OK)
    {
        udp_remove(s_pcb);
        s_pcb = NULL;
        UNLOCK_TCPIP_CORE();
        return -3;
    }

    /* Join ff02::1:2 (all-DHCP-agents multicast) so the Ethernet layer    *
     * accepts frames with dest-MAC 33:33:00:01:00:02.  Without this join  *
     * Windows' SOLICIT / INFORMATION-REQUEST are silently dropped.        */
    IP6_ADDR(&s_all_agents, PP_HTONL(0xff020000UL), 0, 0, PP_HTONL(0x00010002UL));
    ip6_addr_assign_zone(&s_all_agents, IP6_MULTICAST, lan_netif);
    (void)mld6_joingroup_netif(lan_netif, &s_all_agents);

    udp_bind_netif(s_pcb, lan_netif);
    udp_recv(s_pcb, dhcp6_server_recv, NULL);

    UNLOCK_TCPIP_CORE();

    s_running = 1;
    io_printf("u560 dhcp6_server: started pool=::%u..::%u\r\n",
              (unsigned)pool_start, (unsigned)pool_end);
    return 0;
}

void u560_dhcp6_server_stop(void)
{
    if (s_pcb != NULL)
    {
        LOCK_TCPIP_CORE();
        /* Leave the all-DHCP-agents multicast group on the LAN netif */
        if (s_lan_netif != NULL)
        {
            (void)mld6_leavegroup_netif(s_lan_netif, &s_all_agents);
        }
        udp_remove(s_pcb);
        UNLOCK_TCPIP_CORE();
        s_pcb = NULL;
    }
    s_running   = 0;
    s_lan_netif = NULL;
    memset(s_leases, 0, sizeof(s_leases));
}

void u560_dhcp6_server_set_stateful(int stateful)
{
    s_stateful = stateful;
}
