/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_msc.h
Description : USB mass storage mode transitions.
History:
***************************************************************************/

#ifndef U560_USB_MSC_H
#define U560_USB_MSC_H
#include "usb_wrapper.h"
static inline int usb_msc_can_leave(void) { return 1; }
static inline int usb_msc_begin_leave(void) { return 1; }
static inline void usb_msc_cancel_leave(void) {}
#endif
