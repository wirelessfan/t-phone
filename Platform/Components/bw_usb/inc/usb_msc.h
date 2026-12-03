/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_msc.h
Description : USB mass storage mode transitions.
History:
***************************************************************************/

#ifndef U560_USB_MSC_H
#define U560_USB_MSC_H
#include "usb_wrapper.h"
#if defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1 && defined(ENABLE_U560_USB) && ENABLE_U560_USB == 1
u8 usb_msc_interface(void);
int usb_msc_configure(u8 value);
int usb_msc_init(void);
int usb_msc_media_initialized(void);
int usb_msc_can_leave(void);
int usb_msc_begin_leave(void);
void usb_msc_cancel_leave(void);
void usb_msc_bus_reset(void); /* ISR: invalidate pending work before controller reset */
void usb_msc_disconnect(int from_isr);
int usb_msc_setup(struct Usb_DevData *dev, SetupPacket *setup);
#else
static inline int usb_msc_can_leave(void) { return 1; }
static inline int usb_msc_begin_leave(void) { return 1; }
static inline void usb_msc_cancel_leave(void) {}
#endif
#endif
