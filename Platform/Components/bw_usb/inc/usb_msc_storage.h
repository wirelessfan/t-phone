/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_msc_storage.h
Description : Storage callbacks for the USB mass storage device.
History:
***************************************************************************/

#ifndef USB_MSC_STORAGE_H
#define USB_MSC_STORAGE_H
#include <stdint.h>
/* Single removable LUN. All storage callbacks execute in the MSC worker,
 * except present(), which must also be safe from task critical sections.
 * read/write lengths are bytes, as in CherryUSB usbd_msc_sector_read/write. */
struct usb_msc_storage {
    int (*present)(void);
    int (*prepare)(void);
    void (*get_cap)(uint32_t *blocks, uint32_t *block_size);
    int (*read)(uint32_t sector, uint8_t *buffer, uint32_t length);
    int (*write)(uint32_t sector, const uint8_t *buffer, uint32_t length);
    unsigned (*serial)(uint8_t *buffer, unsigned capacity);
};
void usb_msc_bind(const struct usb_msc_storage *storage, unsigned in_ep,
                  unsigned out_ep, unsigned interface);
#endif
