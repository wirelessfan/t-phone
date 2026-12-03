/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dhcp_server.h
Description : DHCPv4 server for lwIP network interfaces.
History:
***************************************************************************/

#ifndef DHCP_SERVER_H
#define DHCP_SERVER_H

#include "lwip/netif.h"

/**
 * @brief Start the minimal DHCPv4 server on the given netif.
 *
 * Binds UDP port 67 and offers the configured LAN DHCP pool:
 *   default server  192.168.100.1/24
 *   default pool    192.168.100.100-192.168.100.200
 *
 * Safe to call from any FreeRTOS task (uses LOCK_TCPIP_CORE internally).
 * A no-op if the server is already running.
 *
 * @param netif  Network interface the server runs on (for reference only).
 * @return  0 on success, -1 if the UDP PCB cannot be allocated/bound.
 */
int  dhcp_server_start(struct netif *netif);
void dhcp_server_reload_config(void);

/**
 * @brief Stop the DHCP server and release the UDP PCB.
 *
 * Safe to call from any FreeRTOS task. A no-op if not running.
 */
void dhcp_server_stop(void);

/**
 * @brief Query whether the DHCP server is currently running.
 * @return Non-zero if running, 0 if stopped.
 */
int  dhcp_server_is_running(void);

/* ---- Connected client enumeration ---- */

#define DHCP_SERVER_MAX_CLIENTS  17

/**
 * Per-client info returned by dhcp_server_get_clients().
 * All fields are valid for the lifetime of the call (tcpip_thread only).
 */
typedef struct {
    uint8_t    mac[6];
    ip4_addr_t ip;
    uint32_t   elapsed_sec;   /* seconds since the client first connected */
    char       hostname[32];  /* option-12 hostname, NUL-terminated (may be empty) */
    char       conn_type[8];  /* "ETH", "USB", or "WLAN" */
} dhcp_client_info_t;

/**
 * @brief Get a snapshot of currently active DHCP leases.
 *
 * Must be called from tcpip_thread (no additional locking needed).
 * Expired entries are silently dropped.
 *
 * @param out  Output array.
 * @param max  Maximum entries to fill (recommend DHCP_SERVER_MAX_CLIENTS).
 * @return     Number of active leases written to @p out.
 */
int dhcp_server_get_clients(dhcp_client_info_t *out, int max);

/**
 * Return the number of currently active DHCP leases (all types).
 * Runs in tcpip_thread; no locking required.
 */
int dhcp_server_get_client_count(void);

/**
 * Return the number of currently active DHCP leases with conn_type == "WLAN".
 * Runs in tcpip_thread; no locking required.
 */
int dhcp_server_get_wlan_client_count(void);

/* Return WLAN client count, falling back to bridge FDB learned clients when
 * DHCP lease table is empty (useful for IPv6-only clients that don't use DHCPv4). */
int dhcp_server_get_wlan_client_count_with_fdb_fallback(void);

/**
 * @brief Send DHCPFORCERENEW (RFC 3203 type 9) unicast to all active lease
 * holders, causing them to immediately re-REQUEST and receive an ACK with
 * up-to-date DNS options.  Useful after WAN connects and upstream DNS
 * servers become known.
 *
 * Safe to call from any context (uses tcpip_callback internally).
 */
void dhcp_server_forcerenew_all(void);
int dhcp_server_get_offer_dns(uint8_t dns_ip[2][4], uint8_t *dns_count);

typedef enum {
    DHCP_SERVER_WAN_NO_WAN = 0,
    DHCP_SERVER_WAN_IPV4,
    DHCP_SERVER_WAN_IPV6_ONLY
} dhcp_server_wan_mode_t;

/**
 * @brief Select DHCPv4 options according to the current WAN mode.
 *
 * NO_WAN advertises local LAN gateway/DNS with a long local lease.
 * IPV4 advertises local LAN gateway and upstream IPv4 DNS when available.
 * IPV6_ONLY suppresses IPv4 router/DNS options because DHCPv4 cannot carry
 * IPv6 gateway/DNS information.
 *
 * Safe to call from any FreeRTOS task.
 * Default: DHCP_SERVER_WAN_NO_WAN.
 *
 * @param mode  Current WAN mode.
 */
void dhcp_server_set_wan_mode(dhcp_server_wan_mode_t mode);

/**
 * @brief Compatibility wrapper for legacy IPv4 gateway advertisement control.
 *
 * Prefer dhcp_server_set_wan_mode() for new code.
 */
void dhcp_server_set_offer_gateway(int enable);

#endif /* DHCP_SERVER_H */
