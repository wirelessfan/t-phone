/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_rndis_tx_pipeline.h
Description : RNDIS transmit queue management.
History:
***************************************************************************/

#ifndef USB_RNDIS_TX_PIPELINE_H
#define USB_RNDIS_TX_PIPELINE_H

#include <stdint.h>
#include "usb_rndis_tx_backend.h"

#define USB_RNDIS_TX_SLOT_COUNT 4U
#if !U560_USB_RNDIS_TX_SG_ENABLE
typedef char usb_rndis_tx_copy_slots_match_pipeline[
    USB_RNDIS_TX_TOPRAM_COPY_SLOTS + USB_RNDIS_TX_EXTEND_COPY_SLOTS ==
    USB_RNDIS_TX_SLOT_COUNT ? 1 : -1];
#endif

typedef enum {
    USB_TX_FREE, USB_TX_FILLING, USB_TX_READY, USB_TX_ACTIVE,
    USB_TX_DONE, USB_TX_FAILED, USB_TX_ABORTED, USB_TX_QUARANTINED
} usb_rndis_tx_slot_state;

typedef struct usb_rndis_tx_slot {
#if U560_USB_RNDIS_TX_SG_ENABLE
    struct usb_rndis_tx_slot *next;
    usb_rndis_tx_sg_chain sg;
#else
    uint8_t *buffer;
#endif
    uint32_t length;
    uint32_t packet_count;
    uint32_t payload_bytes;
    uint32_t last_offset;
    uint32_t send_len;
    uint32_t transfer_limit;
    uint32_t epoch;
    uint32_t submitted_at;
    usb_rndis_tx_slot_state state;
    /* The next input frame hit the byte/descriptor limit and is in carry. */
    uint8_t full;
} usb_rndis_tx_slot;

typedef struct {
    usb_rndis_tx_slot slots[USB_RNDIS_TX_SLOT_COUNT];
#if U560_USB_RNDIS_TX_SG_ENABLE
    usb_rndis_tx_sg_list fill;
    usb_rndis_tx_sg_list ready;
#else
    uint8_t ready[USB_RNDIS_TX_SLOT_COUNT];
    uint32_t head;
#endif
    uint32_t count;
    uint32_t epoch;
    int active;
    uint8_t halted;
} usb_rndis_tx_pipeline;

typedef int (*usb_rndis_tx_submit_fn)(void *, const usb_rndis_tx_slot *);

/* Caller serializes every operation with the same USB-IRQ-safe lock, including
 * the synchronous, bounded submit callback. Payload construction alone is
 * outside the lock; FILLING slots remain owned by that task across a reset. */
#if U560_USB_RNDIS_TX_SG_ENABLE
/* SG nodes own segment/owner lists instead of payload backing buffers. */
void usb_rndis_tx_pipeline_init(usb_rndis_tx_pipeline *p);
#else
void usb_rndis_tx_pipeline_init(usb_rndis_tx_pipeline *p, uint8_t *const *buffers);
#endif
int usb_rndis_tx_pipeline_acquire(usb_rndis_tx_pipeline *p);
int usb_rndis_tx_pipeline_publish(usb_rndis_tx_pipeline *p, unsigned index);
int usb_rndis_tx_pipeline_kick(usb_rndis_tx_pipeline *p, uint32_t now,
                              usb_rndis_tx_submit_fn submit, void *arg);
int usb_rndis_tx_pipeline_complete(usb_rndis_tx_pipeline *p,
                                  uint32_t requested, uint32_t actual);
int usb_rndis_tx_pipeline_timeout(usb_rndis_tx_pipeline *p, uint32_t now,
                                 uint32_t timeout);
void usb_rndis_tx_pipeline_pause(usb_rndis_tx_pipeline *p);
/* Only after a successful hardware stop/reset; never on a timeout alone.
 * Also the sole release path for a lifecycle pause. */
void usb_rndis_tx_pipeline_stopped(usb_rndis_tx_pipeline *p);
void usb_rndis_tx_pipeline_recycle(usb_rndis_tx_pipeline *p, unsigned index);

#endif
