/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_usb_trace_cli.h
Description : CLI transport over the USB trace channel.
History:
***************************************************************************/

#ifndef U560_USB_TRACE_CLI_H
#define U560_USB_TRACE_CLI_H

#include <stdint.h>

#include "usb_cdc_handle.h"

#ifdef __cplusplus
extern "C" {
#endif

int u560_usb_trace_cli_init(void);
void u560_usb_trace_cli_on_rx_from_isr(const uint8_t *buf, uint32_t len);
void u560_usb_trace_cli_on_mode_change(u560_usb_trace_vcp_mode_t mode);
void u560_usb_trace_cli_on_usb_disconnect_from_isr(void);

#ifdef __cplusplus
}
#endif

#endif /* U560_USB_TRACE_CLI_H */
