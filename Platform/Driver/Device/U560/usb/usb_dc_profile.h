/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_dc_profile.h
Description : USB device controller profile selection.
History:
***************************************************************************/

#ifndef USB_DC_PROFILE_H
#define USB_DC_PROFILE_H
#include <stdint.h>
/* Optional endpoint resources, supplied before controller initialization.
 * The controller knows no USB classes or storage policy. NULL keeps the
 * legacy layout. The profile must remain valid for the device lifetime. */
#define USB_DC_FIXED_CONFIG  (1U << 0) /* No OS-detection reset shortcut */
#define USB_DC_DMA_STOP      (1U << 1) /* Retire active DMA before reuse */
#define USB_DC_DEFER_ATTACH  (1U << 2) /* Stay disconnected until Usb_Start */
struct usb_dc_profile {
    uint32_t flags;
    uint16_t extra_in, extra_out, no_auto_zlp;
    uint16_t tx_fifo_bytes[16];
    void (*link_result)(int success);
};
void usb_dc_set_profile(const struct usb_dc_profile *profile);
#endif
