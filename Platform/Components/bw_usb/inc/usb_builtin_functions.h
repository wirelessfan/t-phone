/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_builtin_functions.h
Description : Built-in USB device function registration.
History:
***************************************************************************/

#ifndef USB_BUILTIN_FUNCTIONS_H
#define USB_BUILTIN_FUNCTIONS_H
#include "usb_function.h"
int usb_builtin_functions_register(void);
int usb_serial_setup(struct Usb_DevData *, SetupPacket *);
int usb_network_setup(struct Usb_DevData *, SetupPacket *);
void usb_at_reset(int from_isr);
int usb_at_configure(u8 value);
int usb_diag_setup(struct Usb_DevData *, SetupPacket *);
int usb_diag_configure(u8 value);
int usb_trace_configure(u8 value);
int usb_network_configure(u8 value);
void usb_network_reset(int from_isr);
#endif
