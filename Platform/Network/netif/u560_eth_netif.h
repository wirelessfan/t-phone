/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_eth_netif.h
Description : U560 Ethernet interface for lwIP.
History:
***************************************************************************/

#ifndef U560_ETH_NETIF_H
#define U560_ETH_NETIF_H

#include <stdint.h>

#include "lwip/err.h"
#include "lwip/netif.h"

#ifdef __cplusplus
extern "C" {
#endif

extern struct netif g_eth_netif;

err_t eth_netif_start(void);
err_t eth_netif_add(const uint8_t mac[6]);

err_t eth_netif_set_lan_addr(const char *ip_text, const char *mask_text);
void eth_netif_force_rebind(void);
void u560_eth_print_rx_packet_info(void *packet);
void u560_eth_print_tx_packet_info(struct pbuf *p);
#ifdef __cplusplus
}
#endif

#endif /* U560_ETH_NETIF_H */
