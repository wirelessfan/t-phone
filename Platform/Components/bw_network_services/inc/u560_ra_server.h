/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_ra_server.h
Description : IPv6 router advertisement service.
History:
***************************************************************************/

#ifndef U560_RA_SERVER_H
#define U560_RA_SERVER_H

#include "lwip/netif.h"
#include "lwip/ip6_addr.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Attach the RA listener to the LAN netif early so incoming Router
 * Solicitations can be cached before the WAN prefix becomes available.
 */
void u560_ra_server_attach(struct netif *lan_netif);

/*
 * Start the RA server on lan_netif with the given /64 prefix.
 *   prefix  : upper 64-bit global prefix extracted from the WAN address.
 *   stateful: 0 = SLAAC (A=1, M=0, O=0)
 *             1 = stateful DHCPv6 (A=0, M=1, O=1)
 * Assigns prefix::1 to lan_netif and sends periodic unsolicited RAs.
 */
void u560_ra_server_start(struct netif *lan_netif,
                          const ip6_addr_t *prefix,
                          int stateful);

/* Switch RA flags to stateful mode at runtime (M=1, O=1, A=0). */
void u560_ra_server_set_stateful(int stateful);

/* Immediately send an unsolicited RA to ff02::1 (e.g. after mode change). */
void u560_ra_server_send_now(void);

/*
 * Send a retirement RA with prefix lifetimes set to 0 so SLAAC clients stop
 * using the current prefix.
 *   full_withdraw = 0 : prefix change — router_lifetime stays at
 *                       RA_ROUTER_LIFETIME_S so the default route is preserved
 *                       while the new prefix is being set up.
 *   full_withdraw = 1 : full IPv6 teardown — router_lifetime is also 0;
 *                       clients remove both the prefix and the default route.
 * Must be called BEFORE u560_ra_server_stop().
 */
void u560_ra_server_deprecate_prefix(int full_withdraw);

void u560_ra_server_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* U560_RA_SERVER_H */
