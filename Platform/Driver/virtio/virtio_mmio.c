/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : virtio_mmio.c
Description : Memory-mapped virtio transport.
History:
***************************************************************************/

#include "virtio_mmio.h"

#include <string.h>

#include "FreeRTOS.h"
#include "virtio_debug.h"

static uintptr_t g_virtio_mmio_base = 0U;

typedef struct
{
    void *raw;
} virtio_mmio_alloc_hdr;

static void *virtio_mmio_alloc(virtio_transport *transport, size_t size, size_t align)
{
    uintptr_t raw_addr;
    uintptr_t aligned_addr;
    void *raw;
    virtio_mmio_alloc_hdr *hdr;

    (void)transport;

    if (align < sizeof(void *))
    {
        align = sizeof(void *);
    }

    raw = pvPortMalloc(size + align + sizeof(*hdr));
    if (raw == NULL)
    {
        return NULL;
    }

    raw_addr = (uintptr_t)raw + sizeof(*hdr);
    aligned_addr = (raw_addr + (align - 1U)) & ~(uintptr_t)(align - 1U);
    hdr = (virtio_mmio_alloc_hdr *)(aligned_addr - sizeof(*hdr));
    hdr->raw = raw;
    memset((void *)aligned_addr, 0, size);
    return (void *)aligned_addr;
}

static void virtio_mmio_free(virtio_transport *transport, void *ptr)
{
    virtio_mmio_alloc_hdr *hdr;

    (void)transport;

    if (ptr == NULL)
    {
        return;
    }

    hdr = (virtio_mmio_alloc_hdr *)((uintptr_t)ptr - sizeof(*hdr));
    vPortFree(hdr->raw);
}

static uint64_t virtio_mmio_device_addr(virtio_transport *transport, void *ptr)
{
    (void)transport;
    return (uint64_t)(uintptr_t)ptr;
}

static uint32_t virtio_mmio_read_device_features(virtio_transport *transport, uint32_t selector)
{
    virtio_mmio_write32(transport->base, VIRTIO_MMIO_DEVICE_FEATURES_SEL, selector);
    return virtio_mmio_read32(transport->base, VIRTIO_MMIO_DEVICE_FEATURES);
}

static void virtio_mmio_write_driver_features(virtio_transport *transport,
                                              uint32_t selector,
                                              uint32_t value)
{
    virtio_mmio_write32(transport->base, VIRTIO_MMIO_DRIVER_FEATURES_SEL, selector);
    virtio_mmio_write32(transport->base, VIRTIO_MMIO_DRIVER_FEATURES, value);
}

static uint32_t virtio_mmio_get_status(virtio_transport *transport)
{
    return virtio_mmio_read32(transport->base, VIRTIO_MMIO_STATUS);
}

static void virtio_mmio_set_status(virtio_transport *transport, uint32_t status)
{
    virtio_mmio_write32(transport->base, VIRTIO_MMIO_STATUS, status);
    transport->status_shadow = status;
}

static void virtio_mmio_read_config(virtio_transport *transport, uint32_t offset, void *dst, size_t len)
{
    uint8_t *out = (uint8_t *)dst;
    size_t i;

    for (i = 0; i < len; i++)
    {
        out[i] = virtio_mmio_read8(transport->base, VIRTIO_MMIO_CONFIG_OFFSET + offset + (uint32_t)i);
    }
}

static int virtio_mmio_setup_queue(virtio_transport *transport, uint32_t queue_idx, virtqueue *vq)
{
    uint32_t queue_num_max;
    uint64_t desc_addr;
    uint64_t avail_addr;
    uint64_t used_addr;

    virtio_mmio_write32(transport->base, VIRTIO_MMIO_QUEUE_SEL, queue_idx);
    queue_num_max = virtio_mmio_read32(transport->base, VIRTIO_MMIO_QUEUE_NUM_MAX);
    if (queue_num_max == 0U)
    {
        return -1;
    }

    if (vq->num > queue_num_max)
    {
        vq->num = queue_num_max;
    }

    virtio_mmio_write32(transport->base, VIRTIO_MMIO_QUEUE_NUM, vq->num);
    desc_addr = virtio_mmio_device_addr(transport, vq->desc);
    avail_addr = virtio_mmio_device_addr(transport, vq->avail);
    used_addr = virtio_mmio_device_addr(transport, vq->used);

    if (transport->version == 1U)
    {
        virtio_mmio_write32(transport->base, VIRTIO_MMIO_QUEUE_ALIGN, transport->queue_align);
        virtio_mmio_write32(transport->base, VIRTIO_MMIO_QUEUE_PFN, (uint32_t)(desc_addr >> 12));
    }
    else
    {
        virtio_mmio_write32(transport->base, VIRTIO_MMIO_QUEUE_DESC_LOW, (uint32_t)desc_addr);
        virtio_mmio_write32(transport->base, VIRTIO_MMIO_QUEUE_DESC_HIGH, (uint32_t)(desc_addr >> 32));
        virtio_mmio_write32(transport->base, VIRTIO_MMIO_QUEUE_AVAIL_LOW, (uint32_t)avail_addr);
        virtio_mmio_write32(transport->base, VIRTIO_MMIO_QUEUE_AVAIL_HIGH, (uint32_t)(avail_addr >> 32));
        virtio_mmio_write32(transport->base, VIRTIO_MMIO_QUEUE_USED_LOW, (uint32_t)used_addr);
        virtio_mmio_write32(transport->base, VIRTIO_MMIO_QUEUE_USED_HIGH, (uint32_t)(used_addr >> 32));
        virtio_mmio_write32(transport->base, VIRTIO_MMIO_QUEUE_READY, 1U);
    }

    VIRTIO_INIT_LOG("virtio-mmio: queue%lu num=%lu desc=0x%08lx avail=0x%08lx used=0x%08lx",
                    (unsigned long)queue_idx,
                    (unsigned long)vq->num,
                    (unsigned long)desc_addr,
                    (unsigned long)avail_addr,
                    (unsigned long)used_addr);
    return 0;
}

static void virtio_mmio_kick_queue(virtio_transport *transport, uint32_t queue_idx)
{
    virtio_mmio_write32(transport->base, VIRTIO_MMIO_QUEUE_NOTIFY, queue_idx);
    transport->profile.last_queue_notify = queue_idx;
}

static uint32_t virtio_mmio_ack_interrupt(virtio_transport *transport)
{
    uint32_t status = virtio_mmio_read32(transport->base, VIRTIO_MMIO_INTERRUPT_STATUS);

    if (status != 0U)
    {
        virtio_mmio_write32(transport->base, VIRTIO_MMIO_INTERRUPT_ACK, status);
    }

    return status;
}

static void virtio_mmio_cleanup(virtio_transport *transport)
{
    if (transport != NULL)
    {
        transport->status_shadow = 0U;
        transport->ready_notified = 0U;
    }
}

static const virtio_transport_ops g_virtio_mmio_ops = {
    .init = virtio_mmio_transport_init,
    .cleanup = virtio_mmio_cleanup,
    .alloc = virtio_mmio_alloc,
    .free = virtio_mmio_free,
    .device_addr = virtio_mmio_device_addr,
    .read_device_features = virtio_mmio_read_device_features,
    .write_driver_features = virtio_mmio_write_driver_features,
    .get_status = virtio_mmio_get_status,
    .set_status = virtio_mmio_set_status,
    .read_config = virtio_mmio_read_config,
    .setup_queue = virtio_mmio_setup_queue,
    .kick_queue = virtio_mmio_kick_queue,
    .ack_interrupt = virtio_mmio_ack_interrupt,
};

uintptr_t virtio_mmio_get_base(void)
{
    return g_virtio_mmio_base;
}

void virtio_mmio_set_base(uintptr_t base)
{
    if (base != 0U)
    {
        g_virtio_mmio_base = base;
    }
}

void virtio_mmio_init_config(virtio_transport_config *config, uintptr_t base)
{
    if (config == NULL)
    {
        return;
    }

    memset(config, 0, sizeof(*config));
    config->type = VIRTIO_TRANSPORT_MMIO;
    config->cfg.mmio.base = base;
}

int virtio_mmio_transport_init(virtio_transport *transport, const virtio_transport_config *config)
{
    uintptr_t base;
    uint32_t version;
    uint32_t device_id;

    if ((transport == NULL) || (config == NULL))
    {
        return -1;
    }

    base = config->cfg.mmio.base;
    if (base == 0U)
    {
        base = g_virtio_mmio_base;
    }
    if (base == 0U)
    {
        return -1;
    }

    if (virtio_mmio_read32(base, VIRTIO_MMIO_MAGIC_VALUE) != VIRTIO_MMIO_MAGIC)
    {
        return -1;
    }

    version = virtio_mmio_read32(base, VIRTIO_MMIO_VERSION);
    device_id = virtio_mmio_read32(base, VIRTIO_MMIO_DEVICE_ID);
    if ((version != 1U) && (version != 2U))
    {
        return -1;
    }

    transport->ops = &g_virtio_mmio_ops;
    transport->ops_shadow = &g_virtio_mmio_ops;
    transport->type = VIRTIO_TRANSPORT_MMIO;
    transport->base = base;
    transport->version = version;
    transport->device_id = device_id;
    transport->vendor_id = virtio_mmio_read32(base, VIRTIO_MMIO_VENDOR_ID);
    transport->queue_align = (version == 1U) ? 4096U : 64U;
    /* Rings come from pvPortMalloc (cached heap); keep explicit maintenance. */
    transport->ring_cacheable = 1U;

    VIRTIO_INIT_LOG("virtio-mmio: base=0x%08lx version=%lu device=%lu vendor=0x%08lx",
                    (unsigned long)transport->base,
                    (unsigned long)transport->version,
                    (unsigned long)transport->device_id,
                    (unsigned long)transport->vendor_id);
    return 0;
}
