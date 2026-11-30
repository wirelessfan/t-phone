#ifndef U560_5GNET_H
#define U560_5GNET_H

#include <stdint.h>

#include "virtio_net.h"

#include "lwip/ip_addr.h"
#include "lwip/netif.h"

typedef struct
{
    int cid;
    uint32_t generation;
    uint8_t ipv4_ready;
    uint8_t ipv6_ready;
    char ifname[NETIF_NAMESIZE];
    ip_addr_t ipv4;
    ip_addr_t ipv6;
} u560_5gnet_pdp_t;

struct netif;

typedef struct
{
    uint32_t ready;
    uint32_t start_pending;
    uint32_t bkready_seen;
    uint32_t bkready_hooked;
    uint32_t irq_hooked;
    uint32_t irq_count;
    uint32_t vring_irq_count;
    uint32_t config_irq_count;
    uint32_t cpassert_seen;
    uint32_t cpassert_magic;
    uint32_t cpassert_time;
    uint32_t last_pending_mask;
    char cpassert_reason[41];
} u560_5gnet_diag_t;

#ifdef __cplusplus
extern "C" {
#endif

int u560_5gnet_start(void);
int u560_5gnet_is_ready(void);
/* Copies only an activated PDP; generation changes on every IP config apply,
 * including repeated configurations. Static boot addresses are not a PDP. */
int u560_5gnet_get_pdp(u560_5gnet_pdp_t *pdp);
struct netif *u560_5gnet_get_netif(void);
virtio_net_device *u560_5gnet_get_device(void);
void u560_5gnet_get_diag(u560_5gnet_diag_t *diag);
/* Switch the WAN interface from SLAAC (default) to stateful DHCPv6 (IA_NA).
 * Must be called after the netif is up and an IPv6 address has been applied. */
void u560_5gnet_enable_dhcp6_stateful(void);

/* Set the DHCPv6 LAN mode (0 = stateless SLAAC, 1 = stateful) before WAN connects.
 * Call from mifi_webserver_init() after loading persistent config. */
void u560_5gnet_set_dhcpv6_lan_mode(uint8_t mode);

#ifdef __cplusplus
}
#endif

#endif /* U560_5GNET_H */
