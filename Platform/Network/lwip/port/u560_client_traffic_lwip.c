#include "u560_client_traffic.h"
#include "lwip/etharp.h"
#include "lwip/priv/nd6_priv.h"

/* Keep the lwIP port independent of virtio driver headers. */
extern void virtio_netif_note_rate_drop(uint8_t downlink) __attribute__((weak));

static int prvIsVi(const struct netif *netif)
{
    return (netif != NULL) && (netif->name[0] == 'v') && (netif->name[1] == 'i');
}

/* Only inspect cached neighbors; Ethernet output owns discovery and queueing. */
int u560_client_traffic_ip_begin(struct netif *input, struct netif *output,
                                 const void *source, const void *destination,
                                 uint32_t length, int ipv6, u560_client_traffic_ticket_t *ticket)
{
    struct netif *lan;
    const void *local;
    const uint8_t *mac = NULL;
    uint8_t direction = prvIsVi(output) ? U560_CLIENT_UP : U560_CLIENT_DOWN;
    if (ticket == NULL) return 0;
    ticket->generation = 0U;
    if (u560_client_traffic_active == 0U) return 1;
    lan = (direction == U560_CLIENT_UP) ? input : output;
    if (!prvIsVi(direction == U560_CLIENT_UP ? output : input) ||
        (lan == NULL) || (lan->name[0] != 'b') || (lan->name[1] != 'r')) return 1;
    if ((source == NULL) || (destination == NULL) || (length == 0U) || (length > 65535U)) return 0;
    local = (direction == U560_CLIENT_UP) ? source : destination;
    if (!ipv6)
    {
        const ip4_addr_t *cached;
        struct eth_addr *arp;
        if (etharp_find_addr(lan, local, &arp, &cached) >= 0) mac = arp->addr;
    }
#if LWIP_IPV6
    else
    {
        unsigned int i;
        for (i = 0U; i < LWIP_ND6_NUM_NEIGHBORS; i++)
        {
            if ((neighbor_cache[i].netif == lan) && (neighbor_cache[i].state >= ND6_REACHABLE) &&
                ip6_addr_cmp(&neighbor_cache[i].next_hop_address, (const ip6_addr_t *)local))
            {
                mac = neighbor_cache[i].lladdr;
                break;
            }
        }
    }
#endif
    if ((mac != NULL) && !u560_client_traffic_begin(mac, direction, length + 14U, ticket))
    {
        if (virtio_netif_note_rate_drop != NULL)
            virtio_netif_note_rate_drop(direction == U560_CLIENT_DOWN);
        return 0;
    }
    return 1;
}
