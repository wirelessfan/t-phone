/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_rndis_tx_pipeline.c
Description : RNDIS transmit queue management.
History:
***************************************************************************/

#include "usb_rndis_tx_pipeline.h"
#include <string.h>

#if U560_USB_RNDIS_TX_SG_ENABLE
static void list_add(usb_rndis_tx_sg_list *list, usb_rndis_tx_slot *slot)
{
    slot->next = NULL;
    if (list->tail) list->tail->next = slot;
    else list->head = slot;
    list->tail = slot;
}

static void list_remove(usb_rndis_tx_sg_list *list, usb_rndis_tx_slot *slot)
{
    usb_rndis_tx_slot *prev = NULL, *node = list->head;
    while (node && node != slot) { prev = node; node = node->next; }
    if (!node) return;
    if (prev) prev->next = node->next;
    else list->head = node->next;
    if (list->tail == node) list->tail = prev;
    node->next = NULL;
}

void usb_rndis_tx_pipeline_init(usb_rndis_tx_pipeline *p)
#else
void usb_rndis_tx_pipeline_init(usb_rndis_tx_pipeline *p, uint8_t *const *buffers)
#endif
{
#if !U560_USB_RNDIS_TX_SG_ENABLE
    unsigned i;
#endif
    memset(p, 0, sizeof(*p));
    p->active = -1;
    p->epoch = 1U;
#if !U560_USB_RNDIS_TX_SG_ENABLE
    for (i = 0U; i < USB_RNDIS_TX_SLOT_COUNT; ++i) p->slots[i].buffer = buffers[i];
#endif
}

void usb_rndis_tx_pipeline_recycle(usb_rndis_tx_pipeline *p, unsigned index)
{
    usb_rndis_tx_slot *s = &p->slots[index];
#if !U560_USB_RNDIS_TX_SG_ENABLE
    uint8_t *buffer = s->buffer;
#endif
    if ((s->state == USB_TX_ACTIVE) || (s->state == USB_TX_READY) ||
        (s->state == USB_TX_QUARANTINED)) return;
#if U560_USB_RNDIS_TX_SG_ENABLE
    /* The task must retire source owners BEFORE making this slot FREE. */
    if (s->sg.head) return;
    list_remove(&p->fill, s);
#endif
    memset(s, 0, sizeof(*s));
#if !U560_USB_RNDIS_TX_SG_ENABLE
    s->buffer = buffer;
#endif
}

int usb_rndis_tx_pipeline_acquire(usb_rndis_tx_pipeline *p)
{
    unsigned i;
    if (p->halted) return -1;
    /* TOPRAM slots first; HyperRAM is the overflow reserve. */
    for (i = 0U; i < USB_RNDIS_TX_SLOT_COUNT; ++i) {
        if (p->slots[i].state == USB_TX_FREE) {
            p->slots[i].state = USB_TX_FILLING;
            p->slots[i].epoch = p->epoch;
#if U560_USB_RNDIS_TX_SG_ENABLE
            list_add(&p->fill, &p->slots[i]);
#endif
            return (int)i;
        }
    }
    return -1;
}

int usb_rndis_tx_pipeline_publish(usb_rndis_tx_pipeline *p, unsigned index)
{
    usb_rndis_tx_slot *s = &p->slots[index];
    if ((s->state != USB_TX_FILLING) || (s->epoch != p->epoch) || p->halted ||
        !s->packet_count || !s->send_len || p->count == USB_RNDIS_TX_SLOT_COUNT) return -1;
    s->state = USB_TX_READY;
#if U560_USB_RNDIS_TX_SG_ENABLE
    list_remove(&p->fill, s);
    list_add(&p->ready, s);
#else
    p->ready[(p->head + p->count) % USB_RNDIS_TX_SLOT_COUNT] = (uint8_t)index;
#endif
    ++p->count;
    return 0;
}

int usb_rndis_tx_pipeline_kick(usb_rndis_tx_pipeline *p, uint32_t now,
                              usb_rndis_tx_submit_fn submit, void *arg)
{
    unsigned index;
    usb_rndis_tx_slot *s;
    if (p->halted || p->active >= 0 || !p->count) return 0;
#if U560_USB_RNDIS_TX_SG_ENABLE
    s = p->ready.head;
    index = (unsigned)(s - p->slots);
    list_remove(&p->ready, s);
#else
    index = p->ready[p->head];
    p->head = (p->head + 1U) % USB_RNDIS_TX_SLOT_COUNT;
#endif
    --p->count;
    s = &p->slots[index];
    p->active = (int)index;
    s->submitted_at = now;
    s->state = USB_TX_ACTIVE;
    if (submit(arg, s) != 0) {
        /* Backend guarantees a failed submit did not arm this buffer. Stop
         * retrying in IRQ context; the task handles this terminal result. */
        p->active = -1;
        s->state = USB_TX_FAILED;
        return -1;
    }
    return 1;
}

int usb_rndis_tx_pipeline_complete(usb_rndis_tx_pipeline *p,
                                  uint32_t requested, uint32_t actual)
{
    int index = p->active;
    usb_rndis_tx_slot *s;
    if (index < 0) return -1;
    s = &p->slots[index];
    if ((requested != s->send_len) || actual > requested) return -1;
    s->state = actual == requested ? USB_TX_DONE : USB_TX_FAILED;
    p->active = -1;
    /* A late completion releases quarantine, but never a lifecycle pause. */
    if (p->halted == 1U) p->halted = 0U;
    return index;
}

int usb_rndis_tx_pipeline_timeout(usb_rndis_tx_pipeline *p, uint32_t now,
                                 uint32_t timeout)
{
    usb_rndis_tx_slot *s;
    if (p->active < 0 || p->halted) return 0;
    s = &p->slots[p->active];
    if ((uint32_t)(now - s->submitted_at) < timeout) return 0;
    s->state = USB_TX_QUARANTINED;
    p->halted = 1U;
    return 1;
}

void usb_rndis_tx_pipeline_pause(usb_rndis_tx_pipeline *p)
{
    /* 2 distinguishes a lifecycle pause from a watchdog quarantine. The pause is
     * always released by usb_rndis_tx_pipeline_stopped(): SET_CONFIGURATION runs
     * configure(0) before configure(1), and configure(0) reaches the RNDIS reset
     * that issues the confirmed stop. If an endpoint fails to stop, the DCD is
     * faulted instead and submission is blocked before the pause could matter. */
    p->halted = 2U;
}

void usb_rndis_tx_pipeline_stopped(usb_rndis_tx_pipeline *p)
{
    unsigned i;
    ++p->epoch;
#if U560_USB_RNDIS_TX_SG_ENABLE
    /* Clear READY links without disturbing the task-owned FILLING list. */
    while (p->ready.head) list_remove(&p->ready, p->ready.head);
#else
    p->head = 0U;
#endif
    p->count = 0U;
    p->active = -1;
    p->halted = 0U;
    for (i = 0U; i < USB_RNDIS_TX_SLOT_COUNT; ++i) {
        usb_rndis_tx_slot *s = &p->slots[i];
        if (s->state == USB_TX_READY || s->state == USB_TX_ACTIVE ||
            s->state == USB_TX_QUARANTINED) s->state = USB_TX_ABORTED;
        /* FILLING keeps its old epoch and task ownership until publish fails. */
    }
}
