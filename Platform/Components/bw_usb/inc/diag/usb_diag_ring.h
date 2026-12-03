/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_diag_ring.h
Description : Ring buffer for USB diagnostic records.
History:
***************************************************************************/

#ifndef U560_USB_DIAG_RING_H
#define U560_USB_DIAG_RING_H

#include <stddef.h>
#include <stdint.h>

#include "ap_diag/pagebuf.h"

#ifdef __cplusplus
extern "C" {
#endif

#define USB_DIAG_RING_SIZE            8192U
#define USB_DIAG_RING_FLUSH_THRESHOLD 2048U
#define USB_DIAG_RING_FLUSH_MAX       4096U

typedef struct
{
    uint32_t drop_count;
    uint16_t object;
    uint16_t schema;
    uint16_t frame_flags;
    ap_diag_pagebuf_t *pagebuf;
} usb_diag_ring_t;

void usb_diag_ring_init(usb_diag_ring_t *ring,
                        uint8_t *storage,
                        uint32_t size,
                        uint16_t object,
                        uint16_t schema,
                        uint16_t frame_flags);
int usb_diag_ring_write_tlv(usb_diag_ring_t *ring,
                            uint16_t tag,
                            const void *value,
                            uint16_t len);
uint32_t usb_diag_ring_flush(usb_diag_ring_t *ring);
void usb_diag_ring_request_flush(usb_diag_ring_t *ring);
usb_diag_ring_t *usb_diag_ring_peek_task_timing(void);
void usb_diag_ring_consume_task_timing(void);

void usb_diag_ring_service_all(void);
int usb_diag_ring_has_pending(void);
void usb_diag_ring_init_all(void);
usb_diag_ring_t *usb_diag_ring_task_timing(void);

#ifdef __cplusplus
}
#endif

#endif /* U560_USB_DIAG_RING_H */
