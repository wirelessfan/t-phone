/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_ra_server.c
Description : IPv6 router advertisement service.
History:
***************************************************************************/

#include "u560_ra_server.h"

#include <string.h>

#include "FreeRTOS.h"
#include "timers.h"

#include "lwip/ip6.h"
#include "lwip/ip.h"
#include "lwip/ip6_addr.h"
#include "lwip/inet_chksum.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/raw.h"
#include "lwip/tcpip.h"
#include "lwip/prot/nd6.h"
#include "lwip/prot/ip6.h"
#include "lwip/dns.h"

#include "basic_io.h"

/* Send an unsolicited RA every 30 s; initial RA at 1 s after start. */
#define RA_PERIOD_MS            30000U
#define RA_INITIAL_DELAY_MS     1000U
#define RA_ROUTER_LIFETIME_S    1800U
#define RA_VALID_LIFETIME_S     1800UL      /* 30 min  – must stay < 7200 (RFC 4862 two-hour rule):
                                             * Windows ignores valid_lt updates when remaining <= 7200;
                                             * the address then expires naturally, so deprecated
                                             * addresses disappear within <= 30 min after a prefix
                                             * change even if Windows does not honour valid_lt=0. */
#define RA_PREFERRED_LIFETIME_S 900UL       /* 15 min  */
#define RA_HOP_LIMIT            255U        /* mandatory for ND6 */
#define RA_INCLUDE_RDNSS        0U          /* keep RA minimal while debugging */

/* ICMPv6 types */
#define ICMP6_TYPE_RS  133U
#define ICMP6_TYPE_RA  134U
#define ICMP6_TYPE_NS  135U
#define ICMP6_TYPE_NA  136U

/* ---- module state ---- */
static struct netif     *s_lan_netif  = NULL;
static ip6_addr_t        s_prefix;              /* upper-64 bits, lower-64 zeros */
static ip6_addr_t        s_last_rs_src;
static int               s_stateful   = 0;
static int               s_running    = 0;
static int               s_last_rs_valid = 0;
static struct raw_pcb   *s_rs_pcb     = NULL;
static TimerHandle_t     s_timer      = NULL;
static int               s_ra_dumped  = 0;

/* ---- forward declarations ---- */
static void ra_send_to(const ip6_addr_t *dst, u16_t router_lt,
                       u32_t valid_lt, u32_t preferred_lt);
static void ra_dump_payload_once(const struct pbuf *p, u16_t pkt_len);
static u8_t ra_rs_recv(void *arg, struct raw_pcb *pcb,
                       struct pbuf *p, const ip_addr_t *addr);
static void ra_timer_cb(TimerHandle_t xTimer);

static void ra_bind_rs_pcb(struct netif *lan_netif)
{
    if ((lan_netif == NULL) || (s_rs_pcb != NULL))
    {
        return;
    }

    s_rs_pcb = raw_new_ip_type(IPADDR_TYPE_V6, IP6_NEXTH_ICMP6);
    if (s_rs_pcb != NULL)
    {
        raw_bind_netif(s_rs_pcb, lan_netif);
        raw_recv(s_rs_pcb, ra_rs_recv, NULL);
    }
}

void u560_ra_server_attach(struct netif *lan_netif)
{
    if (lan_netif == NULL)
    {
        return;
    }

    LOCK_TCPIP_CORE();
    s_lan_netif = lan_netif;
    ra_bind_rs_pcb(lan_netif);
    UNLOCK_TCPIP_CORE();
}

static void ra_dump_payload_once(const struct pbuf *p, u16_t pkt_len)
{
    u16_t offset;

    if ((p == NULL) || s_ra_dumped)
    {
        return;
    }

    s_ra_dumped = 1;
    io_printf("u560 ra_server: RA payload dump (%u bytes)\r\n", (unsigned)pkt_len);
    for (offset = 0; offset < pkt_len; offset += 16U)
    {
        char line[80];
        int  pos = 0;
        u16_t i;
        pos += snprintf(line + pos, sizeof(line) - (size_t)pos,
                        "u560 ra_server:   %02u:", (unsigned)offset);
        for (i = 0; (i < 16U) && ((offset + i) < pkt_len) && (pos > -1); i++)
        {
            int value = pbuf_get_at(p, (u16_t)(offset + i));
            if (value < 0)
            {
                break;
            }
            pos += snprintf(line + pos, sizeof(line) - (size_t)pos,
                            " %02X", (unsigned)value & 0xffU);
        }
        io_printf("%s\r\n", line);
    }
}

/* ------------------------------------------------------------------
 * Send one RA from s_lan_netif to dst (usually ff02::1).
 * Must be called with TCPIP core lock held.
 * ------------------------------------------------------------------ */
static void ra_send_to(const ip6_addr_t *dst, u16_t router_lt,
                       u32_t valid_lt, u32_t preferred_lt)
{
    /* Packet layout:
     *   ra_header         (16 bytes)
     *   lladdr_option     (8 bytes)     source link-layer address
     *   prefix_option     (32 bytes)    prefix information
     *   rdnss_option      (24 bytes)    only if upstream IPv6 DNS exists
     *   mtu_option        (8 bytes)
     */
    struct pbuf *p;
    struct ra_header     *ra;
    struct lladdr_option *llopt;
    struct prefix_option *pfxopt;
    struct mtu_option    *mtuopt;
    ip6_addr_t src_addr;
    ip6_addr_t rdnss_dns;
    int        have_rdnss = 0;
    u16_t      pkt_len;

    if (s_lan_netif == NULL)
    {
        return;
    }

    /* Look for a real upstream IPv6 DNS before allocating the packet.
     * Only include RDNSS option when one actually exists — do NOT fall
     * back to a hard-coded address, otherwise Windows clients end up with
     * a stale IPv6 DNS entry even when only IPv4 is active. */
    {
        u8_t si;
        for (si = 0U; si < DNS_MAX_SERVERS; si++) {
            const ip_addr_t *srv = dns_getserver(si);
            if (srv != NULL && IP_IS_V6(srv) && ip6_addr_isglobal(ip_2_ip6(srv))) {
                ip6_addr_copy(rdnss_dns, *ip_2_ip6(srv));
                have_rdnss = 1;
                break;
            }
        }
    }

    /* Do not include RDNSS in a retirement RA (router_lt=0): the router is
     * being withdrawn and the DNS entry may not have been cleared yet.
     * Advertising a non-zero RDNSS lifetime while retiring the router is
     * semantically wrong (RFC 8106 §5.1). */
    if (router_lt == 0U)
    {
        have_rdnss = 0;
    }

    pkt_len = (u16_t)(sizeof(struct ra_header)
                    + sizeof(struct lladdr_option)
                    + sizeof(struct prefix_option)
                    + (have_rdnss ? sizeof(struct rdnss_option) : 0U)
                    + sizeof(struct mtu_option));
    ip6_addr_copy(src_addr, *netif_ip6_addr(s_lan_netif, 0));
    if (!ip6_addr_islinklocal(&src_addr))
    {
        io_printf("u560 ra_server: no link-local on LAN, skip RA\r\n");
        return;
    }
    ip6_addr_assign_zone(&src_addr, IP6_UNICAST, s_lan_netif);

    p = pbuf_alloc(PBUF_IP, pkt_len, PBUF_RAM);
    if (p == NULL)
    {
        return;
    }
    memset(p->payload, 0, pkt_len);

    /* --- Router Advertisement header --- */
    ra = (struct ra_header *)p->payload;
    ra->type              = ICMP6_TYPE_RA;
    ra->code              = 0;
    ra->chksum            = 0;
    ra->current_hop_limit = 64;
    if (s_stateful)
    {
        /* M=1 (managed), O=1 (other config) */
        ra->flags = ND6_RA_FLAG_MANAGED_ADDR_CONFIG | ND6_RA_FLAG_OTHER_CONFIG;
    }
    else
    {
        /* Pure SLAAC mode: no DHCPv6 dependency, advertise only on-link + A. */
        ra->flags = 0;
    }
    ra->router_lifetime = lwip_htons(router_lt);
    ra->reachable_time  = 0;
    ra->retrans_timer   = 0;

    /* --- Source Link-Layer Address option --- */
    llopt = (struct lladdr_option *)((u8_t *)p->payload + sizeof(struct ra_header));
    llopt->type   = ND6_OPTION_TYPE_SOURCE_LLADDR;
    llopt->length = 1; /* units of 8 bytes */
    /* Copy MAC (up to NETIF_MAX_HWADDR_LEN or 6 bytes, whichever is smaller) */
    memcpy(llopt->addr, s_lan_netif->hwaddr,
           (s_lan_netif->hwaddr_len < NETIF_MAX_HWADDR_LEN)
               ? s_lan_netif->hwaddr_len
               : NETIF_MAX_HWADDR_LEN);

    /* --- Prefix Information option --- */
    pfxopt = (struct prefix_option *)((u8_t *)p->payload
                                      + sizeof(struct ra_header)
                                      + sizeof(struct lladdr_option));
    pfxopt->type           = ND6_OPTION_TYPE_PREFIX_INFO;
    pfxopt->length         = 4; /* units of 8 bytes → 32 bytes total */
    pfxopt->prefix_length  = 64;
    if (s_stateful)
    {
        /* L=1 (on-link), A=0 (do not autoconfigure) */
        pfxopt->flags = ND6_PREFIX_FLAG_ON_LINK;
    }
    else
    {
        /* L=1 (on-link), A=1 (autonomous / SLAAC) */
        pfxopt->flags = ND6_PREFIX_FLAG_ON_LINK | ND6_PREFIX_FLAG_AUTONOMOUS;
    }
    pfxopt->valid_lifetime     = lwip_htonl(valid_lt);
    pfxopt->preferred_lifetime = lwip_htonl(preferred_lt);
    pfxopt->site_prefix_length = 0;
    /* Copy /64 prefix (upper 64 bits, lower 64 zeros) */
    ip6_addr_copy_to_packed(pfxopt->prefix, s_prefix);

    /* --- RDNSS option: only include when a real upstream IPv6 DNS exists --- */
    if (have_rdnss)
    {
        struct rdnss_option *rdnssopt =
            (struct rdnss_option *)((u8_t *)pfxopt + sizeof(struct prefix_option));
        rdnssopt->type     = ND6_OPTION_TYPE_RDNSS;
        rdnssopt->length   = 3; /* units of 8 bytes -> 24 bytes total */
        rdnssopt->reserved = 0;
        rdnssopt->lifetime = lwip_htonl(RA_ROUTER_LIFETIME_S);
        ip6_addr_copy_to_packed(rdnssopt->rdnss_address[0], rdnss_dns);
    }

    /* --- MTU option --- */
    mtuopt = (struct mtu_option *)((u8_t *)pfxopt + sizeof(struct prefix_option)
                                   + (have_rdnss ? sizeof(struct rdnss_option) : 0U));
    mtuopt->type     = ND6_OPTION_TYPE_MTU;
    mtuopt->length   = 1; /* 8 bytes total */
    mtuopt->reserved = 0;
    mtuopt->mtu      = lwip_htonl((u32_t)s_lan_netif->mtu); /* reflects UI MTU setting */

    /* --- ICMPv6 checksum (over IPv6 pseudo-header) --- */
    ra->chksum = ip6_chksum_pseudo(p,
                                   IP6_NEXTH_ICMP6,
                                   p->tot_len,
                                   &src_addr,
                                   dst);
#if 0
    /* --- Diagnostic: print key RA fields to serial console --- */
    {
        char dbg_dst[IP6ADDR_STRLEN_MAX];
        char dbg_src[IP6ADDR_STRLEN_MAX];
        char dbg_pfx[IP6ADDR_STRLEN_MAX];
        ip6addr_ntoa_r(dst,       dbg_dst, sizeof(dbg_dst));
        ip6addr_ntoa_r(&src_addr, dbg_src, sizeof(dbg_src));
        ip6addr_ntoa_r(&s_prefix, dbg_pfx, sizeof(dbg_pfx));

        io_printf("u560 ra_server: RA->%s src=%s pfx=%s/64"
                  " pfxflags=0x%02x raflags=0x%02x router_lt=%u valid_lt=%u pref_lt=%u pktlen=%u rdnss=%d\r\n",
                  dbg_dst, dbg_src, dbg_pfx,
                  (unsigned)pfxopt->flags, (unsigned)ra->flags,
                  (unsigned)lwip_ntohs(ra->router_lifetime),
                  (unsigned)lwip_ntohl(pfxopt->valid_lifetime),
                  (unsigned)lwip_ntohl(pfxopt->preferred_lifetime),
                  (unsigned)pkt_len, have_rdnss);

    }
    ra_dump_payload_once(p, pkt_len);
#endif
    /* --- Send via IPv6, hop limit = 255 --- */
    {
        err_t rc = ip6_output_if(p,
                                 &src_addr,
                                 dst,
                                 (u8_t)RA_HOP_LIMIT,
                                 0,
                                 IP6_NEXTH_ICMP6,
                                 s_lan_netif);
        if (rc != ERR_OK)
        {
            io_printf("u560 ra_server: ip6_output_if err=%d\r\n", (int)rc);
        }
    }
    pbuf_free(p);
}

/* ------------------------------------------------------------------
 * Raw PCB recv callback: intercept RS (type 133) on the LAN interface
 * and send a unicast RA back to the soliciting node.
 * ------------------------------------------------------------------ */
static u8_t ra_rs_recv(void *arg, struct raw_pcb *pcb,
                       struct pbuf *p, const ip_addr_t *addr)
{
    u16_t icmp_off;
    int   icmp_type;

    (void)arg;
    (void)pcb;

    if (p == NULL)
    {
        return 0;
    }

    /* raw_input() delivers IPv6 packets with p->payload still pointing at the
     * IPv6 header. Skip the IPv6 header to inspect the ICMPv6 payload. */
    icmp_off = (u16_t)ip_current_header_tot_len();
    if (p->tot_len <= icmp_off)
    {
        return 0;
    }

    icmp_type = pbuf_get_at(p, icmp_off);
    if (icmp_type < 0)
    {
        return 0;
    }

    if (addr != NULL && IP_IS_V6(addr))
    {
        const ip6_addr_t *src6 = ip_2_ip6(addr);
        if (!ip6_addr_isany(src6) && ip6_addr_islinklocal(src6))
        {
            ip6_addr_copy(s_last_rs_src, *src6);
            s_last_rs_valid = 1;
        }
        if (!ip6_addr_isany(src6) && ((u8_t)icmp_type == ICMP6_TYPE_RS))
        {
#if 0
            char dbg_rs[IP6ADDR_STRLEN_MAX];
            ip6addr_ntoa_r(src6, dbg_rs, sizeof(dbg_rs));
            io_printf("u560 ra_server: RS from %s -> unicast RA (running=%d)\r\n",
                      dbg_rs, s_running);
#endif
            if (s_running)
            {
                ra_send_to(src6, RA_ROUTER_LIFETIME_S,
                           RA_VALID_LIFETIME_S, RA_PREFERRED_LIFETIME_S);
            }
            else
            {
                io_printf("u560 ra_server: ra_server not running, cached RS\r\n");
            }
        }
    }

    return 0; /* do not eat the RS — lwIP may still want it */
}

/* ------------------------------------------------------------------
 * FreeRTOS timer callback: send unsolicited RA to ff02::1
 * ------------------------------------------------------------------ */
static void ra_timer_cb(TimerHandle_t xTimer)
{
    ip6_addr_t all_nodes;

    (void)xTimer;

    /* Fix: ff02::1 = ff02:0:0:0:0:0:0:1 */
    IP6_ADDR(&all_nodes,
             PP_HTONL(0xff020000UL), 0, 0, PP_HTONL(0x00000001UL));

    LOCK_TCPIP_CORE();
    ra_send_to(&all_nodes, RA_ROUTER_LIFETIME_S,
               RA_VALID_LIFETIME_S, RA_PREFERRED_LIFETIME_S);
    UNLOCK_TCPIP_CORE();
}

/* ------------------------------------------------------------------
 * Public API
 * ------------------------------------------------------------------ */

void u560_ra_server_start(struct netif *lan_netif,
                          const ip6_addr_t *prefix,
                          int stateful)
{
    ip6_addr_t  global_addr;
    s8_t        addr_idx;

    if ((lan_netif == NULL) || (prefix == NULL))
    {
        return;
    }
    if (s_running)
    {
        u560_ra_server_stop();
    }

    s_lan_netif = lan_netif;
    s_stateful  = stateful;

    /* Store prefix with lower 64 bits zeroed */
    ip6_addr_copy(s_prefix, *prefix);
    s_prefix.addr[2] = 0;
    s_prefix.addr[3] = 0;

    /* Assign prefix::1 to the LAN interface (slot 1 = global addr).
     * If the LAN netif already holds a global unicast address from a
     * previous start (e.g. after a WAN IPv6 address change), invalidate
     * it first so the address table slot can be reused.  Link-local
     * addresses (slot 0) are left untouched. */
    ip6_addr_copy(global_addr, s_prefix);
    global_addr.addr[3] = PP_HTONL(1UL);
    ip6_addr_assign_zone(&global_addr, IP6_UNICAST, lan_netif);

    LOCK_TCPIP_CORE();
    {
        u8_t xi;
        for (xi = 0U; xi < LWIP_IPV6_NUM_ADDRESSES; xi++)
        {
            if (ip6_addr_isvalid(netif_ip6_addr_state(lan_netif, xi)) &&
                ip6_addr_isglobal(netif_ip6_addr(lan_netif, xi)))
            {
                netif_ip6_addr_set_state(lan_netif, xi, IP6_ADDR_INVALID);
                break;
            }
        }
    }
    addr_idx = -1;
    if (netif_add_ip6_address(lan_netif, &global_addr, &addr_idx) == ERR_OK
        && addr_idx >= 0)
    {
        netif_ip6_addr_set_state(lan_netif, addr_idx, IP6_ADDR_PREFERRED);
#if 1
        char addr_str[IP6ADDR_STRLEN_MAX];
        ip6addr_ntoa_r(&global_addr, addr_str, sizeof(addr_str));
        io_printf("u560 ra_server: br1 global addr %s (slot %d)\r\n",
                  addr_str, (int)addr_idx);
#endif
    }
    else
    {
        io_printf("u560 ra_server: br1 add global addr failed\r\n");
    }

    /* Register raw PCB to intercept RS packets on LAN interface */
    ra_bind_rs_pcb(lan_netif);
    UNLOCK_TCPIP_CORE();

    /* Periodic RA timer */
    s_timer = xTimerCreate("ra_timer",
                           pdMS_TO_TICKS(RA_PERIOD_MS),
                           pdTRUE,   /* auto-reload */
                           NULL,
                           ra_timer_cb);
    if (s_timer != NULL)
    {
        (void)xTimerStart(s_timer, 0);
    }

    s_running = 1;

    if (s_last_rs_valid)
    {
        LOCK_TCPIP_CORE();
        ra_send_to(&s_last_rs_src, RA_ROUTER_LIFETIME_S,
                   RA_VALID_LIFETIME_S, RA_PREFERRED_LIFETIME_S);  /* unicast reply to cached RS */
        UNLOCK_TCPIP_CORE();
    }

    /* Always send an immediate unsolicited RA to ff02::1 so any client
     * that missed the unicast RA (or never sent an RS) gets the prefix
     * without waiting up to RA_PERIOD_MS (30 s). */
    {
        ip6_addr_t all_nodes;
        IP6_ADDR(&all_nodes, PP_HTONL(0xff020000UL), 0, 0, PP_HTONL(0x00000001UL));
        LOCK_TCPIP_CORE();
        ra_send_to(&all_nodes, RA_ROUTER_LIFETIME_S,
                   RA_VALID_LIFETIME_S, RA_PREFERRED_LIFETIME_S);
        UNLOCK_TCPIP_CORE();
    }

    io_printf("u560 ra_server: started mode=%s\r\n",
              stateful ? "stateful" : "SLAAC");
}

/* Switch RA flags to stateful mode at runtime (M=1, O=1, A=0). */
void u560_ra_server_set_stateful(int stateful)
{
    s_stateful = stateful;
}

/* Callback executed inside tcpip_thread to send the unsolicited RA. */
static void ra_send_now_cb(void *arg)
{
    ip6_addr_t all_nodes;
    (void)arg;
    if (!s_running) return;
    IP6_ADDR(&all_nodes, PP_HTONL(0xff020000UL), 0, 0, PP_HTONL(0x00000001UL));
    ra_send_to(&all_nodes, RA_ROUTER_LIFETIME_S,
               RA_VALID_LIFETIME_S, RA_PREFERRED_LIFETIME_S);
}

/* Trigger an immediate unsolicited RA to ff02::1 (e.g. after mode change).
 * Safe to call from ANY context (tcpip_thread, CGI, other tasks):
 * tcpip_callback() posts to tcpip_thread's mailbox without acquiring the
 * core lock, so it never deadlocks when called from within tcpip_thread.  */
void u560_ra_server_send_now(void)
{
    if (!s_running) return;
    (void)tcpip_callback(ra_send_now_cb, NULL);
}

/*
 * Send a single RA with the current prefix at valid_lifetime=0 / preferred_lifetime=0
 * so that SLAAC clients immediately remove addresses derived from the old prefix.
 * Must be called before u560_ra_server_stop() when the WAN prefix is changing.
 */
/*
 * full_withdraw=0 (prefix change): router_lifetime stays, only prefix lifetimes=0.
 * full_withdraw=1 (full teardown): router_lifetime=0 too, and send unicast to the
 *                                  cached RS source so that host removes its default route.
 */
void u560_ra_server_deprecate_prefix(int full_withdraw)
{
    ip6_addr_t all_nodes;
    u16_t router_lt = full_withdraw ? 0U : (u16_t)RA_ROUTER_LIFETIME_S;

    if (!s_running || s_lan_netif == NULL) { return; }

    IP6_ADDR(&all_nodes, PP_HTONL(0xff020000UL), 0, 0, PP_HTONL(0x00000001UL));

    LOCK_TCPIP_CORE();
    if (full_withdraw && s_last_rs_valid)
    {
        ra_send_to(&s_last_rs_src, 0U, 0U, 0U);
    }
    ra_send_to(&all_nodes, router_lt, 0U, 0U);
    UNLOCK_TCPIP_CORE();

    io_printf("u560 ra_server: retirement RA sent (router_lt=%u)\r\n",
              (unsigned)router_lt);
}

void u560_ra_server_stop(void)
{
    if (s_timer != NULL)
    {
        (void)xTimerStop(s_timer, 0);
        (void)xTimerDelete(s_timer, 0);
        s_timer = NULL;
    }
    if (s_rs_pcb != NULL)
    {
        LOCK_TCPIP_CORE();
        raw_remove(s_rs_pcb);
        UNLOCK_TCPIP_CORE();
        s_rs_pcb = NULL;
    }
    /* Remove the prefix::1 global unicast address that was assigned to the
     * LAN netif during ra_server_start().  Without this the address lingers
     * in br1's table even after the WAN IPv6 address is withdrawn. */
    if (s_lan_netif != NULL)
    {
        u8_t xi;
        LOCK_TCPIP_CORE();
        for (xi = 0U; xi < LWIP_IPV6_NUM_ADDRESSES; xi++)
        {
            if (ip6_addr_isvalid(netif_ip6_addr_state(s_lan_netif, xi)) &&
                ip6_addr_isglobal(netif_ip6_addr(s_lan_netif, xi)))
            {
                netif_ip6_addr_set_state(s_lan_netif, xi, IP6_ADDR_INVALID);
            }
        }
        UNLOCK_TCPIP_CORE();
    }
    s_running    = 0;
    s_lan_netif  = NULL;
}
