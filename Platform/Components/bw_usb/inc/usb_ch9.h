/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_ch9.h
Description : USB Chapter 9 device request handling.
History:
***************************************************************************/

#ifndef _USB_CH9_H
#define _USB_CH9_H

#ifdef __cplusplus
extern "C" {
#endif

#include "usb_wrapper.h"
#include "basic_types.h"

/* #define CH9_DEBUG */
/* #define USB_EP0_TRACE */
#ifdef CH9_DEBUG
#include "basic_io.h"
#endif

#ifdef __ICCARM__
#define attribute(attr) attr
#else
#define attribute(attr) __attribute__((__packed__)) attr
#endif

#ifdef __ICCARM__
#pragma pack(push, 1)
#endif

typedef struct {
    u8 bLength;
    u8 bDescriptorType;
    u16 bcdUSB;
    u8 bDeviceClass;
    u8 bDeviceSubClass;
    u8 bDeviceProtocol;
    u8 bMaxPacketSize0;
    u16 idVendor;
    u16 idProduct;
    u16 bcdDevice;
    u8 iManufacturer;
    u8 iProduct;
    u8 iSerialNumber;
    u8 bNumConfigurations;
} attribute(USB_STD_DEV_DESC);

typedef struct {
    u8 bLength;
    u8 bType;
    u16 wTotalLength;
    u8 bNumberInterfaces;
    u8 bConfigValue;
    u8 bIConfigString;
    u8 bAttributes;
    u8 bMaxPower;
} attribute(USB_STD_CFG_DESC);

typedef struct {
    u8 bLength;
    u8 bDescriptorType;
    u8 bEndpointAddress;
    u8 bmAttributes;
    u8 bMaxPacketSizeL;
    u8 bMaxPacketSizeH;
    u8 bInterval;
} attribute(USB_STD_EP_DESC);

typedef struct {
    u8 bLength;
    u8 bDescriptorType;
    u8 bInterfaceNumber;
    u8 bAlternateSetting;
    u8 bNumEndPoints;
    u8 bInterfaceClass;
    u8 bInterfaceSubClass;
    u8 bInterfaceProtocol;
    u8 iInterface;
} attribute(USB_STD_IF_DESC);

typedef struct {
    u8 bLength;
    u8 bDescriptorType;
    u8 bFirstInterface;
    u8 bInterfaceCount;
    u8 bFunctionClass;
    u8 bFunctionSubClass;
    u8 bFunctionProtocol;
    u8 iFunction;
} attribute(USB_IF_ASSOC_DESC);

typedef struct {
    u8 bFunctionLength;
    u8 bDescriptorType;
    u8 bDescriptorSubtype;
    u16 bcdCDC;
} attribute(USB_CDC_HEADER_DESC);

typedef struct {
    u8 bFunctionLength;
    u8 bDescriptorType;
    u8 bDescriptorSubtype;
    u8 bmCapabilities;
    u8 bDataInterface;
} attribute(USB_CDC_CALL_MANAGEMENT_DESC);

typedef struct {
    u8 bFunctionLength;
    u8 bDescriptorType;
    u8 bDescriptorSubtype;
    u8 bmCapabilities;
} attribute(USB_CDC_ACM_DESC);

typedef struct {
    u8 bFunctionLength;
    u8 bDescriptorType;
    u8 bDescriptorSubtype;
    u8 bControlInterface;
    u8 bSubordinateInterface0;
} attribute(USB_CDC_UNION_DESC);

typedef struct {
    u8 bFunctionLength;
    u8 bDescriptorType;
    u8 bDescriptorSubtype;
    u8 bMacAddr;
    u32 bmEthernetStatistics;
    u16 wMaxSegmentSize;
    u16 wNumberMCFilters;
    u8 bNumberPowerFilters;
} attribute(USB_CDC_ETH_FUNC_DESC);

typedef struct {
    u8 bLength;
    u8 bDescriptorType;
    u8 bMaxBurst;
    u8 bmAttributes;
    u16 wBytesPerInterval;
} attribute(USB_STD_EP_SS_COMP_DESC);

typedef struct {
    u8 bLength;
    u8 bDescriptorType;
    u16 wLANGID[1];
} attribute(USB_STD_STRING_DESC);

typedef struct {
    u8 bLength;
    u8 bDescriptorType;
    u16 wTotalLength;
    u8 bNumDeviceCaps;
} attribute(USB_STD_BOS_DESC);

typedef struct {
    u8 bLength;
    u8 bDescriptorType;
    u8 bDevCapabiltyType;
    u32 bmAttributes;
} attribute(USB_STD_DEVICE_CAP_7BYTE);

typedef struct {
    u8 bLength;
    u8 bDescriptorType;
    u8 bDevCapabiltyType;
    u8 bmAttributes;
    u16 wSpeedsSupported;
    u8 bFunctionalitySupport;
    u8 bU1DevExitLat;
    u16 wU2DevExitLat;
} attribute(USB_STD_DEVICE_CAP_10BYTE);

typedef struct {
    USB_STD_BOS_DESC bos_desc;
    USB_STD_DEVICE_CAP_7BYTE dev_cap7;
    USB_STD_DEVICE_CAP_10BYTE dev_cap10;
} attribute(USB_BOS_DESC);

typedef struct {
    u32 (*Usb_Ch9SetupDevDescReply)(struct Usb_DevData *, u8 *, u32);
    u32 (*Usb_Ch9SetupCfgDescReply)(struct Usb_DevData *, u8 *, u32);
    u32 (*Usb_Ch9SetupBosDescReply)(u8 *, u32);
    u32 (*Usb_Ch9SetupStrDescReply)(struct Usb_DevData *, u8 *, u32, u8);
    s32 (*Usb_SetConfiguration)(struct Usb_DevData *, SetupPacket *);
    s32 (*Usb_SetConfigurationApp)(struct Usb_DevData *, SetupPacket *);
    void (*Usb_SetInterfaceHandler)(struct Usb_DevData *, SetupPacket *);
    void (*Usb_ClassReq)(struct Usb_DevData *, SetupPacket *);
    u32 (*Usb_GetDescReply)(struct Usb_DevData *, SetupPacket *, u8 *);
} attribute(CH9FUNC_CONTAINER);

typedef struct {
    CH9FUNC_CONTAINER ch9_func;
    void *data_ptr;
} attribute(USBCH9_DATA);

#ifdef __ICCARM__
#pragma pack(pop)
#endif

#define USB_REQ_TYPE_MASK 0x60
#define USB_CMD_STDREQ 0x00
#define USB_CMD_CLASSREQ 0x20
#define USB_CMD_VENDREQ 0x40

#define USB_ENDPOINT_NUMBER_MASK 0x0f
#define USB_ENDPOINT_DIR_MASK 0x80
#define USB_ENDPOINT_XFERTYPE_MASK 0x03

#define USB_REQ_GET_STATUS 0x00
#define USB_REQ_CLEAR_FEATURE 0x01
#define USB_REQ_SET_FEATURE 0x03
#define USB_REQ_SET_ADDRESS 0x05
#define USB_REQ_GET_DESCRIPTOR 0x06
#define USB_REQ_SET_DESCRIPTOR 0x07
#define USB_REQ_GET_CONFIGURATION 0x08
#define USB_REQ_SET_CONFIGURATION 0x09
#define USB_REQ_GET_INTERFACE 0x0a
#define USB_REQ_SET_INTERFACE 0x0b
#define USB_REQ_SYNC_FRAME 0x0c
#define USB_REQ_SET_SEL 0x30
#define USB_REQ_SET_ISOCH_DELAY 0x31

#define USB_ENDPOINT_HALT 0x00
#define USB_DEVICE_REMOTE_WAKEUP 0x01
#define USB_TEST_MODE 0x02
#define USB_U1_ENABLE 0x30
#define USB_U2_ENABLE 0x31
#define USB_INTRF_FUNC_SUSPEND 0x00

#define USB_TYPE_DEVICE_DESC 0x01
#define USB_TYPE_CONFIG_DESC 0x02
#define USB_TYPE_STRING_DESC 0x03
#define USB_TYPE_INTERFACE_DESC 0x04
#define USB_TYPE_ENDPOINT_CFG_DESC 0x05
#define USB_TYPE_DEVICE_QUALIFIER 0x06
#define USB_TYPE_INTERFACE_ASSOCIATION 0x0b
#define USB_TYPE_BOS_DESC 0x0F
#define USB_TYPE_HID_DESC 0x21
#define USB_TYPE_REPORT_DESC 0x22
#define USB_TYPE_DFUFUNC_DESC 0x21

#define USB_STATUS_MASK 0x3
#define USB_STATUS_DEVICE 0x0
#define USB_STATUS_INTERFACE 0x1
#define USB_STATUS_ENDPOINT 0x2

#define USB_EP_CONTROL 0
#define USB_EP_ISOCHRONOUS 1
#define USB_EP_BULK 2
#define USB_EP_INTERRUPT 3

#define USB_CLASS_AUDIO 0x01
#define USB_CLASS_CDC 0x02
#define USB_CLASS_HID 0x03
#define USB_CLASS_STORAGE 0x08
#define USB_CLASS_MISC 0xEF
#define USB_CLASS_DFU 0xFE
#define USB_CLASS_VENDOR 0xFF

#define USB_MSC_SUBCLASS 0x02
#define USB_CDC_CLASS 0x02
#define USB_CDC_DATA_CLASS 0x0a
#define USB_CDC_SUBCLASS_ACM 0x02
#define USB_CDC_PROTOCOL_NONE 0x00
#define USB_CDC_CS_INTERFACE 0x24
#define USB_CDC_CS_ENDPOINT 0x25
#define USB_CDC_SUBTYPE_HEADER 0x00
#define USB_CDC_SUBTYPE_CALL_MANAGEMENT 0x01
#define USB_CDC_SUBTYPE_ACM 0x02
#define USB_CDC_SUBTYPE_UNION 0x06
#define USB_CDC_ETH_FUNC 0x0f
#define USB_CALL_MGMT_CAP_SELF 0x01
#define USB_CDC_ACM_CAP_COMM_FEATURE 0x01
#define USB_CDC_ACM_CAP_LINE_CTL 0x02
#define USB_CDC_ACM_CAP_SEND_BREAK 0x04
#define USB_CDC_ACM_CAP_NET_CONN 0x08
#define USB_CDC_ACM_CAP_ALL 0x0f
#define USB_CDC_ACM_CAP_PHONE 0x07
#define USB_BCD_CDC 0x0110

#define XUSB_CDC_REQ_SET_LINE_CODING 0x20
#define XUSB_CDC_REQ_GET_LINE_CODING 0x21
#define XUSB_CDC_REQ_SET_CARRIER 0x22
#define XUSB_CDC_REQ_SEND_BREAK 0x23
#define XUSB_CDC_REQ_SET_ETH_MULTICAST_FILTERS 0x40
#define XUSB_CDC_REQ_ETH_PACKET_FILTER 0x43
#define XUSB_CDC_REQ_GET_ETH_STATISTIC 0x44
#define XUSB_SEND_ENCAPSULATED_COMMAND 0x00
#define XUSB_GET_ENCAPSULATED_RESPONSE 0x01

/* CDC notifications carried on the interrupt IN endpoint (bmRequestType = 0xA1). */
#define USB_CDC_NOTIFICATION_NETWORK_CONNECTION      0x00
#define USB_CDC_NOTIFICATION_RESPONSE_AVAILABLE      0x01
#define USB_CDC_NOTIFICATION_CONNECTION_SPEED_CHANGE 0x2A

#define USB_RNDIS_IRQ_EP 1
#define USB_RNDIS_BULK_IN_EP 2
#define USB_RNDIS_BULK_OUT_EP 3
#define USB_VCP_TRC_IRQ_EP 4
#define USB_VCP_TRC_BULK_IN_EP 5
#define USB_VCP_TRC_BULK_OUT_EP 6
#define USB_VCP_DIAG_IRQ_EP 7
#define USB_VCP_DIAG_BULK_IN_EP 8
#define USB_VCP_DIAG_BULK_OUT_EP 9
#define USB_VCP_AT_IRQ_IN_EP 10
#define USB_VCP_AT_BULK_IN_EP 11
#define USB_VCP_AT_BULK_OUT_EP 12

#define USB_TRACE_IRQ_EP USB_VCP_TRC_IRQ_EP
#define USB_TRACE_OUT_EP USB_VCP_TRC_BULK_OUT_EP
#define USB_TRACE_IN_EP USB_VCP_TRC_BULK_IN_EP
#define USB_DIAG_IRQ_EP USB_VCP_DIAG_IRQ_EP
#define USB_DIAG_OUT_EP USB_VCP_DIAG_BULK_OUT_EP
#define USB_DIAG_IN_EP USB_VCP_DIAG_BULK_IN_EP
#define USB_AT_IRQ_EP USB_VCP_AT_IRQ_IN_EP
#define USB_AT_OUT_EP USB_VCP_AT_BULK_OUT_EP
#define USB_AT_IN_EP USB_VCP_AT_BULK_IN_EP
#define USB_RNDIS_OUT_EP USB_RNDIS_BULK_OUT_EP
#define USB_RNDIS_IN_EP USB_RNDIS_BULK_IN_EP

void Ch9Handler(struct Usb_DevData *InstancePtr, SetupPacket *SetupData);
void ClassReq(struct Usb_DevData *InstancePtr, SetupPacket *SetupData);

#ifdef __cplusplus
}
#endif

#endif /* USB_CH9_H */
