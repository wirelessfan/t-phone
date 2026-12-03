/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_function.h
Description : USB device function registration and control transfers.
History:
***************************************************************************/

#ifndef USB_FUNCTION_H
#define USB_FUNCTION_H
#include "usb_wrapper.h"
/* Registration is boot-only, before IRQ enable. Endpoint completion uses
 * the existing SetEpHandler dispatch table; no second DMA path is needed. */
struct usb_function {
    const u8 *descriptor;
    u16 descriptor_length;
    u8 interfaces;
    int (*init)(void);
    int (*setup)(struct Usb_DevData *, SetupPacket *);
    int (*configure)(u8);
    void (*reset)(int from_isr);
    int (*ready)(void);              /* Optional pre-attach preparation */
};
int usb_function_register(const struct usb_function *function);
struct Usb_DevData *usb_function_device(void);
u8 *usb_function_control_buffer(void);
void usb_function_control_reply(struct Usb_DevData *dev, u32 length);
int usb_function_init(void);
int usb_function_ready(void);
int usb_function_active(void);
int usb_function_setup(struct Usb_DevData *dev, SetupPacket *setup);
int usb_function_configure(u8 value);
void usb_function_reset(int from_isr);
unsigned usb_function_epoch(void);
u32 usb_function_descriptor(u8 *buffer, u32 length, u32 capacity);
/* Product composition / startup policy. */
int usb_composite_prepare(void);
int usb_composite_start(void);
#endif
