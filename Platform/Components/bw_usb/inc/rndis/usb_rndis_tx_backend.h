/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_rndis_tx_backend.h
Description : RNDIS transmit buffer and transfer operations.
History:
***************************************************************************/

#ifndef USB_RNDIS_TX_BACKEND_H
#define USB_RNDIS_TX_BACKEND_H

#include <stdint.h>

/* Experimental: retain a partial task-owned tail while earlier DMA runs.
 * The verification branch enables this through CMake; OFF keeps early seal. */
#ifndef U560_USB_RNDIS_TX_LATE_SEAL_ENABLE
#define U560_USB_RNDIS_TX_LATE_SEAL_ENABLE 0
#endif
#if (U560_USB_RNDIS_TX_LATE_SEAL_ENABLE != 0) && (U560_USB_RNDIS_TX_LATE_SEAL_ENABLE != 1)
#error "U560_USB_RNDIS_TX_LATE_SEAL_ENABLE must be 0 or 1"
#endif

/* Backends share byte budgets and slot ownership. SG additionally requires
 * DCD descriptor DMA and keeps source frames alive until completion/stop. */
#ifndef U560_USB_RNDIS_TX_SG_ENABLE
#define U560_USB_RNDIS_TX_SG_ENABLE 0
#endif
#if (U560_USB_RNDIS_TX_SG_ENABLE != 0) && (U560_USB_RNDIS_TX_SG_ENABLE != 1)
#error "U560_USB_RNDIS_TX_SG_ENABLE must be 0 or 1"
#endif

/* Legacy non-SG backend is no longer maintained. */
#define USB_RNDIS_TX_COPY_TRANSFER_BYTES (8U * 1024U)
#define USB_RNDIS_TX_SG_TRANSFER_BYTES   (16U * 1024U)
#if U560_USB_RNDIS_TX_SG_ENABLE
#define USB_RNDIS_TX_LOCAL_TRANSFER_BYTES USB_RNDIS_TX_SG_TRANSFER_BYTES
#define USB_RNDIS_TX_TOPRAM_COPY_SLOTS 0U
#define USB_RNDIS_TX_EXTEND_COPY_SLOTS 0U
#else
#define USB_RNDIS_TX_LOCAL_TRANSFER_BYTES USB_RNDIS_TX_COPY_TRANSFER_BYTES
#define USB_RNDIS_TX_TOPRAM_COPY_SLOTS 2U
#define USB_RNDIS_TX_EXTEND_COPY_SLOTS 2U
#endif

/* Zero means INIT has not supplied a usable budget; never assume that the
 * host accepts our local capacity. The bound includes the short-packet byte. */
static inline uint32_t usb_rndis_tx_transfer_budget(uint32_t host_bytes)
{
    return host_bytes < USB_RNDIS_TX_LOCAL_TRANSFER_BYTES ?
           host_bytes : USB_RNDIS_TX_LOCAL_TRANSFER_BYTES;
}

#if U560_USB_RNDIS_TX_SG_ENABLE
#ifndef U560_USB_RNDIS_TX_SG_DESC_COUNT
#define U560_USB_RNDIS_TX_SG_DESC_COUNT 64
#endif
#if U560_USB_RNDIS_TX_SG_DESC_COUNT < 32 || U560_USB_RNDIS_TX_SG_DESC_COUNT > 128
#error "SG requests require 32..128 descriptors"
#endif
struct usb_rndis_tx_slot;
struct uni_netbuf;

/* Per-frame links/owner/header/pad live INSIDE the netbuf's 128-byte transport
 * headroom, not in another segment/owner pool. The cookie remains untouched. */
typedef struct {
    struct uni_netbuf *head, *tail;
    void *request;
    uint32_t segment_count;
} usb_rndis_tx_sg_chain;

typedef struct {
    struct usb_rndis_tx_slot *head, *tail;
} usb_rndis_tx_sg_list;

int usb_rndis_tx_sg_begin(struct usb_rndis_tx_slot *slot, unsigned index);
/* Success consumes owner. Full/invalid leaves it with the caller (carry).
 * Non-pool, unaligned or already-claimed storage uses one-frame fallback copy. */
int usb_rndis_tx_sg_append(struct usb_rndis_tx_slot *slot, const uint8_t *payload,
                         uint32_t length, void *owner, void (*release)(void *));
int usb_rndis_tx_sg_seal(struct usb_rndis_tx_slot *slot);
int usb_rndis_tx_sg_submit(void *device, const struct usb_rndis_tx_slot *slot);
void usb_rndis_tx_sg_retire(struct usb_rndis_tx_slot *slot);
#endif

#endif
