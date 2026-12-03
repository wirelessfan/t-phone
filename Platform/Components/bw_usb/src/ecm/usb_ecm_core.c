/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_ecm_core.c
Description : USB Ethernet Control Model class handling.
History:
***************************************************************************/

#include <string.h>

#include "usb_ecm_core.h"
#include "usb_ch9.h"
#include "usb_cdc_handle.h"
#include "usb_rndis_core.h"
#include "basic_io.h"
#include "bsp_cache.h"

/*
 * CDC Ethernet Control Model (ECM) control plane.
 *
 * The descriptors advertise wNumberMCFilters == 0, so the host should never
 * send a non-empty multicast filter list; the buffer below is still sized to
 * absorb a realistic list from hosts that ignore that field.
 */
#define USB_ECM_MCAST_BUF_SIZE 256U

static uint8_t g_ecm_packet_filter[2];            /* current SET_ETHERNET_PACKET_FILTER wValue */
static uint8_t g_ecm_mcast_buf[USB_ECM_MCAST_BUF_SIZE];
static uint8_t g_ecm_stat_buf[4];                 /* GET_ETHERNET_STATISTIC response (all zero) */
static uint8_t g_ecm_notify[8];                   /* interrupt IN notification (must outlive the DMA) */

void usb_ecm_core_init(void)
{
    g_ecm_packet_filter[0] = 0U;
    g_ecm_packet_filter[1] = 0U;
}

void usb_ecm_notify_network_connection(void *pdev, uint8_t connected)
{
    /*
     * CDC Notification (8 bytes), bmRequestType = 0xA1
     * (device->host, class, interface):
     *   bNotification = NETWORK_CONNECTION (0x00)
     *   wValue        = 0x0000 disconnected / 0x0001 connected
     *   wIndex        = control interface number (0)
     *   wLength       = 0x0000
     */
    g_ecm_notify[0] = 0xA1U;
    g_ecm_notify[1] = USB_CDC_NOTIFICATION_NETWORK_CONNECTION;
    g_ecm_notify[2] = (connected != 0U) ? 1U : 0U;
    g_ecm_notify[3] = 0U;
    g_ecm_notify[4] = 0U;                          /* wIndex low  (interface 0) */
    g_ecm_notify[5] = 0U;                          /* wIndex high */
    g_ecm_notify[6] = 0U;                          /* wLength low */
    g_ecm_notify[7] = 0U;                          /* wLength high */

    /*
     * g_ecm_notify is a cached static but the IRQ endpoint send is DMA-driven
     * (usbd_ep_start_write_sg). Flush the CPU's write to physical memory first,
     * otherwise the host reads stale zeros, misreads it as NETWORK_CONNECTION
     * with wValue=0 (disconnected) and drops carrier ("cable unplugged").
     */
    bsp_dcache_clean_range((uintptr_t)g_ecm_notify, sizeof(g_ecm_notify));
    (void)EpBufferSend(pdev, USB_RNDIS_IRQ_EP, g_ecm_notify, sizeof(g_ecm_notify));
}

int usb_ecm_handle_class_req(struct Usb_DevData *InstancePtr, SetupPacket *SetupData)
{
    if ((InstancePtr == NULL) || (SetupData == NULL)) {
        return 0;
    }

    switch (SetupData->bRequest) {
    case XUSB_CDC_REQ_ETH_PACKET_FILTER:
        /*
         * Same bRequest for SET (host->device) and GET (device->host);
         * bit 7 of bRequestType selects the direction.
         */
        if ((SetupData->bRequestType & USB_ENDPOINT_DIR_MASK) != 0U) {
            /* GET_ETHERNET_PACKET_FILTER: return the 16-bit filter bitmask. */
#ifdef CONFIG_PLATFORM_CHIP
            Ep0SendStateInit(g_ecm_packet_filter, sizeof(g_ecm_packet_filter));
#endif
            (void)EpBufferSend(InstancePtr->PrivateData, 0,
                               g_ecm_packet_filter, sizeof(g_ecm_packet_filter));
        } else {
            /* SET_ETHERNET_PACKET_FILTER: latch and reflect host connectivity. */
            g_ecm_packet_filter[0] = (uint8_t)(SetupData->wValue & 0xFFU);
            g_ecm_packet_filter[1] = (uint8_t)((SetupData->wValue >> 8) & 0xFFU);
            io_printf("usb ecm: SET_ETH_PKT_FILTER 0x%x\r\n", SetupData->wValue);
            usb_rndis_set_host_connected((SetupData->wValue != 0U) ? 1 : 0);
#ifdef CONFIG_PLATFORM_CHIP
            Ep0SendStateInit(NULL, 0U);
#endif
            (void)EpBufferSend(InstancePtr->PrivateData, 0, NULL, 0U);
        }
        return 1;

    case XUSB_CDC_REQ_SET_ETH_MULTICAST_FILTERS:
        /* Data stage carries the multicast address list; receive and discard. */
        if (SetupData->wLength == 0U) {
#ifdef CONFIG_PLATFORM_CHIP
            Ep0SendStateInit(NULL, 0U);
#endif
            (void)EpBufferSend(InstancePtr->PrivateData, 0, NULL, 0U);
        } else {
            memset(g_ecm_mcast_buf, 0, sizeof(g_ecm_mcast_buf));
#ifdef CONFIG_PLATFORM_CHIP
            Ep0RecvStateInit(g_ecm_mcast_buf, (uint32_t)SetupData->wLength);
#endif
            (void)EpBufferRecv(InstancePtr->PrivateData, 0,
                               g_ecm_mcast_buf, (uint32_t)SetupData->wLength);
        }
        return 1;

    case XUSB_CDC_REQ_GET_ETH_STATISTIC:
        /* bmEthernetStatistics == 0: report no statistics. */
        g_ecm_stat_buf[0] = 0U;
        g_ecm_stat_buf[1] = 0U;
        g_ecm_stat_buf[2] = 0U;
        g_ecm_stat_buf[3] = 0U;
#ifdef CONFIG_PLATFORM_CHIP
        Ep0SendStateInit(g_ecm_stat_buf, sizeof(g_ecm_stat_buf));
#endif
        (void)EpBufferSend(InstancePtr->PrivateData, 0,
                           g_ecm_stat_buf, sizeof(g_ecm_stat_buf));
        return 1;

    default:
        return 0;
    }
}
