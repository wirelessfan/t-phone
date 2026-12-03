/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_dhcp6_server.h
Description : DHCPv6 server for lwIP network interfaces.
History:
***************************************************************************/

#ifndef U560_DHCP6_SERVER_H
#define U560_DHCP6_SERVER_H

#include "lwip/netif.h"
#include "lwip/ip6_addr.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Start a minimal stateful DHCPv6 server on lan_netif.
 *   prefix  : /64 global prefix (upper-64 bits).
 *   pool_start / pool_end: last 16-bit suffix range for assigned addresses.
 *                          e.g. pool_start=100, pool_end=200 gives
 *                          prefix::64 .. prefix::c8
 */
int u560_dhcp6_server_start(struct netif *lan_netif,
                            const ip6_addr_t *prefix,
                            u16_t pool_start,
                            u16_t pool_end);

void u560_dhcp6_server_stop(void);

/* Change stateful/stateless mode without restart.
 * Safe to call from any context (no lock acquired). */
void u560_dhcp6_server_set_stateful(int stateful);

#ifdef __cplusplus
}
#endif

#endif /* U560_DHCP6_SERVER_H */
