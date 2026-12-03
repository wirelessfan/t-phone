/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usbd_core.h
Description : USB device core compatibility definitions for CherryUSB.
History:
***************************************************************************/

#ifndef U560_CHERRY_CORE_COMPAT_H
#define U560_CHERRY_CORE_COMPAT_H
#include "cherry_msc_port.h"
#include <string.h>
#define CONFIG_USBDEV_MAX_BUS 1
#define CONFIG_USBDEV_MSC_MAX_LUN 1
#define CONFIG_USBDEV_MSC_MAX_BUFSIZE 4096
#define CONFIG_USBDEV_MSC_MANUFACTURER_STRING "BlueWave"
#define CONFIG_USBDEV_MSC_PRODUCT_STRING "SD Card"
#define CONFIG_USBDEV_MSC_VERSION_STRING "1.00"
/* All upstream callbacks run in our worker; no second thread/polling queue. */
#define USB_NOCACHE_RAM_SECTION
#define USB_MEM_ALIGNX __attribute__((aligned(64)))
#define __PACKED __attribute__((packed))
#define __WEAK __attribute__((weak))
#define MIN(a,b) ((a)<(b)?(a):(b))
#define GET_BE16(p) (((uint16_t)(p)[0]<<8)|(p)[1])
#define GET_BE32(p) (((uint32_t)(p)[0]<<24)|((uint32_t)(p)[1]<<16)|((uint32_t)(p)[2]<<8)|(p)[3])
#define USBD_EVENT_INIT CHERRY_INIT
#define USBD_EVENT_DEINIT CHERRY_DEINIT
#define USBD_EVENT_RESET CHERRY_RESET
#define USBD_EVENT_CONFIGURED CHERRY_CONFIGURED
#define usbd_add_endpoint cherry_add_endpoint
#define usbd_ep_start_read cherry_start_read
#define usbd_ep_start_write cherry_start_write
#define usbd_ep_set_stall cherry_set_stall
#endif
