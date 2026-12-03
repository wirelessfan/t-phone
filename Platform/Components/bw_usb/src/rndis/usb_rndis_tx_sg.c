/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_rndis_tx_sg.c
Description : Scatter-gather transmit buffers for USB RNDIS.
History:
***************************************************************************/

#include "usb_rndis_tx_pipeline.h"
#if U560_USB_RNDIS_TX_SG_ENABLE
#include <stddef.h>
#include <string.h>
#include "uni_netbuf.h"
#include "rndis_protocol.h"
#include "usb_rndis_core.h"
#include "usb_ch9.h"
#include "usb_wrapper.h"
#include "bsp_cache.h"
#include "FreeRTOS.h"
#include "task.h"

/* This overlay is private to USB between append and task retirement. Never
 * overwrite the RX custom-pbuf cookie or a live transport packet header. */
typedef struct {
    uni_netbuf *next;
    void *owner;
    void (*release)(void *);
    uint32_t payload_length;
    rndis_data_packet_t header;
    uint8_t pad[8];
} usb_tx_node;
typedef char usb_tx_node_fits_headroom[sizeof(usb_tx_node) <= UNI_NETBUF_FRONT_PAD ? 1 : -1];
typedef char usb_tx_pad_is_dma_aligned[offsetof(usb_tx_node, pad) % 4U == 0U ? 1 : -1];
typedef char usb_tx_descriptor_is_eight_bytes[sizeof(usb_xfer_desc_t) == 8U ? 1 : -1];

/* Per-frame metadata has no separate allocation. Only hardware descriptor
 * slabs remain separate: the engine requires a physically contiguous table. */
typedef struct {
    usb_xfer_desc_t desc[U560_USB_RNDIS_TX_SG_DESC_COUNT];
} __attribute__((aligned(64))) usb_tx_desc_slab;
static usb_tx_desc_slab tx_desc[USB_RNDIS_TX_SLOT_COUNT]
    __attribute__((section(".usb_sg_desc.tx"), aligned(64)));
static usbd_sg_request tx_request[USB_RNDIS_TX_SLOT_COUNT];

static usb_tx_node *node_of(uni_netbuf *nb) { return (usb_tx_node *)nb->storage; }
static void release_netbuf(void *owner) { uni_netbuf_release((uni_netbuf *)owner); }

/* flags is allocator-owned software metadata, not the cookie or DMA body.
 * The claim prevents a duplicate pbuf enqueue from overwriting ACTIVE state.
 * The overlay must fit in the headroom the allocator actually reserved for
 * this netbuf (data_offset), not the nominal UNI_NETBUF_FRONT_PAD budget. */
static int claim(uni_netbuf *nb, const uint8_t *payload, uint32_t length)
{
    int ok = 0;
    uintptr_t prefix;
    if (!nb || (uintptr_t)payload > (uintptr_t)nb->storage + nb->storage_len ||
        length > (uintptr_t)nb->storage + nb->storage_len - (uintptr_t)payload ||
        ((uintptr_t)payload & 3U) || ((uintptr_t)nb->storage & 7U)) return 0;
    prefix = (uintptr_t)payload - (uintptr_t)nb->storage;
    if (prefix > nb->storage_len) return 0;
    /* storage[0..sizeof(usb_tx_node)) becomes the overlay, so both the
     * reserved headroom and the payload offset must clear it. */
    if ((nb->data_offset < sizeof(usb_tx_node)) ||
        (prefix < sizeof(usb_tx_node))) return 0;
    taskENTER_CRITICAL();
    if (nb->refs && !(nb->flags & UNI_NETBUF_F_TX_HEADROOM_HELD)) {
        nb->flags |= UNI_NETBUF_F_TX_HEADROOM_HELD;
        ok = 1;
    }
    taskEXIT_CRITICAL();
    return ok;
}

static void descriptor(usbd_sg_request *req, const void *data, uint32_t length)
{
    usb_xfer_desc_t *d = &req->descs[req->count++];
    d->ctrl.ctrl32 = 0U;
    d->buf_ptr = (uintptr_t)data;
    d->ctrl.in.xfer_size = length;
}

int usb_rndis_tx_sg_begin(usb_rndis_tx_slot *slot, unsigned index)
{
    usbd_sg_request *req;
    if (index >= USB_RNDIS_TX_SLOT_COUNT || slot->sg.head) return -1;
    req = &tx_request[index];
    memset(req, 0, sizeof(*req));
    req->descs = tx_desc[index].desc;
    req->cookie = slot;
    slot->sg.request = req;
    return 0;
}

int usb_rndis_tx_sg_append(usb_rndis_tx_slot *slot, const uint8_t *payload,
                         uint32_t length, void *owner, void (*release)(void *))
{
    uint32_t offset = (slot->length + 7U) & ~7U;
    uint32_t msg = sizeof(rndis_data_packet_t) + length;
    uint32_t pad = offset - slot->length;
    usbd_sg_request *req = slot->sg.request;
    uni_netbuf *nb;
    usb_tx_node *node;
    if (!req || !payload || !owner || !release || length < 14U ||
        length > RNDIS_MAX_ETH_FRAME_SIZE) return -1;
    /* Reserve termination descriptor/byte. Capacity failure consumes nothing. */
    if (slot->transfer_limit <= 1U || offset >= slot->transfer_limit ||
        msg > slot->transfer_limit - 1U - offset ||
        req->count + 2U + (pad != 0U) + 1U > U560_USB_RNDIS_TX_SG_DESC_COUNT) return 0;
    nb = uni_netbuf_from_packet(uni_netbuf_desc_from_data((uint8_t *)payload));
    if (!claim(nb, payload, length)) {
        uni_packet_info_t *pkt = uni_netbuf_packet_alloc_ex(NULL, length,
            UNI_NETBUF_F_DEVICE_VISIBLE | UNI_NETBUF_F_PREFER_NORMAL,
            UNI_NETBUF_CLASS_FAST_FORWARD);
        if (!pkt) return -1;
        nb = uni_netbuf_from_packet(pkt);
        uni_netbuf_cpu_read_range_len(payload, length);
        memcpy(pkt->data_ptr, payload, length);
        uni_netbuf_note_tx_fallback_copy(length);
        if (!claim(nb, pkt->data_ptr, length)) { uni_netbuf_release(nb); return -1; }
        /* Source is released only after its replacement is fully owned. */
        release(owner);
        owner = nb;
        release = release_netbuf;
        payload = pkt->data_ptr;
    }
    uni_netbuf_cpu_write_range_len(nb->storage, sizeof(usb_tx_node));
    node = node_of(nb);
    memset(node, 0, sizeof(*node));
    node->owner = owner;
    node->release = release;
    node->payload_length = length;
    node->header.MessageType = REMOTE_NDIS_PACKET_MSG;
    node->header.MessageLength = msg;
    node->header.DataOffset = sizeof(rndis_data_packet_t) - 8U;
    node->header.DataLength = length;
    if (slot->sg.tail) {
        usb_tx_node *previous = node_of(slot->sg.tail);
        previous->next = nb;
        previous->header.MessageLength += pad;
        if (pad) descriptor(req, previous->pad, pad);
    } else slot->sg.head = nb;
    descriptor(req, &node->header, sizeof(node->header));
    descriptor(req, payload, length);
    /* Payload is immutable; prefix-aware clean avoids touching CP's clean body.
     * Header/pad clean is deferred until seal since append updates last header. */
    if (!uni_netbuf_dma_clean_range(payload, length))
        bsp_dcache_clean_range((uintptr_t)payload, length);
    slot->sg.tail = nb;
    slot->sg.segment_count = req->count;
    slot->length = offset + msg;
    slot->payload_bytes += length;
    slot->packet_count++;
    return 1;
}

int usb_rndis_tx_sg_seal(usb_rndis_tx_slot *slot)
{
    usbd_sg_request *req = slot->sg.request;
    uni_netbuf *nb;
    uint32_t length = slot->length;
    if (!req || !slot->packet_count || !length || !req->count ||
        length >= slot->transfer_limit ||
        length >= usb_rndis_tx_transfer_budget(rndis_get_host_max_transfer())) return -1;
    if ((length & 511U) == 0U) {
        if (req->count == U560_USB_RNDIS_TX_SG_DESC_COUNT) return -1;
        descriptor(req, node_of(slot->sg.tail)->pad, 1U);
        ++length;
    }
    for (nb = slot->sg.head; nb; nb = node_of(nb)->next) {
        if (!uni_netbuf_is_uncached(nb))
            bsp_dcache_clean_range((uintptr_t)nb->storage, sizeof(usb_tx_node));
    }
    req->length = slot->send_len = length;
    slot->sg.segment_count = req->count;
    /* Tail descriptor: L ends the chain, IOC raises one completion for the
     * whole stream, SP marks the short packet that ends it. Both reference
     * SG writers (the legacy append path and the adapted branch) set SP here;
     * leaving it clear would let the engine wait for a full MPS on the tail
     * segment even though the explicit termination byte already made the
     * aggregate a non-multiple of 512. */
    req->descs[req->count - 1U].ctrl.in.l = 1U;
    req->descs[req->count - 1U].ctrl.in.ioc = 1U;
    req->descs[req->count - 1U].ctrl.in.sp = 1U;
    /* Explicit termination byte preserves the proven buffer-DMA wire format;
     * do not depend on unverified automatic-ZLP semantics for aggregation. */
    __asm volatile("dsb sy" : : : "memory");
    return 0;
}

int usb_rndis_tx_sg_submit(void *device, const usb_rndis_tx_slot *slot)
{
    const usbd_sg_request *request = slot->sg.request;
    if (!request || request->cookie != slot || request->length != slot->send_len) return -1;
    return EpBufferSubmitSg(device, USB_RNDIS_IN_EP, request);
}

void usb_rndis_tx_sg_retire(usb_rndis_tx_slot *slot)
{
    uni_netbuf *nb = slot->sg.head;
    /* Task only, after DONE/FAILED/unarmed or confirmed stopped. */
    while (nb) {
        usb_tx_node *node = node_of(nb);
        uni_netbuf *next = node->next;
        void *owner = node->owner;
        void (*release)(void *) = node->release;
        taskENTER_CRITICAL();
        nb->flags &= ~UNI_NETBUF_F_TX_HEADROOM_HELD;
        taskEXIT_CRITICAL();
        release(owner);
        nb = next;
    }
    memset(&slot->sg, 0, sizeof(slot->sg));
}
#endif
