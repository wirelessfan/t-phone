/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : virtqueue.c
Description : Virtio descriptor ring management.
History:
***************************************************************************/

#include "virtio_transport.h"

#include <string.h>

static size_t virtqueue_align_up(size_t value, size_t alignment)
{
    return (value + alignment - 1U) & ~(alignment - 1U);
}

static void virtqueue_record_guard(virtqueue *vq, uint32_t *counter, uint16_t desc_idx, uint16_t used_idx)
{
    if (vq == NULL)
    {
        return;
    }

    vq->profile.guard_fail_count++;
    if (counter != NULL)
    {
        (*counter)++;
    }
    vq->profile.last_bad_desc = desc_idx;
    vq->profile.last_bad_used_idx = used_idx;
}

int virtqueue_init(virtqueue *vq,
                   virtio_transport *transport,
                   uint16_t queue_index,
                   uint32_t num,
                   uint32_t ring_align)
{
    size_t desc_size;
    size_t avail_size;
    size_t used_size;
    size_t used_offset;
    size_t total_size;
    uint8_t *mem;
    uint16_t i;

    if ((vq == NULL) || (transport == NULL) || (num == 0U) ||
        ((num & (num - 1U)) != 0U) || (ring_align == 0U))
    {
        return -1;
    }

    desc_size = sizeof(virtq_desc) * num;
    avail_size = sizeof(uint16_t) * (3U + num);
    used_size = sizeof(uint16_t) * 3U + sizeof(virtq_used_elem) * num;
    avail_size = (avail_size + 1U) & ~1U;
    used_size = (used_size + 3U) & ~3U;
    used_offset = virtqueue_align_up(desc_size + avail_size, ring_align);
    total_size = used_offset + used_size;

    mem = (uint8_t *)virtio_transport_alloc(transport, total_size, ring_align);
    if (mem == NULL)
    {
        return -1;
    }

    memset(vq, 0, sizeof(*vq));
    vq->num = num;
    vq->ring_align = ring_align;
    vq->used_offset = (uint32_t)used_offset;
    vq->mem = mem;
    vq->mem_size = total_size;
    vq->transport = transport;
    vq->queue_index = queue_index;
    vq->ring_cacheable = transport->ring_cacheable;
    vq->desc = (virtq_desc *)mem;
    vq->avail = (virtq_avail *)(mem + desc_size);
    vq->used = (virtq_used *)(mem + used_offset);
    vq->free_head = 0U;
    vq->num_free = (uint16_t)num;
    vq->last_used_idx = 0U;
    vq->avail_idx_shadow = 0U;

    for (i = 0U; i < (num - 1U); i++)
    {
        vq->desc[i].next = (uint16_t)(i + 1U);
    }
    vq->desc[num - 1U].next = 0xFFFFU;

    return 0;
}

static void virtqueue_cache_clean(virtqueue *vq)
{
    size_t desc_size;
    size_t avail_size;

    if ((vq == NULL) || (vq->ring_cacheable == 0U))
    {
        return;
    }

    desc_size = sizeof(virtq_desc) * vq->num;
    avail_size = sizeof(uint16_t) * (3U + vq->num);
    avail_size = (avail_size + 1U) & ~1U;
    virtio_cache_clean_range(vq->desc, desc_size + avail_size);
}

void virtqueue_free(virtqueue *vq)
{
    if ((vq != NULL) && (vq->mem != NULL) && (vq->transport != NULL))
    {
        virtio_transport_free(vq->transport, vq->mem);
        memset(vq, 0, sizeof(*vq));
    }
}

uint16_t virtqueue_alloc_desc(virtqueue *vq)
{
    uint16_t desc_idx;

    if ((vq == NULL) || (vq->num_free == 0U))
    {
        return 0xFFFFU;
    }

    desc_idx = vq->free_head;
    if (desc_idx >= vq->num)
    {
        virtqueue_record_guard(vq, &vq->profile.alloc_bad_head_count, desc_idx, vq->last_used_idx);
        return 0xFFFFU;
    }

    vq->free_head = vq->desc[desc_idx].next;
    vq->num_free--;
    vq->profile.alloc_desc_count++;

    return desc_idx;
}

void virtqueue_free_desc(virtqueue *vq, uint16_t desc_idx)
{
    if ((vq == NULL) || (desc_idx >= vq->num))
    {
        virtqueue_record_guard(vq, (vq != NULL) ? &vq->profile.free_bad_desc_count : NULL, desc_idx, 0U);
        return;
    }

    vq->desc[desc_idx].next = vq->free_head;
    vq->free_head = desc_idx;
    vq->num_free++;
    vq->profile.free_desc_count++;
}

int virtqueue_add_buf(virtqueue *vq, uint64_t addr, uint32_t len, uint16_t flags, uint16_t *desc_idx)
{
    uint16_t idx;

    if ((vq == NULL) || (desc_idx == NULL))
    {
        return -1;
    }

    idx = virtqueue_alloc_desc(vq);
    if (idx == 0xFFFFU)
    {
        return -1;
    }

    vq->desc[idx].addr = addr;
    vq->desc[idx].len = len;
    vq->desc[idx].flags = (uint16_t)(flags & ~VIRTQ_DESC_F_NEXT);
    vq->desc[idx].next = 0U;

    vq->profile.add_buf_count++;
    *desc_idx = idx;
    return 0;
}

int virtqueue_add_chain(virtqueue *vq,
                        uint64_t *addrs,
                        uint32_t *lens,
                        uint16_t *flags_arr,
                        uint16_t count,
                        uint16_t *head_idx)
{
    uint16_t desc_idx;
    uint16_t prev_idx = 0xFFFFU;
    uint16_t i;

    if ((vq == NULL) || (addrs == NULL) || (lens == NULL) ||
        (flags_arr == NULL) || (count == 0U) || (head_idx == NULL))
    {
        return -1;
    }

    if (vq->num_free < count)
    {
        return -1;
    }

    *head_idx = 0xFFFFU;

    for (i = 0U; i < count; i++)
    {
        desc_idx = virtqueue_alloc_desc(vq);
        if (desc_idx == 0xFFFFU)
        {
            uint16_t idx = *head_idx;
            while (idx != 0xFFFFU)
            {
                uint16_t next = ((vq->desc[idx].flags & VIRTQ_DESC_F_NEXT) != 0U) ?
                                vq->desc[idx].next : 0xFFFFU;
                virtqueue_free_desc(vq, idx);
                idx = next;
            }
            *head_idx = 0xFFFFU;
            return -1;
        }

        vq->desc[desc_idx].addr = addrs[i];
        vq->desc[desc_idx].len = lens[i];
        vq->desc[desc_idx].flags = flags_arr[i];
        vq->desc[desc_idx].next = 0U;

        if (i == 0U)
        {
            *head_idx = desc_idx;
        }
        else
        {
            vq->desc[prev_idx].flags |= VIRTQ_DESC_F_NEXT;
            vq->desc[prev_idx].next = desc_idx;
        }

        prev_idx = desc_idx;
    }

    vq->profile.add_chain_count++;
    return 0;
}

void virtqueue_push_avail(virtqueue *vq, uint16_t desc_idx)
{
    uint16_t avail_idx;
    uint16_t held;

    if ((vq == NULL) || (vq->avail == NULL) || (desc_idx >= vq->num))
    {
        virtqueue_record_guard(vq, (vq != NULL) ? &vq->profile.push_bad_desc_count : NULL, desc_idx, 0U);
        return;
    }

    avail_idx = (uint16_t)(vq->avail->idx % vq->num);
    vq->avail->ring[avail_idx] = desc_idx;
    __sync_synchronize();
    vq->avail->idx++;
    vq->avail_idx_shadow = vq->avail->idx;
    vq->profile.push_avail_count++;
    /* AP-local indices only: no extra CP shared-memory read/cache operation.
     * Includes used entries waiting for AP reclaim, so CP completion alone
     * cannot hide buffers that the TX ring still owns. Counts chains/packets,
     * not individual descriptors on transports using multi-descriptor chains. */
    held = (uint16_t)(vq->avail_idx_shadow - vq->last_used_idx);
    if (held > vq->profile.held_peak) vq->profile.held_peak = held;
}

void virtqueue_kick(virtqueue *vq)
{
    if ((vq == NULL) || (vq->transport == NULL))
    {
        return;
    }

    virtqueue_cache_clean(vq);
    vq->profile.kick_count++;
    vq->profile.last_kick_avail_idx = vq->avail_idx_shadow;
    /* The avail ring is Normal non-cacheable (weakly ordered) while the
     * transport doorbell is a Device access; without a completion barrier
     * the notify can overtake the idx update and the backend misses this
     * kick. Cached rings used to get this implicitly from the trailing
     * __DSB() of the clean loop; keep it explicit for both ring kinds. */
    __DSB();
    virtio_transport_kick_queue(vq->transport, vq->queue_index);
}

int virtqueue_get_buf(virtqueue *vq, uint32_t *len)
{
    virtq_used_elem *elem;
    uint16_t used_idx;
    uint16_t used_shadow;
    size_t used_size;

    if ((vq == NULL) || (len == NULL))
    {
        return -1;
    }

    used_size = sizeof(uint16_t) * 3U + sizeof(virtq_used_elem) * vq->num;
    used_size = (used_size + 3U) & ~3U;
    if (vq->ring_cacheable != 0U)
    {
        virtio_cache_invalidate_range(vq->used, used_size);
    }

    used_shadow = vq->used->idx;

    if (vq->last_used_idx == used_shadow)
    {
        return -1;
    }

    if ((uint16_t)(used_shadow - vq->last_used_idx) > vq->num)
    {
        virtqueue_record_guard(vq, &vq->profile.used_bad_idx_count, 0xFFFFU, used_shadow);
        return -1;
    }

    used_idx = (uint16_t)(vq->last_used_idx % vq->num);
    elem = &vq->used->ring[used_idx];
    if (elem->id >= vq->num)
    {
        virtqueue_record_guard(vq, &vq->profile.used_bad_id_count, (uint16_t)elem->id, used_shadow);
        return -1;
    }
    *len = elem->len;
    vq->last_used_idx++;
    vq->profile.get_buf_count++;
    vq->profile.last_seen_used_idx = used_shadow;

    return (int)elem->id;
}

void virtqueue_get_profile_snapshot(const virtqueue *vq, virtqueue_profile_snapshot *snapshot)
{
    size_t used_size;
    virtqueue_irq_state_t irq;

    if (snapshot == NULL)
    {
        return;
    }

    memset(snapshot, 0, sizeof(*snapshot));
    if ((vq == NULL) || (vq->used == NULL))
    {
        return;
    }

    used_size = sizeof(uint16_t) * 3U + sizeof(virtq_used_elem) * vq->num;
    used_size = (used_size + 3U) & ~3U;
    if (vq->ring_cacheable != 0U)
    {
        virtio_cache_invalidate_range((void *)vq->used, used_size);
    }

    /* Keep AP indices and peak consistent with task/ISR push and reclaim.
     * Read CP's used idx once to split held into CP-outstanding/AP-pending. */
    irq = virtqueue_lock_irqsave();
    snapshot->state_flags = VIRTQUEUE_PROFILE_F_VALID | VIRTQUEUE_PROFILE_F_SPLIT;
    snapshot->queue_index = vq->queue_index;
    snapshot->queue_size = (uint16_t)vq->num;
    snapshot->free_head = vq->free_head;
    snapshot->num_free = vq->num_free;
    snapshot->avail_idx_shadow = vq->avail_idx_shadow;
    snapshot->used_idx = vq->used->idx;
    snapshot->last_used_idx = vq->last_used_idx;
    snapshot->avail_outstanding = (uint16_t)(snapshot->avail_idx_shadow - snapshot->used_idx);
    snapshot->used_pending = (uint16_t)(snapshot->used_idx - snapshot->last_used_idx);
    snapshot->held_count = (uint16_t)(snapshot->avail_idx_shadow - snapshot->last_used_idx);
    snapshot->held_peak = vq->profile.held_peak;
    snapshot->last_kick_avail_idx = vq->profile.last_kick_avail_idx;
    snapshot->last_seen_used_idx = vq->profile.last_seen_used_idx;
    snapshot->alloc_desc_count = vq->profile.alloc_desc_count;
    snapshot->free_desc_count = vq->profile.free_desc_count;
    snapshot->add_buf_count = vq->profile.add_buf_count;
    snapshot->add_chain_count = vq->profile.add_chain_count;
    snapshot->push_avail_count = vq->profile.push_avail_count;
    snapshot->kick_count = vq->profile.kick_count;
    snapshot->get_buf_count = vq->profile.get_buf_count;
    snapshot->guard_fail_count = vq->profile.guard_fail_count;
    snapshot->alloc_bad_head_count = vq->profile.alloc_bad_head_count;
    snapshot->free_bad_desc_count = vq->profile.free_bad_desc_count;
    snapshot->push_bad_desc_count = vq->profile.push_bad_desc_count;
    snapshot->used_bad_idx_count = vq->profile.used_bad_idx_count;
    snapshot->used_bad_id_count = vq->profile.used_bad_id_count;
    snapshot->last_bad_desc = vq->profile.last_bad_desc;
    snapshot->last_bad_used_idx = vq->profile.last_bad_used_idx;
    virtqueue_unlock_irqrestore(irq);
}
