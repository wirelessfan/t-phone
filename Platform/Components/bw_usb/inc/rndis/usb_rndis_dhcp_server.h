/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_rndis_dhcp_server.h
Description : DHCP server for the USB RNDIS interface.
History:
***************************************************************************/

#ifndef USB_RNDIS_DHCP_SERVER_H
#define USB_RNDIS_DHCP_SERVER_H

#include "usb_cdc_handle.h"

#if (U560_USB_RNDIS_MODE == U560_USB_RNDIS_MODE_STANDALONE)

#include "lwip/netif.h"

int  usb_rndis_dhcp_start(struct netif *netif);
void usb_rndis_dhcp_stop(void);
int  usb_rndis_dhcp_is_running(void);
void usb_rndis_dhcp_forcerenew(void);

#endif /* U560_USB_RNDIS_MODE == STANDALONE */
#endif /* USB_RNDIS_DHCP_SERVER_H */
