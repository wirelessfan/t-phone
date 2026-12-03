/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_netif.h
Description : U560 network interface and bridge management.
History:
***************************************************************************/

#ifndef U560_NETIF_H
#define U560_NETIF_H

#include <stdint.h>
#include <stddef.h>

#include "lwip/err.h"
#include "lwip/netif.h"

#ifdef __cplusplus
extern "C" {
#endif

extern struct netif g_br_lan_netif;
extern struct netif g_wifi_netif;

err_t u560_netif_start(void);
err_t u560_netif_init(void);
err_t u560_netif_reconfig_lan_addr(const char *ip_text, const char *mask_text);
int u560_netif_has_active_client_port(void);

/**
 * Determine the connection type of a LAN client by looking up its MAC in
 * the bridge forwarding database and matching the learned port to a known
 * physical interface. Must be called from tcpip_thread (no locking needed).
 *
 * @param mac  6-byte client MAC address.
 * @return  "ETH", "USB", "WLAN", or "ETH" as default fallback.
 */
const char *u560_netif_get_conn_type(const uint8_t mac[6]);

/* Return non-zero when a DHCP client is still learned on an active bridge
 * port. conn_type is updated to "ETH", "USB", or "WLAN" when provided. */
int u560_netif_get_learned_client_info(const uint8_t mac[6],
                                       char *conn_type,
                                       size_t conn_type_len);

/* Return number of learned WLAN clients according to bridge FDB.  Safe to
 * call from tcpip thread. This counts learned FDB entries whose learned
 * port maps to a WiFi interface. */
int u560_netif_get_wlan_fdb_client_count(void);
#ifdef __cplusplus
}
#endif

#endif /* U560_NETIF_H */
