/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_builtin_functions.c
Description : Built-in USB device function registration.
History:
***************************************************************************/

/* Adapt existing CDC/RNDIS protocol handlers to the common function lifecycle.
 * Endpoint addresses and packet sizes are supplied by registered descriptors. */
#include "usb_builtin_functions.h"
#include "usb_cdc_handle.h"
#include "usb_ch9.h"
#include "u560_cplog_trace_relay.h"

extern volatile uint32_t ulPortInterruptNesting;
#include "usb_diag.h"
#include "usb_rndis_core.h"

int usb_serial_setup(struct Usb_DevData *dev, SetupPacket *s)
{
    if ((s->bRequestType&0x60)!=0x20) return 0;
    switch (s->bRequest) {
    case XUSB_CDC_REQ_GET_LINE_CODING:
    case XUSB_CDC_REQ_SET_LINE_CODING:
    case XUSB_CDC_REQ_SET_CARRIER:
    case XUSB_CDC_REQ_SEND_BREAK:
        ClassReq(dev,s); return 1;
    default: Ep0StallRestart(dev->PrivateData); return 1;
    }
}
int usb_network_setup(struct Usb_DevData *dev, SetupPacket *s)
{
    if ((s->bRequestType&0x60)!=0x20) return 0;
    if ((!u560_usb_net_is_ecm() && (s->bRequest==XUSB_SEND_ENCAPSULATED_COMMAND || s->bRequest==XUSB_GET_ENCAPSULATED_RESPONSE)) ||
        (u560_usb_net_is_ecm() && s->bRequest==XUSB_CDC_REQ_ETH_PACKET_FILTER)) {
        ClassReq(dev,s); return 1;
    }
    Ep0StallRestart(dev->PrivateData); return 1;
}
int usb_diag_setup(struct Usb_DevData *dev, SetupPacket *s)
{
    if ((s->bRequestType == 0x21U) &&
        (s->bRequest == XUSB_CDC_REQ_SET_CARRIER) && (s->wLength == 0U))
    {
        usb_diag_set_port_open(s->wValue & 1U); /* CDC DTR */
    }
    return usb_serial_setup(dev, s);
}

int usb_diag_configure(u8 value)
{
    if (value == 0U)
    {
        usb_diag_port_reset(1);
        return 0;
    }
    return EpBufferRecv(UsbInstance.PrivateData, USB_VCP_DIAG_BULK_OUT_EP,
                        ComDiagHandleInfo.rxData, 512U);
}
int usb_trace_configure(u8 value)
{
    if (value == 0u)
    {
        u560_cplog_trace_relay_on_usb_disconnect(ulPortInterruptNesting != 0u);
        return 0;
    }
    return EpBufferRecv(UsbInstance.PrivateData, USB_VCP_TRC_BULK_OUT_EP,
                        UsbHandleInfo.xUsbCmd, sizeof(UsbHandleInfo.xUsbCmd));
}
void usb_network_reset(int from_isr)
{
    usb_rndis_handle_disconnect(from_isr);
}
int usb_network_configure(u8 value)
{
    if (!value) { usb_network_reset(1); return 0; }
    uint8_t *buffer=usb_rndis_get_rx_dma_buffer();
    if (!buffer) return -1;
    int ret=EpBufferRecv(UsbInstance.PrivateData,USB_RNDIS_BULK_OUT_EP,buffer,RNDIS_DATA_OUT_SZ);
    if (ret) { usb_rndis_cancel_rx_dma_buffer_from_isr(buffer); return ret; }
    usb_rndis_set_usb_ready(1);
    return 0;
}
