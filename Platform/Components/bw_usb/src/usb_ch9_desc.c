/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_ch9_desc.c
Description : Descriptor responses for USB Chapter 9 requests.
History:
***************************************************************************/

#include "usb_function.h"
#include "usb_builtin_functions.h"
#include "u560_cplog_trace_relay.h"
#include "usb_diag.h"
#include <string.h>

#include "basic_state.h"
#include "usb_cdc_handle.h"
#include "usb_ch9_desc.h"
#include "usb_rndis_core.h"

#include "board_config.h"
#define USB_VID_BLUEWAVE               U560_BOARD_USB_VID
#define USB_PID_FULL_RUNTIME           U560_BOARD_USB_PID
#define USB_PID_VCP_ONLY               0xF562U
#define USB_PID_RNDIS_ONLY             U560_BOARD_USB_PID

/*
 * Device Descriptors
 */
USB_STD_DEV_DESC __attribute__ ((aligned(16))) deviceDescVcp[] = {
    {/*
      * USB 2.0
      */
        sizeof(USB_STD_DEV_DESC),   /* bLength */
        USB_TYPE_DEVICE_DESC,       /* bDescriptorType */
        0x0200,                     /* bcdUSB 2.0 */
        0xEF,                       /* bDeviceClass */
        0x02,                       /* bDeviceSubClass */
        0x01,                       /* bDeviceProtocol */
        0x40,                       /* bMaxPackedSize0 */
        USB_VID_BLUEWAVE,           /* idVendor */
        USB_PID_VCP_ONLY,           /* idProduct */
        0x0100,                     /* bcdDevice */
        0x01,                       /* iManufacturer */
        0x02,                       /* iProduct */
        0x03,                       /* iSerialNumber */
        0x01                        /* bNumConfigurations */
    }
};

USB_STD_DEV_DESC __attribute__ ((aligned(16))) deviceDescRndis[] = {
    {/*
      * USB 2.0
      */
        sizeof(USB_STD_DEV_DESC),   /* bLength */
        USB_TYPE_DEVICE_DESC,       /* bDescriptorType */
        0x0200,                     /* bcdUSB 2.0 */
        0xEF,                       /* bDeviceClass */
        0x02,                       /* bDeviceSubClass */
        0x01,                       /* bDeviceProtocol */
        0x40,                       /* bMaxPackedSize0 */
        USB_VID_BLUEWAVE,           /* idVendor */
        USB_PID_RNDIS_ONLY,         /* idProduct */
        0x0100,                     /* bcdDevice */
        0x01,                       /* iManufacturer */
        0x02,                       /* iProduct */
        0x03,                       /* iSerialNumber */
        0x01                        /* bNumConfigurations */
    }
};

USB_STD_DEV_DESC __attribute__ ((aligned(16))) deviceDesc[] = {
    {/*
      * USB 2.0
      */
        sizeof(USB_STD_DEV_DESC),   /* bLength */
        USB_TYPE_DEVICE_DESC,       /* bDescriptorType */
        0x0200,                     /* bcdUSB 2.0 */
        0xEF,                       /* Composite device with IAD */
        0x02,                       /* bDeviceSubClass */
        0x01,                       /* bDeviceProtocol */
        0x40,                       /* bMaxPackedSize0 */
        USB_VID_BLUEWAVE,           /* idVendor */
        USB_PID_FULL_RUNTIME,       /* idProduct */
        0x0100,                     /* bcdDevice */
        0x01,                       /* iManufacturer */
        0x02,                       /* iProduct */
        0x03,                       /* iSerialNumber */
        0x01                        /* bNumConfigurations */
    }
};

/*
 * Configuration Descriptors
 */
/* =================VCP ONLY CONFIG================= */
USB_VCP_CONFIG __attribute__ ((aligned(16))) config1 = {
    {/* Std Config */
        sizeof(USB_STD_CFG_DESC),   /* bLength */
        USB_TYPE_CONFIG_DESC,       /* bDescriptorType */
        sizeof(USB_VCP_CONFIG),     /* wTotalLength */
        0x02,                       /* bNumInterfaces */
        0x01,                       /* bConfigurationValue */
        0x04,                       /* iConfiguration */
        0xC0,                       /* bmAttribute */
        0x00                        /* bMaxPower */
    },
    {/*
      * =================VCP-UART0===============
      * AID0 Config
      */
        sizeof(USB_IF_ASSOC_DESC),          /* bLength: Interface Descriptor size */
        USB_TYPE_INTERFACE_ASSOCIATION,     /* bDescriptorType: IAD */
        0x00,                               /* bFirstInterface */
        0x02,                               /* bInterfaceCount */
        USB_CDC_CLASS,                      /* bFunctionClass: CDC */
        USB_CDC_SUBCLASS_ACM,               /* bFunctionSubClass */
        0x01,                               /* bFunctionProtocol */
        0x05                                /* iFunction */
    },
    {
        /*
         * VCP0 Config
         * */

        {/*commucation Interface Config*/
            sizeof(USB_STD_IF_DESC),        /* bLength */
            USB_TYPE_INTERFACE_DESC,        /* bDescriptorType */
            0x00,                           /* bInterfaceNumber */
            0x00,                           /* bAlternateSetting */
            0x01,                           /* bNumEndPoints */
            USB_CDC_CLASS,                  /* bInterfaceClass */
            USB_CDC_SUBCLASS_ACM,           /* bInterfaceSubClass */
            0x01,                           /* bInterfaceProtocol */
            0x05                            /* iInterface */
        },

        /* CDC Header Config */
        {
            sizeof(USB_CDC_HEADER_DESC),
            USB_CDC_CS_INTERFACE,
            USB_CDC_SUBTYPE_HEADER,
            USB_BCD_CDC
        },

        /* CDC call management descriptor */
        {
            sizeof(USB_CDC_CALL_MANAGEMENT_DESC),
            USB_CDC_CS_INTERFACE,
            USB_CDC_SUBTYPE_CALL_MANAGEMENT,
            USB_CALL_MGMT_CAP_SELF,
            0x01
        },

        /* CDC Abstract Control Management Descriptor */
        {
            sizeof(USB_CDC_ACM_DESC),
            USB_CDC_CS_INTERFACE,
            USB_CDC_SUBTYPE_ACM,
            0x02
        },

        /* CDC Union Descriptor */
        {
            sizeof(USB_CDC_UNION_DESC),
            USB_CDC_CS_INTERFACE,
            USB_CDC_SUBTYPE_UNION,
            0x00,
            0x01
        },

        /* Interrupt endpoint config */
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x80 | USB_AT_IRQ_EP,           /* bEndpointAddress */
            0x03,                           /* bmAttribute */
            0x08,
            0x00,                           /* wMaxPacketSize */
            0x10                            /* bInterval */
        },

        /*VCP0 DATA Interface Config */
        {
            sizeof(USB_STD_IF_DESC),        /* bLength */
            USB_TYPE_INTERFACE_DESC,        /* bDescriptorType */
            0x01,                           /* bInterfaceNumber */
            0x00,                           /* bAlternateSetting */
            0x02,                           /* bNumEndPoints */
            USB_CDC_DATA_CLASS,             /* bInterfaceClass */
            0x00,                           /* bInterfaceSubClass */
            USB_CDC_PROTOCOL_NONE,          /* bInterfaceProtocol */
            0x05                            /* iInterface */
        },

        /* Bulk In Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),
            USB_TYPE_ENDPOINT_CFG_DESC,
            0x80 | USB_VCP_AT_BULK_IN_EP,
            0x02,
            0x00,
            0x02,
            0x00
        },

        /* Bulk Out Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),
            USB_TYPE_ENDPOINT_CFG_DESC,
            0x00 | USB_VCP_AT_BULK_OUT_EP,
            0x02,
            0x00,
            0x02,
            0x00
        }
    }
};

/* =================RNDIS + AP DIAG CONFIG================= */
USB_RNDIS_APDIAG_CONFIG __attribute__ ((aligned(16))) config2 = {
    {/* Std Config */
        sizeof(USB_STD_CFG_DESC),   /* bLength */
        USB_TYPE_CONFIG_DESC,       /* bDescriptorType */
        sizeof(USB_RNDIS_APDIAG_CONFIG),/* wTotalLength */
        0x03,                       /* bNumInterfaces */
        0x01,                       /* bConfigurationValue */
        0x04,                       /* iConfiguration */
        0xc0,                       /* bmAttribute */
        0x0                         /* bMaxPower */
    },
    {/*
      * ================RNDIS CONFIG=================
      * AID rndis
      */
        sizeof(USB_IF_ASSOC_DESC),          /* bLength: Interface Descriptor size */
        USB_TYPE_INTERFACE_ASSOCIATION,     /* bDescriptorType: IAD */
        0x00,                               /* bFirstInterface */
        0x02,                               /* bInterfaceCount */
        0xE0,                               /* bFunctionClass:   Wireless Controller */
        0x01,                               /* bFunctionSubClass   RF */
        0x03,                               /* bFunctionProtocol */
        0x05                                /* iFunction */
    },
    {
        /*
         * AID Interface
         * */

        /*commucation Interface Config*/
        {
            sizeof(USB_STD_IF_DESC),        /* bLength */
            USB_TYPE_INTERFACE_DESC,        /* bDescriptorType */
            0x00,                           /* bInterfaceNumber */
            0x00,                           /* bAlternateSetting */
            0x01,                           /* bNumEndPoints */
            0xE0,                           /* bInterfaceClass */
            0x01,                           /* bInterfaceSubClass */
            0x03,                           /* bInterfaceProtocol */
            0x05                            /* iInterface */
        },

        /* CDC Header Config */
        {
            sizeof(USB_CDC_HEADER_DESC),    /* bLength */
            USB_CDC_CS_INTERFACE,           /* bDescriptorType */
            USB_CDC_SUBTYPE_HEADER,         /* bDescriptorSubType */
            USB_BCD_CDC                     /* BCD CDC */
        },

        /* CDC call management descriptor */
        {
            sizeof(USB_CDC_CALL_MANAGEMENT_DESC),
            USB_CDC_CS_INTERFACE,
            USB_CDC_SUBTYPE_CALL_MANAGEMENT,
            0x00,
            0x01
        },

        /* CDC Abstract Control Management Descriptor */
        {
            sizeof(USB_CDC_ACM_DESC),
            USB_CDC_CS_INTERFACE,
            USB_CDC_SUBTYPE_ACM,
            0x00                         /* Device Support the notification Network connection*/
        },

        /* CDC Union Descriptor */
        {
            sizeof(USB_CDC_UNION_DESC),
            USB_CDC_CS_INTERFACE,
            USB_CDC_SUBTYPE_UNION,
            0x00,                        /* Rndis commucation controller */
            0x01                         /* Rndis Ethernet Data */
        },

        /* Interrupt endpoint config - Rndis notify irq endpoint*/
        {
            sizeof(USB_STD_EP_DESC),      /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,   /* bDescriptorType */
            0x80 | USB_RNDIS_IRQ_EP,      /* bEndpointAddress */
            0x03,                         /* bmAttribute  */
            0x08,
            0x00,                         /* wMaxPacketSize */
            0x08                          /* bInterval = (High Speed = 2 ^ bInterval * 125 us)*/
        },

        /* DATA Interface Config */
        {
            sizeof(USB_STD_IF_DESC),      /* bLength */
            USB_TYPE_INTERFACE_DESC,      /* bDescriptorType */
            0x01,                         /* bInterfaceNumber */
            0x00,                         /* bAlternateSetting */
            0x02,                         /* bNumEndPoints */
            USB_CDC_DATA_CLASS,           /* bInterfaceClass */
            0x0,                          /* bInterfaceSubClass */
            USB_CDC_PROTOCOL_NONE,        /* bInterfaceProtocol */
            0x05                          /* iInterface */
        },

        /* Bulk In Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),      /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,   /* bDescriptorType */
            0x80 | USB_RNDIS_BULK_IN_EP,  /* bEndpointAddress */
            0x02,                         /* bmAttribute  */
            0x00,
            0x02,                         /* wMaxPacketSize */
            0x00                          /* bInterval */
        },

        /* Bulk Out Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),      /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,   /* bDescriptorType */
            0x00 | USB_RNDIS_BULK_OUT_EP, /* bEndpointAddress */
            0x02,                         /* bmAttribute  */
            0x00,
            0x02,                         /* wMaxPacketSize */
            0x00                          /* bInterval */
        }
    },
    {
        /*
         * AP DIAG Interface Config
         */
        {
            sizeof(USB_STD_IF_DESC),      /* bLength */
            USB_TYPE_INTERFACE_DESC,      /* bDescriptorType */
            0x02,                         /* bInterfaceNumber */
            0x00,                         /* bAlternateSetting */
            0x02,                         /* bNumEndPoints */
            0xFF,                         /* bInterfaceClass */
            0x00,                         /* bInterfaceSubClass */
            0x00,                         /* bInterfaceProtocol */
            0x06                          /* iInterface */
        },

        /* Bulk In Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),      /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,   /* bDescriptorType */
            0x80 | USB_VCP_AT_BULK_IN_EP, /* bEndpointAddress */
            0x02,                         /* bmAttribute  */
            0x00,
            0x02,                         /* wMaxPacketSize */
            0x00                          /* bInterval */
        },

        /* Bulk Out Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),      /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,   /* bDescriptorType */
            0x00 | USB_VCP_AT_BULK_OUT_EP,/* bEndpointAddress */
            0x02,                         /* bmAttribute  */
            0x00,
            0x02,                         /* wMaxPacketSize */
            0x00                          /* bInterval */
        }
    }
};

/* =================COMPOSITE RUNTIME CONFIG================= */
USB_RNDIS_CONFIG __attribute__ ((aligned(16))) config3 = {
    {/* Std Config */
        sizeof(USB_STD_CFG_DESC),   /* bLength */
        USB_TYPE_CONFIG_DESC,       /* bDescriptorType */
        sizeof(USB_RNDIS_CONFIG),   /* wTotalLength */
        0x05,                       /* bNumInterfaces */
        0x01,                       /* bConfigurationValue */
        0x04,                       /* iConfiguration */
        0xc0,                       /* bmAttribute */
        0x0                         /* bMaxPower */
    },
    {/*
      * ================RNDIS CONFIG=================
      * AID rndis
      */
        sizeof(USB_IF_ASSOC_DESC),          /* bLength: Interface Descriptor size */
        USB_TYPE_INTERFACE_ASSOCIATION,     /* bDescriptorType: IAD */
        0x00,                               /* bFirstInterface */
        0x02,                               /* bInterfaceCount */
        0xE0,                               /* bFunctionClass:   Wireless Controller */
        0x01,                               /* bFunctionSubClass   RF */
        0x03,                               /* bFunctionProtocol */
        0x05                                /* iFunction */
    },
    {
        /*
         * AID Interface
         * */

        /*commucation Interface Config*/
        {
            sizeof(USB_STD_IF_DESC),        /* bLength */
            USB_TYPE_INTERFACE_DESC,        /* bDescriptorType */
            0x00,                           /* bInterfaceNumber */
            0x00,                           /* bAlternateSetting */
            0x01,                           /* bNumEndPoints */
            0xE0,                           /* bInterfaceClass */
            0x01,                           /* bInterfaceSubClass */
            0x03,                           /* bInterfaceProtocol */
            0x05                            /* iInterface */
        },

        /* CDC Header Config */
        {
            sizeof(USB_CDC_HEADER_DESC),    /* bLength */
            USB_CDC_CS_INTERFACE,           /* bDescriptorType */
            USB_CDC_SUBTYPE_HEADER,         /* bDescriptorSubType */
            USB_BCD_CDC                     /* BCD CDC */
        },

        /* CDC call management descriptor */
        {
            sizeof(USB_CDC_CALL_MANAGEMENT_DESC),
            USB_CDC_CS_INTERFACE,
            USB_CDC_SUBTYPE_CALL_MANAGEMENT,
            0x00,
            0x01
        },

        /* CDC Abstract Control Management Descriptor */
        {
            sizeof(USB_CDC_ACM_DESC),
            USB_CDC_CS_INTERFACE,
            USB_CDC_SUBTYPE_ACM,
            0x00                         /* Device Support the notification Network connection*/
        },

        /* CDC Union Descriptor */
        {
            sizeof(USB_CDC_UNION_DESC),
            USB_CDC_CS_INTERFACE,
            USB_CDC_SUBTYPE_UNION,
            0x00,                        /* Rndis commucation controller */
            0x01                         /* Rndis Ethernet Data */
        },

        /* Interrupt endpoint config - Rndis notify irq endpoint*/
        {
            sizeof(USB_STD_EP_DESC),      /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,   /* bDescriptorType */
            0x80 | USB_RNDIS_IRQ_EP,      /* bEndpointAddress */
            0x03,                         /* bmAttribute  */
            0x08,
            0x00,                         /* wMaxPacketSize */
            0x08                          /* bInterval = (High Speed = 2 ^ bInterval * 125 us)*/
        },

        /* DATA Interface Config */
        {
            sizeof(USB_STD_IF_DESC),      /* bLength */
            USB_TYPE_INTERFACE_DESC,      /* bDescriptorType */
            0x01,                         /* bInterfaceNumber */
            0x00,                         /* bAlternateSetting */
            0x02,                         /* bNumEndPoints */
            USB_CDC_DATA_CLASS,           /* bInterfaceClass */
            0x0,                          /* bInterfaceSubClass */
            USB_CDC_PROTOCOL_NONE,        /* bInterfaceProtocol */
            0x05                          /* iInterface */
        },

        /* Bulk In Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),      /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,   /* bDescriptorType */
            0x80 | USB_RNDIS_BULK_IN_EP,  /* bEndpointAddress */
            0x02,                         /* bmAttribute  */
            0x00,
            0x02,                         /* wMaxPacketSize */
            0x00                          /* bInterval */
        },

        /* Bulk Out Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),      /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,   /* bDescriptorType */
            0x00 | USB_RNDIS_BULK_OUT_EP, /* bEndpointAddress */
            0x02,                         /* bmAttribute  */
            0x00,
            0x02,                         /* wMaxPacketSize */
            0x00                          /* bInterval */
        }
    },
    {
        /*
         * VCP0 Config
         * */

        /*VCP0 DATA Interface Config */
        {
            sizeof(USB_STD_IF_DESC),        /* bLength */
            USB_TYPE_INTERFACE_DESC,        /* bDescriptorType */
            0x02,                           /* bInterfaceNumber */
            0x00,                           /* bAlternateSetting */
            0x02,                           /* bNumEndPoints */
            0xFF,                           /* bInterfaceClass */
            0x0,                            /* bInterfaceSubClass */
            0x0,                            /* bInterfaceProtocol */
            0x07                            /* iInterface */
        },

        /* Bulk In Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x80 | USB_VCP_DIAG_BULK_IN_EP, /* bEndpointAddress */
            0x02,                           /* bmAttribute  */
            0x00,
            0x02,                           /* wMaxPacketSize */
            0x00                            /* bInterval */
        },

        /* Bulk Out Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x00 | USB_VCP_DIAG_BULK_OUT_EP,/* bEndpointAddress */
            0x02,                           /* bmAttribute  */
            0x00,
            0x02,                           /* wMaxPacketSize */
            0x00                            /* bInterval */
        }
    },
    {
        /*
         * VCP1 Config
         * */

        /*VCP1 DATA Interface Config */
        {
            sizeof(USB_STD_IF_DESC),        /* bLength */
            USB_TYPE_INTERFACE_DESC,        /* bDescriptorType */
            0x03,                           /* bInterfaceNumber */
            0x00,                           /* bAlternateSetting */
            0x02,                           /* bNumEndPoints */
            0xFF,                           /* bInterfaceClass */
            0x0,                            /* bInterfaceSubClass */
            0x0,                            /* bInterfaceProtocol */
            0x08                            /* iInterface */
        },

        /* Bulk In Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x80 | USB_VCP_AT_BULK_IN_EP,   /* bEndpointAddress */
            0x02,                           /* bmAttribute  */
            0x00,
            0x02,                           /* wMaxPacketSize */
            0x00                            /* bInterval */
        },

        /* Bulk Out Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x00 | USB_VCP_AT_BULK_OUT_EP,  /* bEndpointAddress */
            0x02,                           /* bmAttribute  */
            0x00,
            0x02,                           /* wMaxPacketSize */
            0x00                            /* bInterval */
        }
    },
    {
        /*
         * VCP2 Config
         * */

        /*VCP2 DATA Interface Config */
        {
            sizeof(USB_STD_IF_DESC),        /* bLength */
            USB_TYPE_INTERFACE_DESC,        /* bDescriptorType */
            0x04,                           /* bInterfaceNumber */
            0x00,                           /* bAlternateSetting */
            0x02,                           /* bNumEndPoints */
            0xFF,                           /* bInterfaceClass */
            0x0,                            /* bInterfaceSubClass */
            0x0,                            /* bInterfaceProtocol */
            0x06                            /* iInterface */
        },

        /* Bulk In Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x80 | USB_VCP_TRC_BULK_IN_EP,  /* bEndpointAddress */
            0x02,                           /* bmAttribute  */
            0x00,
            0x02,                           /* wMaxPacketSize */
            0x00                            /* bInterval */
        },

        /* Bulk Out Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x00 | USB_VCP_TRC_BULK_OUT_EP, /* bEndpointAddress */
            0x02,                           /* bmAttribute  */
            0x00,
            0x02,                           /* wMaxPacketSize */
            0x00                            /* bInterval */
        }
    }
};

/* =================ECM ONLY CONFIG================= */
USB_ECM_ONLY_CONFIG __attribute__ ((aligned(16))) config2Ecm = {
    {/* Std Config */
        sizeof(USB_STD_CFG_DESC),   /* bLength */
        USB_TYPE_CONFIG_DESC,       /* bDescriptorType */
        sizeof(USB_ECM_ONLY_CONFIG),/* wTotalLength */
        0x02,                       /* bNumInterfaces */
        0x01,                       /* bConfigurationValue */
        0x04,                       /* iConfiguration */
        0xc0,                       /* bmAttribute */
        0x0                         /* bMaxPower */
    },
    {
        /*
         * ================ECM CONFIG=================
         * AID ecm
         */

        /*commucation Interface Config*/
        {
            sizeof(USB_STD_IF_DESC),        /* bLength */
            USB_TYPE_INTERFACE_DESC,        /* bDescriptorType */
            0x00,                           /* bInterfaceNumber */
            0x00,                           /* bAlternateSetting */
            0x01,                           /* bNumEndPoints */
            0x02,                           /* bInterfaceClass */
            0x06,                           /* bInterfaceSubClass */
            0x00,                           /* bInterfaceProtocol */
            0x05                            /* iInterface */
        },

        /* CDC Header Config */
        {
            sizeof(USB_CDC_HEADER_DESC),    /* bLength */
            USB_CDC_CS_INTERFACE,           /* bDescriptorType */
            USB_CDC_SUBTYPE_HEADER,         /* bDescriptorSubType */
            USB_BCD_CDC                     /* BCD CDC */
        },

        /* CDC Union Descriptor */
        {
            sizeof(USB_CDC_UNION_DESC),
            USB_CDC_CS_INTERFACE,
            USB_CDC_SUBTYPE_UNION,
            0x00,                           /* Ecm commucation controller */
            0x01                            /* Ecm Ethernet Data */
        },

        /* CDC eth func Descriptor */
        {
            sizeof(USB_CDC_ETH_FUNC_DESC),
            USB_CDC_CS_INTERFACE,
            USB_CDC_ETH_FUNC,
            0x06,                           /* ethernet network func */
            0x0,
            1514,
            0x0,
            0x0
        },

        /* Interrupt endpoint config - ecm notify irq endpoint*/
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x80 | USB_RNDIS_IRQ_EP,        /* bEndpointAddress */
            0x03,                           /* bmAttribute  */
            0x08,
            0x00,                           /* wMaxPacketSize */
            0x08                            /* bInterval = (High Speed = 2 ^ bInterval * 125 us)*/
        },

        /* DATA Interface Config */
        {
            sizeof(USB_STD_IF_DESC),        /* bLength */
            USB_TYPE_INTERFACE_DESC,        /* bDescriptorType */
            0x01,                           /* bInterfaceNumber */
            0x00,                           /* bAlternateSetting */
            0x00,                           /* bNumEndPoints */
            USB_CDC_DATA_CLASS,             /* bInterfaceClass */
            0x0,                            /* bInterfaceSubClass */
            USB_CDC_PROTOCOL_NONE,          /* bInterfaceProtocol */
            0x00                            /* iInterface */
        },

        /* DATA Interface Config */
        {
            sizeof(USB_STD_IF_DESC),        /* bLength */
            USB_TYPE_INTERFACE_DESC,        /* bDescriptorType */
            0x01,                           /* bInterfaceNumber */
            0x01,                           /* bAlternateSetting */
            0x02,                           /* bNumEndPoints */
            USB_CDC_DATA_CLASS,             /* bInterfaceClass */
            0x0,                            /* bInterfaceSubClass */
            USB_CDC_PROTOCOL_NONE,          /* bInterfaceProtocol */
            0x05                            /* iInterface */
        },

        /* Bulk In Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x80 | USB_RNDIS_BULK_IN_EP,    /* bEndpointAddress */
            0x02,                           /* bmAttribute  */
            0x00,
            0x02,                           /* wMaxPacketSize */
            0x00                            /* bInterval */
        },

        /* Bulk Out Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x00 | USB_RNDIS_BULK_OUT_EP,   /* bEndpointAddress */
            0x02,                           /* bmAttribute  */
            0x00,
            0x02,                           /* wMaxPacketSize */
            0x00                            /* bInterval */
        }
    }
};

/* =================COMPOSITE ECM CONFIG================= */
USB_ECM_CONFIG __attribute__ ((aligned(16))) config3Ecm = {
    {/* Std Config */
        sizeof(USB_STD_CFG_DESC),   /* bLength */
        USB_TYPE_CONFIG_DESC,       /* bDescriptorType */
        sizeof(USB_ECM_CONFIG),     /* wTotalLength */
        0x05,                       /* bNumInterfaces */
        0x01,                       /* bConfigurationValue */
        0x04,                       /* iConfiguration */
        0xc0,                       /* bmAttribute */
        0x0                         /* bMaxPower */
    },
    {
        /*
         * ================ECM CONFIG=================
         * AID ecm
         */

        /*commucation Interface Config*/
        {
            sizeof(USB_STD_IF_DESC),        /* bLength */
            USB_TYPE_INTERFACE_DESC,        /* bDescriptorType */
            0x00,                           /* bInterfaceNumber */
            0x00,                           /* bAlternateSetting */
            0x01,                           /* bNumEndPoints */
            0x02,                           /* bInterfaceClass */
            0x06,                           /* bInterfaceSubClass */
            0x00,                           /* bInterfaceProtocol */
            0x05                            /* iInterface */
        },

        /* CDC Header Config */
        {
            sizeof(USB_CDC_HEADER_DESC),    /* bLength */
            USB_CDC_CS_INTERFACE,           /* bDescriptorType */
            USB_CDC_SUBTYPE_HEADER,         /* bDescriptorSubType */
            USB_BCD_CDC                     /* BCD CDC */
        },

        /* CDC Union Descriptor */
        {
            sizeof(USB_CDC_UNION_DESC),
            USB_CDC_CS_INTERFACE,
            USB_CDC_SUBTYPE_UNION,
            0x00,                           /* Ecm commucation controller */
            0x01                            /* Ecm Ethernet Data */
        },

        /* CDC eth func Descriptor */
        {
            sizeof(USB_CDC_ETH_FUNC_DESC),
            USB_CDC_CS_INTERFACE,
            USB_CDC_ETH_FUNC,
            0x09,                           /* ethernet network func */
            0x0,
            1514,
            0x0,
            0x0
        },

        /* Interrupt endpoint config - ecm notify irq endpoint*/
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x80 | USB_RNDIS_IRQ_EP,        /* bEndpointAddress */
            0x03,                           /* bmAttribute  */
            0x08,
            0x00,                           /* wMaxPacketSize */
            0x08                            /* bInterval = (High Speed = 2 ^ bInterval * 125 us)*/
        },

        /* DATA Interface Config */
        {
            sizeof(USB_STD_IF_DESC),        /* bLength */
            USB_TYPE_INTERFACE_DESC,        /* bDescriptorType */
            0x01,                           /* bInterfaceNumber */
            0x00,                           /* bAlternateSetting */
            0x00,                           /* bNumEndPoints */
            USB_CDC_DATA_CLASS,             /* bInterfaceClass */
            0x0,                            /* bInterfaceSubClass */
            USB_CDC_PROTOCOL_NONE,          /* bInterfaceProtocol */
            0x00                            /* iInterface */
        },

        /* DATA Interface Config */
        {
            sizeof(USB_STD_IF_DESC),        /* bLength */
            USB_TYPE_INTERFACE_DESC,        /* bDescriptorType */
            0x01,                           /* bInterfaceNumber */
            0x01,                           /* bAlternateSetting */
            0x02,                           /* bNumEndPoints */
            USB_CDC_DATA_CLASS,             /* bInterfaceClass */
            0x0,                            /* bInterfaceSubClass */
            USB_CDC_PROTOCOL_NONE,          /* bInterfaceProtocol */
            0x05                            /* iInterface */
        },

        /* Bulk In Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x80 | USB_RNDIS_BULK_IN_EP,    /* bEndpointAddress */
            0x02,                           /* bmAttribute  */
            0x00,
            0x02,                           /* wMaxPacketSize */
            0x00                            /* bInterval */
        },

        /* Bulk Out Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x00 | USB_RNDIS_BULK_OUT_EP,   /* bEndpointAddress */
            0x02,                           /* bmAttribute  */
            0x00,
            0x02,                           /* wMaxPacketSize */
            0x00                            /* bInterval */
        }
    },
    {
        /*
         * VCP0 Config
         * */

        /*VCP0 DATA Interface Config */
        {
            sizeof(USB_STD_IF_DESC),        /* bLength */
            USB_TYPE_INTERFACE_DESC,        /* bDescriptorType */
            0x02,                           /* bInterfaceNumber */
            0x00,                           /* bAlternateSetting */
            0x02,                           /* bNumEndPoints */
            0xFF,                           /* bInterfaceClass */
            0x0,                            /* bInterfaceSubClass */
            0x0,                            /* bInterfaceProtocol */
            0x07                            /* iInterface */
        },

        /* Bulk In Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x80 | USB_VCP_DIAG_BULK_IN_EP, /* bEndpointAddress */
            0x02,                           /* bmAttribute  */
            0x00,
            0x02,                           /* wMaxPacketSize */
            0x00                            /* bInterval */
        },

        /* Bulk Out Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x00 | USB_VCP_DIAG_BULK_OUT_EP,/* bEndpointAddress */
            0x02,                           /* bmAttribute  */
            0x00,
            0x02,                           /* wMaxPacketSize */
            0x00                            /* bInterval */
        }
    },
    {
        /*
         * VCP1 Config
         * */

        /*VCP1 DATA Interface Config */
        {
            sizeof(USB_STD_IF_DESC),        /* bLength */
            USB_TYPE_INTERFACE_DESC,        /* bDescriptorType */
            0x03,                           /* bInterfaceNumber */
            0x00,                           /* bAlternateSetting */
            0x02,                           /* bNumEndPoints */
            0xFF,                           /* bInterfaceClass */
            0x0,                            /* bInterfaceSubClass */
            0x0,                            /* bInterfaceProtocol */
            0x08                            /* iInterface */
        },

        /* Bulk In Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x80 | USB_VCP_AT_BULK_IN_EP,   /* bEndpointAddress */
            0x02,                           /* bmAttribute  */
            0x00,
            0x02,                           /* wMaxPacketSize */
            0x00                            /* bInterval */
        },

        /* Bulk Out Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x00 | USB_VCP_AT_BULK_OUT_EP,  /* bEndpointAddress */
            0x02,                           /* bmAttribute  */
            0x00,
            0x02,                           /* wMaxPacketSize */
            0x00                            /* bInterval */
        }
    },
    {
        /*
         * VCP2 Config
         * */

        /*VCP2 DATA Interface Config */
        {
            sizeof(USB_STD_IF_DESC),        /* bLength */
            USB_TYPE_INTERFACE_DESC,        /* bDescriptorType */
            0x04,                           /* bInterfaceNumber */
            0x00,                           /* bAlternateSetting */
            0x02,                           /* bNumEndPoints */
            0xFF,                           /* bInterfaceClass */
            0x0,                            /* bInterfaceSubClass */
            0x0,                            /* bInterfaceProtocol */
            0x06                            /* iInterface */
        },

        /* Bulk In Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x80 | USB_VCP_TRC_BULK_IN_EP,  /* bEndpointAddress */
            0x02,                           /* bmAttribute  */
            0x00,
            0x02,                           /* wMaxPacketSize */
            0x00                            /* bInterval */
        },

        /* Bulk Out Endpoint Config */
        {
            sizeof(USB_STD_EP_DESC),        /* bLength */
            USB_TYPE_ENDPOINT_CFG_DESC,     /* bDescriptorType */
            0x00 | USB_VCP_TRC_BULK_OUT_EP, /* bEndpointAddress */
            0x02,                           /* bmAttribute  */
            0x00,
            0x02,                           /* wMaxPacketSize */
            0x00                            /* bInterval */
        }
    }
};

/*
 * String Descriptors
 */
static u8 s_VcpStringList[1][6][32] = {
    {
        "BW",
        "BlueWave INC",                 /* Manufacturer */
        "BlueWave AP Diag",              /* Product */
        "0123456789ABCDEF",             /* Serial ID */
        "BlueWave Usb Config",          /* Config */
        "BlueWave AP Diag"              /* Interface */
    }
};

static u8 s_RndisOnlyStringList[1][7][32] = {
    {
        "BW",
        U560_BOARD_USB_VENDOR,                 /* Manufacturer */
        U560_BOARD_USB_PRODUCT,             /* Product */
        U560_BOARD_USB_SERIAL,             /* Serial ID */
        "BlueWave Usb Config",          /* Config */
        "BlueWave Rndis Interface",     /* Interface */
        "U560 AT"              /* Interface */
    }
};

static u8 s_EcmOnlyStringList[1][7][32] = {
    {
        "BW",
        "BlueWave INC",                 /* Manufacturer */
        "BlueWave Usb Ecm",             /* Product */
        "0123456789ABCDEF",             /* Serial ID */
        "BlueWave Usb Config",          /* Config */
        "CDC Ethernet Control Model",   /* Ecm interface */
        "2089846A96AB"                  /* MAC address */
    }
};

static u8 s_RndisStringList[1][9][32] = {
    {
        "BW",
        U560_BOARD_USB_VENDOR,          /* Manufacturer */
        U560_BOARD_USB_PRODUCT,         /* Product */
        U560_BOARD_USB_SERIAL,          /* Serial ID */
        "BlueWave Usb Config",          /* Config */
        "BlueWave Rndis Interface",     /* Rndis interface */
        "BlueWave Usb-Trace Interface", /* VCP2 interface */
        "BlueWave Usb-Diag Interface",  /* VCP0 interface */
        "BlueWave Usb-At Interface"     /* VCP1 interface */
    }
};

static u8 s_EcmStringList[1][10][32] = {
    {
        "BW",
        "BlueWave INC",                   /* Manufacturer */
        "BlueWave Vitual ComPort",        /* Product */
        "0123456789ABCDEF",               /* Serial ID */
        "BlueWave Usb Config",            /* Config */
        "CDC Ethernet Control Model",     /* Ecm interface */
        "BlueWave Usb-Trace Interface",   /* VCP2 interface */
        "BlueWave Usb-Diag Interface",    /* VCP0 interface */
        "BlueWave Usb-At Interface",      /* VCP1 interface */
        "2089846A96AB"                    /* MAC address */
    }
};

static const USB_STD_DEV_DESC *usb_ch9_get_device_desc(void)
{
    if (U560_USB_PROFILE == U560_USB_PROFILE_VCP) {
        return &deviceDescVcp[0];
    }
    if (U560_USB_PROFILE == U560_USB_PROFILE_RNDIS_ONLY) {
        return &deviceDescRndis[0];
    }
    return &deviceDesc[0];                      /* Full: AT + DIAG + CPLOG + RNDIS */
}

static const void *usb_ch9_get_cfg_desc(u32 *length)
{
    if (U560_USB_PROFILE == U560_USB_PROFILE_VCP) {
        *length = sizeof(config1);
        return &config1;
    }
    if (U560_USB_PROFILE == U560_USB_PROFILE_RNDIS_ONLY) {
        if (u560_usb_net_is_ecm()) {
            *length = sizeof(config2Ecm);
            return &config2Ecm;
        }
        *length = sizeof(config2);
        return &config2;
    }
    if (u560_usb_net_is_ecm()) {
        *length = sizeof(config3Ecm);
        return &config3Ecm;                    /* Full: AT + DIAG + CPLOG + ECM */
    }
    *length = sizeof(config3);
    return &config3;                            /* Full: AT + DIAG + CPLOG + RNDIS */
}


static u8 *usb_ch9_get_string_table(u32 *count, u32 *item_size)
{
    if (U560_USB_PROFILE == U560_USB_PROFILE_VCP) {
        *count = 6U;
        *item_size = sizeof(s_VcpStringList[0][0]);
        return &s_VcpStringList[0][0][0];
    }
    if (U560_USB_PROFILE == U560_USB_PROFILE_RNDIS_ONLY) {
        if (u560_usb_net_is_ecm()) {
            *count = 7U;
            *item_size = sizeof(s_EcmOnlyStringList[0][0]);
            return &s_EcmOnlyStringList[0][0][0];
        }
        *count = 7U;
        *item_size = sizeof(s_RndisOnlyStringList[0][0]);
        return &s_RndisOnlyStringList[0][0][0];
    }
    if (u560_usb_net_is_ecm()) {
        *count = 10U;                           /* Full: AT + DIAG + CPLOG + ECM */
        *item_size = sizeof(s_EcmStringList[0][0]);
        return &s_EcmStringList[0][0][0];
    }
    *count = 9U;                                /* Full: AT + DIAG + CPLOG + RNDIS */
    *item_size = sizeof(s_RndisStringList[0][0]);
    return &s_RndisStringList[0][0][0];
}

u32 Usb_Ch9SetupDevDescReply(struct Usb_DevData *InstancePtr, u8 *BufPtr, u32 BufLen)
{
    (void)InstancePtr;

    /* Check buffer pointer is there and buffer is big enough. */
    if ((BufPtr == NULL) || (BufLen < sizeof(USB_STD_DEV_DESC))) {
        return 0U;
    }

    memcpy(BufPtr, usb_ch9_get_device_desc(), sizeof(USB_STD_DEV_DESC));
    return sizeof(USB_STD_DEV_DESC);
}

u32 Usb_Ch9SetupCfgDescReply(struct Usb_DevData *InstancePtr, u8 *BufPtr, u32 BufLen)
{
    const void *cfg;
    u32 cfg_len;

    (void)InstancePtr;
    /* Check buffer pointer is there and buffer is big enough. */
    if ((BufPtr == NULL) || (BufLen < sizeof(USB_STD_CFG_DESC))) {
        return 0U;
    }

    cfg = usb_ch9_get_cfg_desc(&cfg_len);
    if (BufLen < sizeof(USB_STD_CFG_DESC)) return 0;
    memcpy(BufPtr,cfg,sizeof(USB_STD_CFG_DESC));
    BufPtr[4]=0;
    return usb_function_descriptor(BufPtr,sizeof(USB_STD_CFG_DESC),BufLen);
}

u32 Usb_Ch9SetupStrDescReply(struct Usb_DevData *InstancePtr, u8 *BufPtr, u32 BufLen, u8 Index)
{
    USB_STD_STRING_DESC *desc = (USB_STD_STRING_DESC *)BufPtr;
    u8 *strings;
    const char *src;
    u32 i;
    u32 count;
    u32 item_size;
    u32 len;

    (void)InstancePtr;
    if ((BufPtr == NULL) || (BufLen < 4U)) {
        return 0U;
    }

    if (Index == 0U) {
        desc->bLength = 4U;
        desc->bDescriptorType = USB_TYPE_STRING_DESC;
        desc->wLANGID[0] = 0x0409U;
        return 4U;
    }

    strings = usb_ch9_get_string_table(&count, &item_size);
    if (Index >= count) {
        return 0U;
    }

    src = (const char *)(strings + (Index * item_size));
    len = (u32)strlen(src);
    if ((len * 2U + 2U) > BufLen) {
        return 0U;
    }

    desc->bLength = (u8)(len * 2U + 2U);
    desc->bDescriptorType = USB_TYPE_STRING_DESC;
    for (i = 0U; i < len; ++i) {
        desc->wLANGID[i] = (u16)src[i];
    }
    return desc->bLength;
}

u32 Usb_Ch9SetupBosDescReply(u8 *BufPtr, u32 BufLen)
{
    USB_BOS_DESC bosDesc = {
        { sizeof(USB_STD_BOS_DESC), USB_TYPE_BOS_DESC, sizeof(USB_BOS_DESC), 0x02 },
        { sizeof(USB_STD_DEVICE_CAP_7BYTE), 0x10, 0x02, 0x06 },
        { sizeof(USB_STD_DEVICE_CAP_10BYTE), 0x10, 0x03, 0x00, 0x000F, 0x01, 0x01, 0x01F4 }
    };

    if ((BufPtr == NULL) || (BufLen < sizeof(USB_STD_BOS_DESC))) {
        return 0U;
    }

    memcpy(BufPtr, &bosDesc, sizeof(bosDesc));
    return sizeof(bosDesc);
}

s32 Usb_SetConfiguration(struct Usb_DevData *InstancePtr, SetupPacket *Ctrl)
{
    (void)Ctrl;

    if (InstancePtr == NULL) {
        return XST_FAILURE;
    }

    SetConfigDone(InstancePtr->PrivateData, 0U);
    if ((InstancePtr->State != USB_STATE_ADDRESS) &&
        (InstancePtr->State != USB_STATE_CONFIGURED)) {
        return XST_FAILURE;
    }

    InstancePtr->State = USB_STATE_CONFIGURED;
    return XST_SUCCESS;
}

s32 Usb_SetConfigurationApp(struct Usb_DevData *InstancePtr, SetupPacket *Ctrl)
{
    if (!InstancePtr || Ctrl->wValue>1 || Ctrl->wIndex || Ctrl->wLength) return XST_FAILURE;
    return usb_function_configure((u8)Ctrl->wValue)==0 ? XST_SUCCESS : XST_FAILURE;
}

/* Product descriptor selection; each function owns its interfaces and endpoints. */
int usb_builtin_functions_register(void)
{
    static struct usb_function network,at,diag,trace;
    if (U560_USB_PROFILE == U560_USB_PROFILE_VCP) {
        at=(struct usb_function){.descriptor=(const u8 *)&config1.iad0,
            .descriptor_length=sizeof(config1)-sizeof(config1.stdCfg),.interfaces=2,
            .setup=usb_serial_setup,.configure=usb_at_configure,.reset=usb_at_reset};
        return usb_function_register(&at);
    }
    if (u560_usb_net_is_ecm()) {
        network=(struct usb_function){.descriptor=(const u8 *)(U560_USB_PROFILE==U560_USB_PROFILE_FULL ? &config3Ecm.conf_ecm : &config2Ecm.conf_ecm),
            .descriptor_length=sizeof(USB_ECM_CFG),.interfaces=2};
    } else {
        network=(struct usb_function){.descriptor=(const u8 *)(U560_USB_PROFILE==U560_USB_PROFILE_FULL ? &config3.iad_rndis : &config2.iad_rndis),
            .descriptor_length=sizeof(USB_IF_ASSOC_DESC)+sizeof(USB_RNDIS_CFG),.interfaces=2};
    }
    network.setup=usb_network_setup; network.configure=usb_network_configure;
    network.reset=usb_network_reset;
    if (usb_function_register(&network)) return -1;
    if (U560_USB_PROFILE==U560_USB_PROFILE_RNDIS_ONLY) {
        if (u560_usb_net_is_ecm()) return 0;
        at=(struct usb_function){.descriptor=(const u8 *)&config2.vcp0,
            .descriptor_length=sizeof(USB_VCP_CONFIG_LIGHT),.interfaces=1,
            .setup=usb_serial_setup,.configure=usb_at_configure,.reset=usb_at_reset};
        return usb_function_register(&at);
    }
    diag=(struct usb_function){.descriptor=(const u8 *)(u560_usb_net_is_ecm() ? &config3Ecm.vcp0 : &config3.vcp0),
        .descriptor_length=sizeof(USB_VCP_CONFIG_LIGHT),.interfaces=1,
        .setup=usb_diag_setup,.configure=usb_diag_configure,.reset=usb_diag_port_reset};
    at=(struct usb_function){.descriptor=(const u8 *)(u560_usb_net_is_ecm() ? &config3Ecm.vcp1 : &config3.vcp1),
        .descriptor_length=sizeof(USB_VCP_CONFIG_LIGHT),.interfaces=1,
        .setup=usb_serial_setup,.configure=usb_at_configure,.reset=usb_at_reset};
    trace=(struct usb_function){.descriptor=(const u8 *)(u560_usb_net_is_ecm() ? &config3Ecm.vcp2 : &config3.vcp2),
        .descriptor_length=sizeof(USB_VCP_CONFIG_LIGHT),.interfaces=1,
        .setup=usb_serial_setup,.configure=usb_trace_configure,.reset=u560_cplog_trace_relay_on_usb_disconnect};
    if (usb_function_register(&diag) || usb_function_register(&at) || usb_function_register(&trace)) return -1;
    return 0;
}
