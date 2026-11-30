/**
 * @file u560_lwip_hooks.h
 * @brief lwIP hook prototypes for the u560 MiFi platform.
 *
 * This header is pulled into every lwIP translation unit that supports hooks
 * via the LWIP_HOOK_FILENAME mechanism (see lwipopts.h).  lwIP guarantees
 * that all standard lwIP headers have already been included before this file
 * is processed, so struct netif and ip6_addr_t are always available here.
 */

#ifndef U560_LWIP_HOOKS_H
#define U560_LWIP_HOOKS_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * u560_ip6_route_hook - custom IPv6 routing for the shared WAN+LAN /64 topology.
 *
 * Both WAN (vi2) and LAN (br1) use the same operator-assigned /64 prefix.
 * lwIP's default ip6_route() returns whichever netif comes first in
 * NETIF_FOREACH that has a matching static /64 address.  When that turns out
 * to be vi2, any packet ip6_forward() tries to send back out via vi2 (same
 * as the incoming interface) is silently dropped by the "do not bounce back
 * on incoming interface" guard.  Internet-to-LAN-client replies are therefore
 * never delivered.
 *
 * This hook forces:
 *   - Any destination in the shared /64  →  br1  (LAN, so WAN→LAN works)
 *   - Exact match for vi2's own global address  →  vi2  (local delivery)
 *   - Everything else  →  NULL  (fall through to lwIP default routing)
 *
 * Registered via LWIP_HOOK_IP6_ROUTE in lwipopts.h.
 * Called from ip6_route() for global-unicast destinations only; link-local
 * and multicast are handled before the hook is reached.
 *
 * @param src   Source address used for routing (may be IP6_ADDR_ANY6 when
 *              called from ip6_forward).
 * @param dest  Destination address to route.
 * @return      Pointer to the preferred netif, or NULL to use default routing.
 */
struct netif *u560_ip6_route_hook(const ip6_addr_t *src, const ip6_addr_t *dest);

/**
 * u560_nd6_na_is_router - whether NAs sent on this netif should set the R-bit.
 *
 * Windows may declassify a neighbor from the Default Router List if the
 * router later answers Neighbor Solicitation with an NA carrying R=0.
 * The MiFi LAN bridge (br1) acts as an IPv6 router once RA service is up,
 * so its NAs must carry ND6_FLAG_ROUTER.
 *
 * @param netif  Interface about to send an NA.
 * @return       Non-zero if the outgoing NA should set ND6_FLAG_ROUTER.
 */
int u560_nd6_na_is_router(const struct netif *netif);

#ifdef __cplusplus
}
#endif

#endif /* U560_LWIP_HOOKS_H */
