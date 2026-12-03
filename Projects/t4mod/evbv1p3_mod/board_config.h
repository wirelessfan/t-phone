/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : board_config.h
Description : Reference board configuration and peripheral settings.
History:
***************************************************************************/

#ifndef U560_MOD_BOARD_CONFIG_H
#define U560_MOD_BOARD_CONFIG_H

#define T4MOD_PRODUCT_BOARD_NAME "evbv1p3"
#define T4MOD_PRODUCT_BOARD_HAS_WIFI 0
#define U560_BOARD_UART_BAUD 2000000U
#ifndef U560_BOARD_UART3_LOG_ENABLE
#define U560_BOARD_UART3_LOG_ENABLE 1
#endif
#define U560_BOARD_BOOT_TRACE 1

/* An empty APN requests the subscription default. */
#define U560_BOARD_PDP_APN ""

/* Active-high network indicators on EVB v1.3. */
#define U560_BOARD_LED_RED_GPIO   11U
#define U560_BOARD_LED_GREEN_GPIO  9U

#define U560_BOARD_USB_VID 0x36F2U
#define U560_BOARD_USB_PID 0xF561U
#define U560_BOARD_USB_VENDOR "BlueWave INC"
#define U560_BOARD_USB_PRODUCT "BlueWave Vitual ComPort"
#define U560_BOARD_USB_SERIAL "0123456789ABCDEF"

/* Set these for the manufacturer's OTA service, or use the packet API. */
#define U560_BOARD_OTA_SERVER ""
#define U560_BOARD_OTA_API_KEY ""
#define U560_BOARD_OTA_DEVICE_ID ""

#endif
