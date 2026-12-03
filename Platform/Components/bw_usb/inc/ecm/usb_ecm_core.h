/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_ecm_core.h
Description : USB Ethernet Control Model class handling.
History:
***************************************************************************/

#ifndef USB_ECM_CORE_H
#define USB_ECM_CORE_H

#ifdef __cplusplus
extern "C" {
#endif

#include "usb_wrapper.h"

/*
 * CDC Ethernet Control Model (ECM) control plane.
 *
 * The ECM data plane reuses the shared USB Ethernet (RNDIS) netif and bulk
 * endpoints, so this module only owns the pieces that differ from RNDIS at the
 * protocol level:
 *   - the CDC NETWORK_CONNECTION notification sent on the interrupt IN endpoint
 *   - the CDC Ethernet Networking class requests (SET/GET_ETHERNET_PACKET_FILTER,
 *     SET_ETHERNET_MULTICAST_FILTERS, GET_ETHERNET_STATISTIC)
 */

void usb_ecm_core_init(void);

/* Send a CDC NETWORK_CONNECTION notification (connected = 0/1). */
void usb_ecm_notify_network_connection(void *pdev, uint8_t connected);

/* Handle an ECM class request. Returns 1 when handled, 0 otherwise. */
int usb_ecm_handle_class_req(struct Usb_DevData *InstancePtr, SetupPacket *SetupData);

#ifdef __cplusplus
}
#endif

#endif /* USB_ECM_CORE_H */
