/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : cherry_msc_port.h
Description : CherryUSB mass storage class adapter.
History:
***************************************************************************/

#ifndef U560_CHERRY_MSC_PORT_H
#define U560_CHERRY_MSC_PORT_H
#include <stdint.h>
#include <stdbool.h>
/* Private compatibility ABI for the pinned CherryUSB MSC translation unit. */
struct usb_setup_packet {
    uint8_t bmRequestType, bRequest;
    uint16_t wValue, wIndex, wLength;
} __attribute__((packed));
typedef int (*cherry_request_fn)(uint8_t, struct usb_setup_packet *, uint8_t **, uint32_t *);
struct usbd_interface {
    cherry_request_fn class_interface_handler, class_endpoint_handler, vendor_handler;
    void (*notify_handler)(uint8_t, uint8_t, void *);
};
struct usbd_endpoint { uint8_t ep_addr; void (*ep_cb)(uint8_t, uint8_t, uint32_t); };
enum { CHERRY_INIT, CHERRY_DEINIT, CHERRY_RESET, CHERRY_CONFIGURED };
struct usbd_interface *usbd_msc_init_intf(uint8_t, struct usbd_interface *, uint8_t, uint8_t);
bool usbd_msc_get_popup(uint8_t);
void usbd_msc_clear_halt(uint8_t, uint8_t);
void usbd_msc_get_cap(uint8_t, uint8_t, uint32_t *, uint32_t *);
int usbd_msc_sector_read(uint8_t, uint8_t, uint32_t, uint8_t *, uint32_t);
int usbd_msc_sector_write(uint8_t, uint8_t, uint32_t, uint8_t *, uint32_t);
void cherry_add_endpoint(uint8_t, struct usbd_endpoint *);
int cherry_start_read(uint8_t, uint8_t, uint8_t *, uint32_t);
int cherry_start_write(uint8_t, uint8_t, const uint8_t *, uint32_t);
int cherry_set_stall(uint8_t, uint8_t);
uint32_t cherry_media_status(uint8_t);
#endif
