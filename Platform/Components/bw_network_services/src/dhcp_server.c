/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dhcp_server.c
Description : DHCPv4 server for lwIP network interfaces.
History:
***************************************************************************/

#include "dhcp_server.h"
#include "u560_netif.h"

#include "mod_network_config.h"
#include "nand_lfs_port.h"
#include "lfs.h"

#include "FreeRTOS.h"
#include "task.h"

#include "lwip/udp.h"
#include "lwip/pbuf.h"
#include "lwip/ip_addr.h"
#include "lwip/ip.h"
#include "lwip/netif.h"
#include "lwip/tcpip.h"

#include <string.h>
#include <stdint.h>
#include <stdio.h>

/* ---- DHCP/BOOTP constants ---- */
#define DHCP_SERVER_PORT   67u
#define DHCP_CLIENT_PORT   68u

#define BOOTP_REQUEST      1u
#define BOOTP_REPLY        2u

/* DHCP message types (option 53) */
#define DHCP_MSG_DISCOVER  1u
#define DHCP_MSG_OFFER     2u
#define DHCP_MSG_REQUEST   3u
#define DHCP_MSG_DECLINE   4u
#define DHCP_MSG_ACK       5u
#define DHCP_MSG_NAK       6u
#define DHCP_MSG_RELEASE   7u
#define DHCP_MSG_INFORM    8u

static const char *dhcp_msg_type_name(uint8_t msg_type)
{
    switch (msg_type) {
    case DHCP_MSG_DISCOVER:
        return "DISCOVER";
    case DHCP_MSG_OFFER:
        return "OFFER";
    case DHCP_MSG_REQUEST:
        return "REQUEST";
    case DHCP_MSG_DECLINE:
        return "DECLINE";
    case DHCP_MSG_ACK:
        return "ACK";
    case DHCP_MSG_NAK:
        return "NAK";
    case DHCP_MSG_RELEASE:
        return "RELEASE";
    case DHCP_MSG_INFORM:
        return "INFORM";
    default:
        return "UNKNOWN";
    }
}

/* Magic cookie (RFC 2131) */
#define DHCP_MAGIC_0  0x63u
#define DHCP_MAGIC_1  0x82u
#define DHCP_MAGIC_2  0x53u
#define DHCP_MAGIC_3  0x63u

/* Byte offset of the fixed DHCP header fields */
#define DHCP_OFF_OP       0u
#define DHCP_OFF_HTYPE    1u
#define DHCP_OFF_HLEN     2u
#define DHCP_OFF_XID      4u    /* 4 bytes, big-endian */
#define DHCP_OFF_FLAGS    10u   /* 2 bytes */
#define DHCP_OFF_CIADDR   12u   /* 4 bytes */
#define DHCP_OFF_YIADDR   16u   /* 4 bytes */
#define DHCP_OFF_SIADDR   20u   /* 4 bytes */
#define DHCP_OFF_CHADDR   28u   /* 16 bytes (first 6 = MAC) */
#define DHCP_OFF_MAGIC    236u  /* 4 bytes */
#define DHCP_FIXED_LEN    240u  /* first options byte */

#define DHCP_STATIC_IP_PATH           MOD_CFG_DIR "/dhcp_static.txt"
#define DHCP_DECLINE_HOLD_SECONDS     300UL
#define DHCP_CLIENT_MISS_GRACE_SECONDS 5UL

/* ---- State ---- */
static struct udp_pcb    *s_pcb     = NULL;
static int                s_running = 0;
static struct netif      *s_netif   = NULL;
static volatile dhcp_server_wan_mode_t s_wan_mode = DHCP_SERVER_WAN_NO_WAN;

/* ---- Internal helpers ---- */

typedef struct {
    uint32_t xid;
    uint8_t  chaddr[6];
    uint8_t  ciaddr[4];
    uint8_t  requested_ip[4];
    uint8_t  has_requested_ip;
    char     hostname[32];
} dhcp_req_t;

typedef struct {
    uint8_t    valid;
    uint8_t    mac[6];
    ip4_addr_t ip;
    uint32_t   granted_tick;
    uint32_t   connected_tick;
    TickType_t missing_tick;
    uint32_t   lease_sec;
    uint8_t    missing;
    char       hostname[32];
    char       conn_type[8];
} dhcp_lease_entry_t;

static dhcp_lease_entry_t s_leases[DHCP_SERVER_MAX_CLIENTS];

static void dhcp_copy_text(char *dst, size_t dst_size, const char *src);

static int dhcp_server_lease_active(dhcp_lease_entry_t *lease,
                                    TickType_t now,
                                    uint32_t *elapsed_sec)
{
    uint32_t lease_elapsed_ticks;
    uint32_t lease_elapsed;
    uint32_t connected_elapsed_ticks;
    uint32_t connected_elapsed;
    char conn_type[8];

    if ((lease == NULL) || (lease->valid == 0u)) {
        return 0;
    }

    lease_elapsed_ticks = (uint32_t)((uint32_t)now - lease->granted_tick);
    lease_elapsed = lease_elapsed_ticks / (uint32_t)configTICK_RATE_HZ;
    if (lease_elapsed >= lease->lease_sec) {
        memset(lease, 0, sizeof(*lease));
        return 0;
    }

    if (u560_netif_get_learned_client_info(lease->mac,
                                           conn_type,
                                           sizeof(conn_type)) == 0) {
        if (lease->missing == 0u) {
            lease->missing = 1u;
            lease->missing_tick = now;
        } else if ((TickType_t)(now - lease->missing_tick) >=
                   pdMS_TO_TICKS(DHCP_CLIENT_MISS_GRACE_SECONDS * 1000UL)) {
            memset(lease, 0, sizeof(*lease));
            return 0;
        }
    } else {
        lease->missing = 0u;
        dhcp_copy_text(lease->conn_type, sizeof(lease->conn_type), conn_type);
    }

    if (elapsed_sec != NULL) {
        connected_elapsed_ticks = (uint32_t)((uint32_t)now - lease->connected_tick);
        connected_elapsed = connected_elapsed_ticks / (uint32_t)configTICK_RATE_HZ;
        *elapsed_sec = connected_elapsed;
    }

    return 1;
}

typedef struct {
    uint8_t    valid;
    ip4_addr_t ip;
    TickType_t marked_tick;
} dhcp_conflict_entry_t;

static dhcp_conflict_entry_t s_conflicts[DHCP_SERVER_MAX_CLIENTS];

typedef struct {
    uint8_t valid;
    uint8_t mac[6];
    uint8_t ip[4];
} dhcp_static_map_t;

typedef struct {
    uint8_t  enabled;
    uint8_t  server_ip[4];
    uint8_t  start_ip[4];
    uint8_t  end_ip[4];
    uint8_t  mask[4];
    uint8_t  dns_manual;
    uint8_t  dns_count;
    uint8_t  dns_ip[2][4];
    dhcp_static_map_t static_maps[DHCP_SERVER_MAX_CLIENTS];
    uint32_t lease_seconds;
} dhcp_runtime_cfg_t;

static dhcp_runtime_cfg_t s_runtime_cfg;

static void dhcp_copy_text(char *dst, size_t dst_size, const char *src)
{
    size_t len;

    if ((dst == NULL) || (dst_size == 0u)) {
        return;
    }

    if (src == NULL) {
        src = "";
    }
    len = strlen(src);
    if (len >= dst_size) {
        len = dst_size - 1u;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static void dhcp_set_default_runtime_cfg(dhcp_runtime_cfg_t *cfg)
{
    if (cfg == NULL) {
        return;
    }

    cfg->enabled = 1u;
    cfg->server_ip[0] = MOD_LAN_OCTET0;
    cfg->server_ip[1] = MOD_LAN_OCTET1;
    cfg->server_ip[2] = MOD_DHCP_DEFAULT_SUBNET;
    cfg->server_ip[3] = MOD_LAN_HOST_ADDR;
    cfg->start_ip[0] = MOD_LAN_OCTET0;
    cfg->start_ip[1] = MOD_LAN_OCTET1;
    cfg->start_ip[2] = MOD_DHCP_DEFAULT_SUBNET;
    cfg->start_ip[3] = MOD_DHCP_DEFAULT_START_HOST;
    cfg->end_ip[0] = MOD_LAN_OCTET0;
    cfg->end_ip[1] = MOD_LAN_OCTET1;
    cfg->end_ip[2] = MOD_DHCP_DEFAULT_SUBNET;
    cfg->end_ip[3] = MOD_DHCP_DEFAULT_END_HOST;
    cfg->mask[0] = MOD_LAN_MASK_OCTET0;
    cfg->mask[1] = MOD_LAN_MASK_OCTET1;
    cfg->mask[2] = MOD_LAN_MASK_OCTET2;
    cfg->mask[3] = MOD_LAN_MASK_OCTET3;
    cfg->dns_manual = 0u;
    cfg->dns_count = 0u;
    memset(cfg->dns_ip, 0, sizeof(cfg->dns_ip));
    memset(cfg->static_maps, 0, sizeof(cfg->static_maps));
    cfg->lease_seconds = DHCP_DEFAULT_LEASE_SECONDS;
}

static int dhcp_parse_ipv4_text(const char *text, uint8_t out[4])
{
    unsigned int octet0;
    unsigned int octet1;
    unsigned int octet2;
    unsigned int octet3;
    char tail;

    if ((text == NULL) || (out == NULL)) {
        return 0;
    }

    if (sscanf(text, "%u.%u.%u.%u%c",
               &octet0, &octet1, &octet2, &octet3, &tail) != 4) {
        return 0;
    }

    if (octet0 > 255u || octet1 > 255u || octet2 > 255u || octet3 > 255u) {
        return 0;
    }

    out[0] = (uint8_t)octet0;
    out[1] = (uint8_t)octet1;
    out[2] = (uint8_t)octet2;
    out[3] = (uint8_t)octet3;
    return 1;
}

static uint32_t dhcp_ipv4_to_u32(const uint8_t ip[4])
{
    return ((uint32_t)ip[0] << 24u) |
           ((uint32_t)ip[1] << 16u) |
           ((uint32_t)ip[2] << 8u) |
           (uint32_t)ip[3];
}

static int dhcp_parse_mac_text(const char *text, uint8_t mac[6])
{
    unsigned int m0;
    unsigned int m1;
    unsigned int m2;
    unsigned int m3;
    unsigned int m4;
    unsigned int m5;
    char tail;

    if ((text == NULL) || (mac == NULL)) {
        return 0;
    }

    if (sscanf(text, "%x:%x:%x:%x:%x:%x%c",
               &m0, &m1, &m2, &m3, &m4, &m5, &tail) != 6) {
        return 0;
    }

    if (m0 > 255u || m1 > 255u || m2 > 255u ||
        m3 > 255u || m4 > 255u || m5 > 255u) {
        return 0;
    }

    mac[0] = (uint8_t)m0;
    mac[1] = (uint8_t)m1;
    mac[2] = (uint8_t)m2;
    mac[3] = (uint8_t)m3;
    mac[4] = (uint8_t)m4;
    mac[5] = (uint8_t)m5;
    return 1;
}

static int dhcp_runtime_cfg_valid(const dhcp_runtime_cfg_t *cfg)
{
    if (cfg == NULL) {
        return 0;
    }

    if (cfg->server_ip[0] != MOD_LAN_OCTET0 || cfg->server_ip[1] != MOD_LAN_OCTET1 ||
        cfg->server_ip[2] < MOD_LAN_SUBNET_MIN || cfg->server_ip[2] > MOD_LAN_SUBNET_MAX ||
        cfg->server_ip[3] != MOD_LAN_HOST_ADDR) {
        return 0;
    }
    if (cfg->start_ip[0] != cfg->server_ip[0] ||
        cfg->start_ip[1] != cfg->server_ip[1] ||
        cfg->start_ip[2] != cfg->server_ip[2] ||
        cfg->start_ip[3] < 2u || cfg->start_ip[3] > 254u) {
        return 0;
    }
    if (cfg->end_ip[0] != cfg->server_ip[0] ||
        cfg->end_ip[1] != cfg->server_ip[1] ||
        cfg->end_ip[2] != cfg->server_ip[2] ||
        cfg->end_ip[3] < 2u || cfg->end_ip[3] > 254u) {
        return 0;
    }

    return dhcp_ipv4_to_u32(cfg->start_ip) <= dhcp_ipv4_to_u32(cfg->end_ip);
}

static void dhcp_u32_to_ipv4(uint32_t value, uint8_t out[4])
{
    out[0] = (uint8_t)(value >> 24u);
    out[1] = (uint8_t)(value >> 16u);
    out[2] = (uint8_t)(value >> 8u);
    out[3] = (uint8_t)value;
}

static void dhcp_load_static_maps(dhcp_runtime_cfg_t *cfg)
{
    lfs_file_t f;
    char buf[640];
    lfs_ssize_t n;
    char *line;
    char *next;
    int count = 0;

    if ((cfg == NULL) || !g_lfs_data_mounted) {
        return;
    }

    if (lfs_file_open(&g_lfs_data, &f, DHCP_STATIC_IP_PATH, LFS_O_RDONLY) != LFS_ERR_OK) {
        return;
    }

    n = lfs_file_read(&g_lfs_data, &f, buf, (lfs_size_t)(sizeof(buf) - 1u));
    lfs_file_close(&g_lfs_data, &f);
    if (n <= 0) {
        return;
    }
    buf[n] = '\0';

    line = buf;
    while ((line != NULL) && (*line != '\0') && (count < DHCP_SERVER_MAX_CLIENTS)) {
        char mac_text[20];
        char ip_text[20];
        uint8_t mac[6];
        uint8_t ip[4];

        next = strchr(line, '\n');
        if (next != NULL) {
            *next = '\0';
            next++;
        }

        if ((sscanf(line, "%19s %19s", mac_text, ip_text) == 2) &&
            dhcp_parse_mac_text(mac_text, mac) &&
            dhcp_parse_ipv4_text(ip_text, ip)) {
            cfg->static_maps[count].valid = 1u;
            memcpy(cfg->static_maps[count].mac, mac, sizeof(mac));
            memcpy(cfg->static_maps[count].ip, ip, sizeof(ip));
            count++;
        }

        line = next;
    }
}

static void dhcp_load_runtime_cfg(dhcp_runtime_cfg_t *cfg)
{
    dhcp_set_default_runtime_cfg(cfg);
    dhcp_load_static_maps(cfg);
}

static void dhcp_refresh_runtime_cfg(void)
{
    dhcp_runtime_cfg_t cfg;

    dhcp_load_runtime_cfg(&cfg);
    taskENTER_CRITICAL();
    memcpy(&s_runtime_cfg, &cfg, sizeof(s_runtime_cfg));
    taskEXIT_CRITICAL();
}

static uint32_t dhcp_effective_lease_seconds(const dhcp_runtime_cfg_t *cfg)
{
    if (cfg == NULL) {
        return DHCP_DEFAULT_LEASE_SECONDS;
    }

    return (cfg->lease_seconds != 0u) ? cfg->lease_seconds : DHCP_DEFAULT_LEASE_SECONDS;
}

static int dhcp_wan_is_ipv6_only(void)
{
    return (s_wan_mode == DHCP_SERVER_WAN_IPV6_ONLY);
}

static int dhcp_ipv4_equal(const uint8_t lhs[4], const uint8_t rhs[4])
{
    return memcmp(lhs, rhs, 4u) == 0;
}

static uint32_t dhcp_ip4_addr_to_u32(const ip4_addr_t *ip)
{
    uint8_t addr[4];

    if (ip == NULL) {
        return 0u;
    }

    addr[0] = ip4_addr1(ip);
    addr[1] = ip4_addr2(ip);
    addr[2] = ip4_addr3(ip);
    addr[3] = ip4_addr4(ip);
    return dhcp_ipv4_to_u32(addr);
}

static int dhcp_conflict_is_active(uint32_t addr)
{
    TickType_t now;
    int i;

    now = xTaskGetTickCount();
    for (i = 0; i < DHCP_SERVER_MAX_CLIENTS; i++) {
        uint32_t elapsed_ticks;
        uint32_t elapsed_sec;

        if (s_conflicts[i].valid == 0u) {
            continue;
        }

        elapsed_ticks = (uint32_t)((uint32_t)now - (uint32_t)s_conflicts[i].marked_tick);
        elapsed_sec = elapsed_ticks / (uint32_t)configTICK_RATE_HZ;
        if (elapsed_sec >= DHCP_DECLINE_HOLD_SECONDS) {
            s_conflicts[i].valid = 0u;
            continue;
        }

        if (dhcp_ip4_addr_to_u32(&s_conflicts[i].ip) == addr) {
            return 1;
        }
    }

    return 0;
}

static void dhcp_mark_conflict(const uint8_t addr[4])
{
    uint32_t target;
    TickType_t now;
    int free_slot = -1;
    int oldest_slot = 0;
    uint32_t oldest_age = 0u;
    int i;

    if (addr == NULL) {
        return;
    }

    target = dhcp_ipv4_to_u32(addr);
    now = xTaskGetTickCount();

    for (i = 0; i < DHCP_SERVER_MAX_CLIENTS; i++) {
        uint32_t age;

        if (s_conflicts[i].valid == 0u) {
            if (free_slot < 0) {
                free_slot = i;
            }
            continue;
        }

        if (dhcp_ip4_addr_to_u32(&s_conflicts[i].ip) == target) {
            s_conflicts[i].marked_tick = now;
            return;
        }

        age = (uint32_t)((uint32_t)now - (uint32_t)s_conflicts[i].marked_tick);
        if (age >= oldest_age) {
            oldest_age = age;
            oldest_slot = i;
        }
    }

    if (free_slot >= 0) {
        oldest_slot = free_slot;
    }

    s_conflicts[oldest_slot].valid = 1u;
    IP4_ADDR(&s_conflicts[oldest_slot].ip, addr[0], addr[1], addr[2], addr[3]);
    s_conflicts[oldest_slot].marked_tick = now;
}

static void dhcp_clear_lease_by_mac(const uint8_t mac[6])
{
    int i;

    if (mac == NULL) {
        return;
    }

    for (i = 0; i < DHCP_SERVER_MAX_CLIENTS; i++) {
        if (s_leases[i].valid && (memcmp(s_leases[i].mac, mac, 6u) == 0)) {
            memset(&s_leases[i], 0, sizeof(s_leases[i]));
            return;
        }
    }
}

static int dhcp_static_ip_reserved(const dhcp_runtime_cfg_t *cfg,
                                   uint32_t candidate,
                                   const uint8_t mac[6])
{
    int i;

    if (cfg == NULL) {
        return 0;
    }

    for (i = 0; i < DHCP_SERVER_MAX_CLIENTS; i++) {
        if (cfg->static_maps[i].valid == 0u) {
            continue;
        }
        if (dhcp_ipv4_to_u32(cfg->static_maps[i].ip) != candidate) {
            continue;
        }
        if ((mac != NULL) && (memcmp(cfg->static_maps[i].mac, mac, 6u) == 0)) {
            return 0;
        }
        return 1;
    }

    return 0;
}

static void dhcp_pick_client_ip(const dhcp_runtime_cfg_t *cfg,
                                const dhcp_req_t *req,
                                uint8_t client_ip[4])
{
    uint32_t start_addr;
    uint32_t end_addr;
    uint32_t server_addr;
    uint32_t candidate;
    int      i;

    start_addr  = dhcp_ipv4_to_u32(cfg->start_ip);
    end_addr    = dhcp_ipv4_to_u32(cfg->end_ip);
    server_addr = dhcp_ipv4_to_u32(cfg->server_ip);

    /* 1. Static mapping overrides dynamic lease reuse. */
    if (req != NULL) {
        for (i = 0; i < DHCP_SERVER_MAX_CLIENTS; i++) {
            if ((cfg->static_maps[i].valid != 0u) &&
                (memcmp(cfg->static_maps[i].mac, req->chaddr, 6u) == 0)) {
                memcpy(client_ip, cfg->static_maps[i].ip, 4u);
                return;
            }
        }
    }

    /* 2. If this MAC already has a valid lease, reuse the same IP for stability. */
    if (req != NULL) {
        for (i = 0; i < DHCP_SERVER_MAX_CLIENTS; i++) {
            if (s_leases[i].valid &&
                (memcmp(s_leases[i].mac, req->chaddr, 6u) == 0)) {
                uint32_t lease_addr = dhcp_ip4_addr_to_u32(&s_leases[i].ip);

                if (dhcp_conflict_is_active(lease_addr) ||
                    dhcp_static_ip_reserved(cfg, lease_addr, req->chaddr)) {
                    memset(&s_leases[i], 0, sizeof(s_leases[i]));
                    break;
                }
                client_ip[0] = ip4_addr1(&s_leases[i].ip);
                client_ip[1] = ip4_addr2(&s_leases[i].ip);
                client_ip[2] = ip4_addr3(&s_leases[i].ip);
                client_ip[3] = ip4_addr4(&s_leases[i].ip);
                return;
            }
        }
    }

    /* 3. Scan [start_ip..end_ip] for the first address not in use by any
     *    other active lease.  Skip the server's own IP. */
    for (candidate = start_addr; candidate <= end_addr; candidate++) {
        int in_use = 0;

        if (candidate == server_addr) {
            continue;
        }
        if (dhcp_conflict_is_active(candidate)) {
            continue;
        }
        if (dhcp_static_ip_reserved(cfg, candidate, NULL)) {
            continue;
        }

        for (i = 0; i < DHCP_SERVER_MAX_CLIENTS; i++) {
            uint8_t lip[4];

            if (!s_leases[i].valid) {
                continue;
            }
            lip[0] = ip4_addr1(&s_leases[i].ip);
            lip[1] = ip4_addr2(&s_leases[i].ip);
            lip[2] = ip4_addr3(&s_leases[i].ip);
            lip[3] = ip4_addr4(&s_leases[i].ip);
            if (dhcp_ipv4_to_u32(lip) == candidate) {
                in_use = 1;
                break;
            }
        }

        if (!in_use) {
            dhcp_u32_to_ipv4(candidate, client_ip);
            return;
        }
    }

    /* 4. Pool exhausted: fall back to start_ip. */
    dhcp_u32_to_ipv4(start_addr, client_ip);
}

static void dhcp_fill_dns_options(const dhcp_runtime_cfg_t *cfg,
                                  uint8_t dns_ip[2][4],
                                  uint8_t *dns_count)
{
    if ((cfg == NULL) || (dns_count == NULL)) {
        return;
    }

    *dns_count = 0u;
    if (cfg->dns_manual && (cfg->dns_count > 0u)) {
        memcpy(dns_ip[0], cfg->dns_ip[0], 4u);
        *dns_count = 1u;
        if (cfg->dns_count > 1u) {
            memcpy(dns_ip[1], cfg->dns_ip[1], 4u);
            *dns_count = 2u;
        }
        return;
    }

    dns_ip[0][0] = MOD_DEFAULT_DNS1_OCTET0;
    dns_ip[0][1] = MOD_DEFAULT_DNS1_OCTET1;
    dns_ip[0][2] = MOD_DEFAULT_DNS1_OCTET2;
    dns_ip[0][3] = MOD_DEFAULT_DNS1_OCTET3;
    dns_ip[1][0] = MOD_DEFAULT_DNS2_OCTET0;
    dns_ip[1][1] = MOD_DEFAULT_DNS2_OCTET1;
    dns_ip[1][2] = MOD_DEFAULT_DNS2_OCTET2;
    dns_ip[1][3] = MOD_DEFAULT_DNS2_OCTET3;
    *dns_count = 2u;
}

static void dhcp_get_requested_ip(const dhcp_req_t *req, uint8_t out[4], int *has_ip)
{
    if ((req == NULL) || (out == NULL) || (has_ip == NULL)) {
        return;
    }

    if (req->has_requested_ip) {
        memcpy(out, req->requested_ip, 4u);
        *has_ip = 1;
        return;
    }

    if (req->ciaddr[0] != 0u || req->ciaddr[1] != 0u || req->ciaddr[2] != 0u || req->ciaddr[3] != 0u) {
        memcpy(out, req->ciaddr, 4u);
        *has_ip = 1;
        return;
    }

    *has_ip = 0;
}

static void dhcp_send_reply(struct udp_pcb *pcb,
                             const dhcp_req_t *req,
                             uint8_t msg_type)
{
    /* 240 bytes fixed header + options (max ~60) */
    uint8_t     buf[300];
    uint16_t    opt;
    struct pbuf *p;
    ip_addr_t   dst;
    const ip_addr_t *src_ip;
    err_t send_ret;
    dhcp_runtime_cfg_t cfg;
    uint8_t client_ip[4];
    uint8_t dns_ip[2][4];
    uint8_t dns_count;
    uint32_t effective_lease;

    memset(buf, 0, sizeof(buf));

    if ((pcb == NULL) || (req == NULL) || (s_netif == NULL)) {
        return;
    }

    memcpy(&cfg, &s_runtime_cfg, sizeof(cfg));
    if (!cfg.enabled) {
        return;
    }
    dhcp_pick_client_ip(&cfg, req, client_ip);

    /* BOOTP fixed fields */
    buf[DHCP_OFF_OP]    = BOOTP_REPLY;
    buf[DHCP_OFF_HTYPE] = 1u;           /* Ethernet */
    buf[DHCP_OFF_HLEN]  = 6u;

    /* xid (big-endian) */
    buf[DHCP_OFF_XID]     = (uint8_t)(req->xid >> 24);
    buf[DHCP_OFF_XID + 1] = (uint8_t)(req->xid >> 16);
    buf[DHCP_OFF_XID + 2] = (uint8_t)(req->xid >>  8);
    buf[DHCP_OFF_XID + 3] = (uint8_t)(req->xid      );

    /* flags: set broadcast bit so client can receive before IP is assigned */
    buf[DHCP_OFF_FLAGS] = 0x80u;

    if (msg_type != DHCP_MSG_NAK) {
        /* yiaddr: offered client IP */
        buf[DHCP_OFF_YIADDR]     = client_ip[0];
        buf[DHCP_OFF_YIADDR + 1] = client_ip[1];
        buf[DHCP_OFF_YIADDR + 2] = client_ip[2];
        buf[DHCP_OFF_YIADDR + 3] = client_ip[3];

        /* siaddr: server IP */
        buf[DHCP_OFF_SIADDR]     = cfg.server_ip[0];
        buf[DHCP_OFF_SIADDR + 1] = cfg.server_ip[1];
        buf[DHCP_OFF_SIADDR + 2] = cfg.server_ip[2];
        buf[DHCP_OFF_SIADDR + 3] = cfg.server_ip[3];
    }

    /* chaddr: echo client MAC */
    memcpy(buf + DHCP_OFF_CHADDR, req->chaddr, 6u);

    /* magic cookie */
    buf[DHCP_OFF_MAGIC]     = DHCP_MAGIC_0;
    buf[DHCP_OFF_MAGIC + 1] = DHCP_MAGIC_1;
    buf[DHCP_OFF_MAGIC + 2] = DHCP_MAGIC_2;
    buf[DHCP_OFF_MAGIC + 3] = DHCP_MAGIC_3;

    /* Options */
    opt = (uint16_t)DHCP_FIXED_LEN;

    /* 53: message type */
    buf[opt++] = 53u; buf[opt++] = 1u; buf[opt++] = msg_type;

    /* 54: server identifier */
    buf[opt++] = 54u; buf[opt++] = 4u;
    buf[opt++] = cfg.server_ip[0]; buf[opt++] = cfg.server_ip[1];
    buf[opt++] = cfg.server_ip[2]; buf[opt++] = cfg.server_ip[3];

    if (msg_type == DHCP_MSG_NAK) {
        /* 255: end */
        buf[opt++] = 255u;

        p = pbuf_alloc(PBUF_TRANSPORT, opt, PBUF_RAM);
        if (p == NULL) {
            return;
        }

        pbuf_take(p, buf, opt);

        IP_ADDR4(&dst, 255u, 255u, 255u, 255u);
        src_ip = netif_ip_addr4(s_netif);
        send_ret = udp_sendto_if_src(pcb, p, &dst, DHCP_CLIENT_PORT, s_netif, src_ip);
        io_printf("u560 dhcp: tx %s if=%c%c%d ret=%d chaddr=%02x:%02x:%02x:%02x:%02x:%02x\r\n",
                  dhcp_msg_type_name(msg_type),
                  s_netif->name[0], s_netif->name[1], s_netif->num,
                  (int)send_ret,
                  req->chaddr[0], req->chaddr[1], req->chaddr[2],
                  req->chaddr[3], req->chaddr[4], req->chaddr[5]);
        pbuf_free(p);
        return;
    }

    dhcp_fill_dns_options(&cfg, dns_ip, &dns_count);
    effective_lease = dhcp_effective_lease_seconds(&cfg);

    /* 51: lease time */
    buf[opt++] = 51u; buf[opt++] = 4u;
    buf[opt++] = (uint8_t)(effective_lease >> 24u);
    buf[opt++] = (uint8_t)(effective_lease >> 16u);
    buf[opt++] = (uint8_t)(effective_lease >> 8u);
    buf[opt++] = (uint8_t)effective_lease;

    /* 1: subnet mask */
    buf[opt++] = 1u; buf[opt++] = 4u;
    buf[opt++] = cfg.mask[0]; buf[opt++] = cfg.mask[1];
    buf[opt++] = cfg.mask[2]; buf[opt++] = cfg.mask[3];

    if (!dhcp_wan_is_ipv6_only()) {
        /* 3: router (default gateway = LAN server) */
        buf[opt++] = 3u; buf[opt++] = 4u;
        buf[opt++] = cfg.server_ip[0]; buf[opt++] = cfg.server_ip[1];
        buf[opt++] = cfg.server_ip[2]; buf[opt++] = cfg.server_ip[3];

        /* 6: DNS server */
        if (dns_count > 0u) {
            uint8_t dns_idx;

            buf[opt++] = 6u;
            buf[opt++] = (uint8_t)(dns_count * 4u);
            for (dns_idx = 0u; dns_idx < dns_count; dns_idx++) {
                buf[opt++] = dns_ip[dns_idx][0];
                buf[opt++] = dns_ip[dns_idx][1];
                buf[opt++] = dns_ip[dns_idx][2];
                buf[opt++] = dns_ip[dns_idx][3];
            }
        }
    }

    /* 255: end */
    buf[opt++] = 255u;

    p = pbuf_alloc(PBUF_TRANSPORT, opt, PBUF_RAM);
    if (p == NULL) {
        return;
    }

    pbuf_take(p, buf, opt);

    IP_ADDR4(&dst, 255u, 255u, 255u, 255u);
    src_ip = netif_ip_addr4(s_netif);
    send_ret = udp_sendto_if_src(pcb, p, &dst, DHCP_CLIENT_PORT, s_netif, src_ip);
    io_printf("u560 dhcp: tx %s if=%c%c%d ret=%d yiaddr=%u.%u.%u.%u chaddr=%02x:%02x:%02x:%02x:%02x:%02x\r\n",
              dhcp_msg_type_name(msg_type),
              s_netif->name[0], s_netif->name[1], s_netif->num,
              (int)send_ret,
              client_ip[0], client_ip[1], client_ip[2], client_ip[3],
              req->chaddr[0], req->chaddr[1], req->chaddr[2],
              req->chaddr[3], req->chaddr[4], req->chaddr[5]);
    pbuf_free(p);
}

/*
 * RFC 2131 4.3.5: a DHCPINFORM asks only for configuration parameters, not an
 * address. Reply with a DHCPACK unicast to ciaddr, carrying no yiaddr and no
 * lease time (option 51).
 */
static void dhcp_send_inform_ack(struct udp_pcb *pcb, const dhcp_req_t *req)
{
    uint8_t     buf[300];
    uint16_t    opt;
    struct pbuf *p;
    ip_addr_t   dst;
    const ip_addr_t *src_ip;
    err_t send_ret;
    dhcp_runtime_cfg_t cfg;
    uint8_t dns_ip[2][4];
    uint8_t dns_count;

    memset(buf, 0, sizeof(buf));

    if ((pcb == NULL) || (req == NULL) || (s_netif == NULL)) {
        return;
    }

    memcpy(&cfg, &s_runtime_cfg, sizeof(cfg));
    if (!cfg.enabled) {
        return;
    }

    /* BOOTP fixed fields */
    buf[DHCP_OFF_OP]    = BOOTP_REPLY;
    buf[DHCP_OFF_HTYPE] = 1u;   /* Ethernet */
    buf[DHCP_OFF_HLEN]  = 6u;

    /* xid (big-endian) */
    buf[DHCP_OFF_XID]     = (uint8_t)(req->xid >> 24);
    buf[DHCP_OFF_XID + 1] = (uint8_t)(req->xid >> 16);
    buf[DHCP_OFF_XID + 2] = (uint8_t)(req->xid >>  8);
    buf[DHCP_OFF_XID + 3] = (uint8_t)(req->xid      );

    /* flags stay 0: unicast reply, client already holds an address */

    /* yiaddr intentionally left zero (INFORM must not assign an address) */

    /* siaddr: server IP */
    buf[DHCP_OFF_SIADDR]     = cfg.server_ip[0];
    buf[DHCP_OFF_SIADDR + 1] = cfg.server_ip[1];
    buf[DHCP_OFF_SIADDR + 2] = cfg.server_ip[2];
    buf[DHCP_OFF_SIADDR + 3] = cfg.server_ip[3];

    /* chaddr: echo client MAC */
    memcpy(buf + DHCP_OFF_CHADDR, req->chaddr, 6u);

    /* magic cookie */
    buf[DHCP_OFF_MAGIC]     = DHCP_MAGIC_0;
    buf[DHCP_OFF_MAGIC + 1] = DHCP_MAGIC_1;
    buf[DHCP_OFF_MAGIC + 2] = DHCP_MAGIC_2;
    buf[DHCP_OFF_MAGIC + 3] = DHCP_MAGIC_3;

    /* Options */
    opt = (uint16_t)DHCP_FIXED_LEN;

    /* 53: message type = ACK */
    buf[opt++] = 53u; buf[opt++] = 1u; buf[opt++] = DHCP_MSG_ACK;

    /* 54: server identifier */
    buf[opt++] = 54u; buf[opt++] = 4u;
    buf[opt++] = cfg.server_ip[0]; buf[opt++] = cfg.server_ip[1];
    buf[opt++] = cfg.server_ip[2]; buf[opt++] = cfg.server_ip[3];

    /* 1: subnet mask */
    buf[opt++] = 1u; buf[opt++] = 4u;
    buf[opt++] = cfg.mask[0]; buf[opt++] = cfg.mask[1];
    buf[opt++] = cfg.mask[2]; buf[opt++] = cfg.mask[3];

    if (!dhcp_wan_is_ipv6_only()) {
        /* 3: router (default gateway) */
        buf[opt++] = 3u; buf[opt++] = 4u;
        buf[opt++] = cfg.server_ip[0]; buf[opt++] = cfg.server_ip[1];
        buf[opt++] = cfg.server_ip[2]; buf[opt++] = cfg.server_ip[3];

        /* 6: DNS server */
        dhcp_fill_dns_options(&cfg, dns_ip, &dns_count);
        if (dns_count > 0u) {
            uint8_t dns_idx;

            buf[opt++] = 6u;
            buf[opt++] = (uint8_t)(dns_count * 4u);
            for (dns_idx = 0u; dns_idx < dns_count; dns_idx++) {
                buf[opt++] = dns_ip[dns_idx][0];
                buf[opt++] = dns_ip[dns_idx][1];
                buf[opt++] = dns_ip[dns_idx][2];
                buf[opt++] = dns_ip[dns_idx][3];
            }
        }
    }

    /* 255: end */
    buf[opt++] = 255u;

    p = pbuf_alloc(PBUF_TRANSPORT, opt, PBUF_RAM);
    if (p == NULL) {
        return;
    }
    pbuf_take(p, buf, opt);

    /* unicast to ciaddr; fall back to broadcast if the client gave no address */
    if (req->ciaddr[0] != 0u || req->ciaddr[1] != 0u ||
        req->ciaddr[2] != 0u || req->ciaddr[3] != 0u) {
        IP_ADDR4(&dst, req->ciaddr[0], req->ciaddr[1],
                 req->ciaddr[2], req->ciaddr[3]);
    } else {
        IP_ADDR4(&dst, 255u, 255u, 255u, 255u);
    }
    src_ip = netif_ip_addr4(s_netif);
    send_ret = udp_sendto_if_src(pcb, p, &dst, DHCP_CLIENT_PORT, s_netif, src_ip);
    io_printf("u560 dhcp: tx INFORM-ACK if=%c%c%d ret=%d ciaddr=%u.%u.%u.%u chaddr=%02x:%02x:%02x:%02x:%02x:%02x\r\n",
              s_netif->name[0], s_netif->name[1], s_netif->num,
              (int)send_ret,
              req->ciaddr[0], req->ciaddr[1], req->ciaddr[2], req->ciaddr[3],
              req->chaddr[0], req->chaddr[1], req->chaddr[2],
              req->chaddr[3], req->chaddr[4], req->chaddr[5]);
    pbuf_free(p);
}

/* ---- UDP receive callback (runs in tcpip thread) ---- */

static void dhcp_server_recv(void *arg,
                              struct udp_pcb *pcb,
                              struct pbuf *p,
                              const ip_addr_t *from_addr,
                              u16_t from_port)
{
    uint8_t    rawbuf[576];
    uint16_t   copied;
    uint8_t    msg_type = 0u;
    dhcp_req_t req;
    uint16_t   opt;
    uint8_t    opt_requested_ip[4];
    uint8_t    selected_ip[4];
    uint8_t    requested_ip[4];
    dhcp_runtime_cfg_t cfg;
    int        has_requested_ip = 0;

    (void)arg;
    (void)from_addr;
    (void)from_port;

    memset(&req, 0, sizeof(req));
    if (p->tot_len < (u16_t)(DHCP_FIXED_LEN + 4u)) {
        pbuf_free(p);
        return;
    }

    copied = pbuf_copy_partial(p, rawbuf, sizeof(rawbuf), 0u);
    pbuf_free(p);

    if (copied < (uint16_t)(DHCP_FIXED_LEN + 4u)) {
        return;
    }

    /* Validate BOOTP request with Ethernet hardware type */
    if (rawbuf[DHCP_OFF_OP]    != BOOTP_REQUEST ||
        rawbuf[DHCP_OFF_HTYPE] != 1u            ||
        rawbuf[DHCP_OFF_HLEN]  != 6u) {
        return;
    }

    /* Validate magic cookie */
    if (rawbuf[DHCP_OFF_MAGIC]     != DHCP_MAGIC_0 ||
        rawbuf[DHCP_OFF_MAGIC + 1] != DHCP_MAGIC_1 ||
        rawbuf[DHCP_OFF_MAGIC + 2] != DHCP_MAGIC_2 ||
        rawbuf[DHCP_OFF_MAGIC + 3] != DHCP_MAGIC_3) {
        return;
    }

    req.xid = ((uint32_t)rawbuf[DHCP_OFF_XID]     << 24u) |
              ((uint32_t)rawbuf[DHCP_OFF_XID + 1] << 16u) |
              ((uint32_t)rawbuf[DHCP_OFF_XID + 2] <<  8u) |
               (uint32_t)rawbuf[DHCP_OFF_XID + 3];
    memcpy(req.chaddr, rawbuf + DHCP_OFF_CHADDR, 6u);
    memcpy(req.ciaddr, rawbuf + DHCP_OFF_CIADDR, 4u);

    /* Scan options for message type (option 53) */
    opt = (uint16_t)DHCP_FIXED_LEN;
    while (opt < copied && rawbuf[opt] != 255u) {
        uint8_t opt_code, opt_len;

        if (rawbuf[opt] == 0u) {   /* pad byte */
            opt++;
            continue;
        }
        if ((uint16_t)(opt + 1u) >= copied) {
            break;
        }
        opt_code = rawbuf[opt];
        opt_len  = rawbuf[opt + 1u];
        if ((uint16_t)(opt + 2u + opt_len) > copied) {
            break;
        }
        if (opt_code == 53u && opt_len >= 1u) {
            msg_type = rawbuf[opt + 2u];
        } else if (opt_code == 50u && opt_len == 4u) {
            memcpy(opt_requested_ip, rawbuf + opt + 2u, sizeof(opt_requested_ip));
            memcpy(req.requested_ip, opt_requested_ip, sizeof(req.requested_ip));
            req.has_requested_ip = 1u;
        } else if (opt_code == 12u && opt_len > 0u) {
            uint8_t hlen = (opt_len < (uint8_t)(sizeof(req.hostname) - 1u))
                           ? opt_len : (uint8_t)(sizeof(req.hostname) - 1u);
            memcpy(req.hostname, rawbuf + opt + 2u, hlen);
            req.hostname[hlen] = '\0';
        }
        opt = (uint16_t)(opt + 2u + opt_len);
    }

    memcpy(&cfg, &s_runtime_cfg, sizeof(cfg));
    dhcp_pick_client_ip(&cfg, &req, selected_ip);

    if (msg_type == DHCP_MSG_DISCOVER) {
#if 1
        io_printf("u560 dhcp: rx DISCOVER if=%c%c%d from_port=%u chaddr=%02x:%02x:%02x:%02x:%02x:%02x\r\n",
               (s_netif != NULL) ? s_netif->name[0] : '?',
               (s_netif != NULL) ? s_netif->name[1] : '?',
               (s_netif != NULL) ? s_netif->num : 0,
               (unsigned)from_port,
               req.chaddr[0], req.chaddr[1], req.chaddr[2],
               req.chaddr[3], req.chaddr[4], req.chaddr[5]);
#endif
        dhcp_send_reply(pcb, &req, DHCP_MSG_OFFER);
    } else if (msg_type == DHCP_MSG_REQUEST) {
        dhcp_get_requested_ip(&req, requested_ip, &has_requested_ip);
        if (has_requested_ip) {
#if 1
            io_printf("u560 dhcp: rx REQUEST if=%c%c%d from_port=%u req=%u.%u.%u.%u expect=%u.%u.%u.%u chaddr=%02x:%02x:%02x:%02x:%02x:%02x\r\n",
                   (s_netif != NULL) ? s_netif->name[0] : '?',
                   (s_netif != NULL) ? s_netif->name[1] : '?',
                   (s_netif != NULL) ? s_netif->num : 0,
                   (unsigned)from_port,
                   requested_ip[0], requested_ip[1], requested_ip[2], requested_ip[3],
                   selected_ip[0], selected_ip[1], selected_ip[2], selected_ip[3],
                   req.chaddr[0], req.chaddr[1], req.chaddr[2],
                   req.chaddr[3], req.chaddr[4], req.chaddr[5]);
#endif
        }

        if (has_requested_ip && !dhcp_ipv4_equal(requested_ip, selected_ip)) {
            dhcp_send_reply(pcb, &req, DHCP_MSG_NAK);
        } else if (dhcp_wan_is_ipv6_only() && !has_requested_ip) {
            /* Force a full DHCPv4 cycle so clients drop stale IPv4 route/DNS. */
            dhcp_send_reply(pcb, &req, DHCP_MSG_NAK);
        } else {
            int si;
            int free_slot = -1;
            TickType_t now_tick = xTaskGetTickCount();
            uint32_t effective_lease = dhcp_effective_lease_seconds(&cfg);
            dhcp_send_reply(pcb, &req, DHCP_MSG_ACK);
            /* Record/update lease table (runs in tcpip_thread, no locking) */
            for (si = 0; si < DHCP_SERVER_MAX_CLIENTS; si++) {
                if (s_leases[si].valid &&
                    (memcmp(s_leases[si].mac, req.chaddr, 6u) == 0)) {
                    IP4_ADDR(&s_leases[si].ip,
                             selected_ip[0], selected_ip[1],
                             selected_ip[2], selected_ip[3]);
                    s_leases[si].granted_tick = now_tick;
                    s_leases[si].lease_sec    = effective_lease;
                    s_leases[si].missing      = 0u;
                    if (req.hostname[0] != '\0') {
                        dhcp_copy_text(s_leases[si].hostname,
                                       sizeof(s_leases[si].hostname),
                                       req.hostname);
                    }
                    dhcp_copy_text(s_leases[si].conn_type,
                                   sizeof(s_leases[si].conn_type),
                                   u560_netif_get_conn_type(req.chaddr));
                    free_slot = -2; /* sentinel: found existing */
                    break;
                }
                if ((s_leases[si].valid == 0u) && (free_slot < 0)) {
                    free_slot = si;
                }
            }
            if (free_slot >= 0) {
                /* New entry */
                s_leases[free_slot].valid        = 1u;
                memcpy(s_leases[free_slot].mac, req.chaddr, 6u);
                IP4_ADDR(&s_leases[free_slot].ip,
                         selected_ip[0], selected_ip[1],
                         selected_ip[2], selected_ip[3]);
                s_leases[free_slot].granted_tick   = now_tick;
                s_leases[free_slot].connected_tick = now_tick;
                s_leases[free_slot].lease_sec      = effective_lease;
                dhcp_copy_text(s_leases[free_slot].hostname,
                               sizeof(s_leases[free_slot].hostname),
                               req.hostname);
                dhcp_copy_text(s_leases[free_slot].conn_type,
                               sizeof(s_leases[free_slot].conn_type),
                               u560_netif_get_conn_type(req.chaddr));
            }
        }
    } else if (msg_type == DHCP_MSG_INFORM) {
        io_printf("u560 dhcp: rx INFORM if=%c%c%d ciaddr=%u.%u.%u.%u host=%s chaddr=%02x:%02x:%02x:%02x:%02x:%02x\r\n",
                  (s_netif != NULL) ? s_netif->name[0] : '?',
                  (s_netif != NULL) ? s_netif->name[1] : '?',
                  (s_netif != NULL) ? s_netif->num : 0,
                  req.ciaddr[0], req.ciaddr[1], req.ciaddr[2], req.ciaddr[3],
                  req.hostname,
                  req.chaddr[0], req.chaddr[1], req.chaddr[2],
                  req.chaddr[3], req.chaddr[4], req.chaddr[5]);
        dhcp_send_inform_ack(pcb, &req);
    } else if (msg_type == DHCP_MSG_DECLINE) {
        dhcp_get_requested_ip(&req, requested_ip, &has_requested_ip);
        if (has_requested_ip) {
            io_printf("u560 dhcp: rx DECLINE if=%c%c%d ip=%u.%u.%u.%u chaddr=%02x:%02x:%02x:%02x:%02x:%02x\r\n",
                   (s_netif != NULL) ? s_netif->name[0] : '?',
                   (s_netif != NULL) ? s_netif->name[1] : '?',
                   (s_netif != NULL) ? s_netif->num : 0,
                   requested_ip[0], requested_ip[1], requested_ip[2], requested_ip[3],
                   req.chaddr[0], req.chaddr[1], req.chaddr[2],
                   req.chaddr[3], req.chaddr[4], req.chaddr[5]);
            dhcp_clear_lease_by_mac(req.chaddr);
            dhcp_mark_conflict(requested_ip);
        } else {
            io_printf("u560 dhcp: rx DECLINE if=%c%c%d ip=none chaddr=%02x:%02x:%02x:%02x:%02x:%02x\r\n",
                   (s_netif != NULL) ? s_netif->name[0] : '?',
                   (s_netif != NULL) ? s_netif->name[1] : '?',
                   (s_netif != NULL) ? s_netif->num : 0,
                   req.chaddr[0], req.chaddr[1], req.chaddr[2],
                   req.chaddr[3], req.chaddr[4], req.chaddr[5]);
            dhcp_clear_lease_by_mac(req.chaddr);
        }
    } else if (msg_type == DHCP_MSG_RELEASE) {
        dhcp_get_requested_ip(&req, requested_ip, &has_requested_ip);
        if (has_requested_ip) {
            io_printf("u560 dhcp: rx RELEASE if=%c%c%d ip=%u.%u.%u.%u chaddr=%02x:%02x:%02x:%02x:%02x:%02x\r\n",
                   (s_netif != NULL) ? s_netif->name[0] : '?',
                   (s_netif != NULL) ? s_netif->name[1] : '?',
                   (s_netif != NULL) ? s_netif->num : 0,
                   requested_ip[0], requested_ip[1], requested_ip[2], requested_ip[3],
                   req.chaddr[0], req.chaddr[1], req.chaddr[2],
                   req.chaddr[3], req.chaddr[4], req.chaddr[5]);
        } else {
            io_printf("u560 dhcp: rx RELEASE if=%c%c%d chaddr=%02x:%02x:%02x:%02x:%02x:%02x\r\n",
                   (s_netif != NULL) ? s_netif->name[0] : '?',
                   (s_netif != NULL) ? s_netif->name[1] : '?',
                   (s_netif != NULL) ? s_netif->num : 0,
                   req.chaddr[0], req.chaddr[1], req.chaddr[2],
                   req.chaddr[3], req.chaddr[4], req.chaddr[5]);
        }
        dhcp_clear_lease_by_mac(req.chaddr);
    }
}

/* ---- Public API ---- */

int dhcp_server_start(struct netif *netif)
{
    dhcp_refresh_runtime_cfg();

    if (netif == NULL) {
        return -1;
    }

    if (s_running) {
        s_netif = netif;
        return 0;
    }

    LOCK_TCPIP_CORE();
    s_pcb = udp_new();
    if (s_pcb != NULL) {
        const ip_addr_t *bind_ip;

        s_netif = netif;
        udp_bind_netif(s_pcb, netif);
        ip_set_option(s_pcb, SOF_BROADCAST);
        ip_set_option(s_pcb, SOF_REUSEADDR);
        udp_recv(s_pcb, dhcp_server_recv, NULL);
        bind_ip = netif_ip_addr4(netif);
        if ((bind_ip == NULL) || ip4_addr_isany(ip_2_ip4(bind_ip)) ||
            (udp_bind(s_pcb, bind_ip, DHCP_SERVER_PORT) != ERR_OK)) {
            udp_remove(s_pcb);
            s_pcb = NULL;
            s_netif = NULL;
        } else {
            s_running = 1;
        }
    }
    UNLOCK_TCPIP_CORE();

    return s_running ? 0 : -1;
}

/* ---- DHCPFORCERENEW (RFC 3203) ---- */

/* Runs inside tcpip_thread: unicast DHCPFORCERENEW to every active lease
 * holder.  The client (Windows Vista+) responds with DHCPREQUEST, which the
 * server answers with ACK containing current DNS (already updated after WAN
 * connect). */
static void dhcp_forcerenew_all_cb(void *arg)
{
    uint8_t buf[256];
    uint16_t opt;
    int i;
    ip_addr_t dst;
    const ip_addr_t *src_ip;
    struct pbuf *p;

    (void)arg;

    if (!s_running || (s_pcb == NULL) || (s_netif == NULL))
    {
        return;
    }

    for (i = 0; i < DHCP_SERVER_MAX_CLIENTS; i++)
    {
        if (!s_leases[i].valid) { continue; }

        memset(buf, 0, sizeof(buf));
        buf[DHCP_OFF_OP]    = BOOTP_REPLY;
        buf[DHCP_OFF_HTYPE] = 1u;   /* Ethernet */
        buf[DHCP_OFF_HLEN]  = 6u;
        memcpy(buf + DHCP_OFF_CHADDR, s_leases[i].mac, 6u);
        buf[DHCP_OFF_MAGIC]     = DHCP_MAGIC_0;
        buf[DHCP_OFF_MAGIC + 1] = DHCP_MAGIC_1;
        buf[DHCP_OFF_MAGIC + 2] = DHCP_MAGIC_2;
        buf[DHCP_OFF_MAGIC + 3] = DHCP_MAGIC_3;

        opt = (uint16_t)DHCP_FIXED_LEN;
        buf[opt++] = 53u; buf[opt++] = 1u; buf[opt++] = 9u;   /* DHCPFORCERENEW */
        buf[opt++] = 54u; buf[opt++] = 4u;                    /* server identifier */
        buf[opt++] = s_runtime_cfg.server_ip[0];
        buf[opt++] = s_runtime_cfg.server_ip[1];
        buf[opt++] = s_runtime_cfg.server_ip[2];
        buf[opt++] = s_runtime_cfg.server_ip[3];
        buf[opt++] = 255u;  /* end */

        p = pbuf_alloc(PBUF_TRANSPORT, opt, PBUF_RAM);
        if (p == NULL) { continue; }
        pbuf_take(p, buf, opt);

        ip4_addr_copy(*ip_2_ip4(&dst), s_leases[i].ip);
        IP_SET_TYPE_VAL(dst, IPADDR_TYPE_V4);
        src_ip = netif_ip_addr4(s_netif);
        (void)udp_sendto_if_src(s_pcb, p, &dst, DHCP_CLIENT_PORT, s_netif, src_ip);
        pbuf_free(p);
    }
}

/* Send DHCPFORCERENEW to all active lease holders.
 * Safe to call from any context (non-tcpip tasks included). */
void dhcp_server_forcerenew_all(void)
{
    if (!s_running) { return; }
    (void)tcpip_callback(dhcp_forcerenew_all_cb, NULL);
}

void dhcp_server_reload_config(void)
{
    dhcp_refresh_runtime_cfg();
}

int dhcp_server_get_offer_dns(uint8_t dns_ip[2][4], uint8_t *dns_count)
{
    if ((dns_ip == NULL) || (dns_count == NULL)) {
        return -1;
    }

    memset(dns_ip, 0, sizeof(uint8_t) * 2u * 4u);
    if (dhcp_wan_is_ipv6_only()) {
        *dns_count = 0u;
        return 0;
    }
    dhcp_fill_dns_options(&s_runtime_cfg, dns_ip, dns_count);
    return 0;
}

void dhcp_server_stop(void)
{
    if (!s_running) {
        return;
    }

    LOCK_TCPIP_CORE();
    if (s_pcb != NULL) {
        udp_remove(s_pcb);
        s_pcb = NULL;
    }
    s_running = 0;
    s_netif = NULL;
    memset(s_leases, 0, sizeof(s_leases));
    memset(s_conflicts, 0, sizeof(s_conflicts));
    UNLOCK_TCPIP_CORE();
}

int dhcp_server_is_running(void)
{
    return s_running;
}

void dhcp_server_set_wan_mode(dhcp_server_wan_mode_t mode)
{
    if ((mode != DHCP_SERVER_WAN_NO_WAN) &&
        (mode != DHCP_SERVER_WAN_IPV4) &&
        (mode != DHCP_SERVER_WAN_IPV6_ONLY)) {
        mode = DHCP_SERVER_WAN_NO_WAN;
    }

    taskENTER_CRITICAL();
    s_wan_mode = mode;
    taskEXIT_CRITICAL();
}

void dhcp_server_set_offer_gateway(int enable)
{
    dhcp_server_set_wan_mode(enable ?
                             DHCP_SERVER_WAN_IPV4 :
                             DHCP_SERVER_WAN_IPV6_ONLY);
}

int dhcp_server_get_clients(dhcp_client_info_t *out, int max)
{
    int si;
    int count = 0;
    TickType_t now = xTaskGetTickCount();

    if ((out == NULL) || (max <= 0)) {
        return 0;
    }

    for (si = 0; si < DHCP_SERVER_MAX_CLIENTS && count < max; si++) {
        uint32_t elapsed_sec;

        if (dhcp_server_lease_active(&s_leases[si], now, &elapsed_sec) == 0) {
            continue;
        }

        out[count].ip          = s_leases[si].ip;
        memcpy(out[count].mac, s_leases[si].mac, 6u);
        out[count].elapsed_sec = elapsed_sec;
        dhcp_copy_text(out[count].hostname,
                       sizeof(out[count].hostname),
                       s_leases[si].hostname);
        dhcp_copy_text(out[count].conn_type,
                       sizeof(out[count].conn_type),
                       s_leases[si].conn_type);
        count++;
    }
    return count;
}

int dhcp_server_get_client_count(void)
{
    int si;
    int count = 0;
    TickType_t now = xTaskGetTickCount();

    for (si = 0; si < DHCP_SERVER_MAX_CLIENTS; si++) {
        if (dhcp_server_lease_active(&s_leases[si], now, NULL) != 0) {
            count++;
        }
    }
    return count;
}

int dhcp_server_get_wlan_client_count(void)
{
    int si;
    int count = 0;
    TickType_t now = xTaskGetTickCount();

    for (si = 0; si < DHCP_SERVER_MAX_CLIENTS; si++) {
        if (dhcp_server_lease_active(&s_leases[si], now, NULL) == 0) {
            continue;
        }
        if (strcmp(s_leases[si].conn_type, "WLAN") == 0) {
            count++;
        }
    }
    return count;
}

/* Fallback: if DHCP leases contain no WLAN entries (e.g. IPv6-only clients
 * that don't perform DHCPv4), return learned WLAN client count from bridge
 * FDB. This keeps UI accurate when devices associate but don't request IPv4. */
int dhcp_server_get_wlan_client_count_with_fdb_fallback(void)
{
    int dhcp_count = dhcp_server_get_wlan_client_count();
    if (dhcp_count > 0) {
        return dhcp_count;
    }
    /* Use bridge FDB learned clients as fallback */
    return u560_netif_get_wlan_fdb_client_count();
}
