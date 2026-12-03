/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : virtio_amp.c
Description : Virtio transport over the AMP interface.
History:
***************************************************************************/

#include "virtio_amp.h"

#include <ctype.h>
#include <string.h>

#include "virtio_debug.h"
#include "u560_vsleep_profile.h"

static virtio_amp_ap2cp_wake_t g_ap2cp_wake_hook;
static void *g_ap2cp_wake_ctx;

static uint32_t virtio_amp_read32(uintptr_t base, uint32_t offset)
{
    return *(volatile uint32_t *)(base + offset);
}

static uint8_t virtio_amp_read8(uintptr_t base, uint32_t offset)
{
    return *(volatile uint8_t *)(base + offset);
}

static void virtio_amp_write32(uintptr_t base, uint32_t offset, uint32_t value)
{
    *(volatile uint32_t *)(base + offset) = value;
}

void virtio_amp_set_ap2cp_wake_hook(virtio_amp_ap2cp_wake_t hook, void *ctx)
{
    g_ap2cp_wake_hook = hook;
    g_ap2cp_wake_ctx = ctx;
}

void virtio_amp_notify_ap2cp(uintptr_t irq_tx_base, uint32_t set_offset, uint32_t mask)
{
    if ((irq_tx_base == 0U) || (mask == 0U))
    {
        return;
    }

    /* Check PS sleep status and wake if needed BEFORE sending doorbell */
    if (g_ap2cp_wake_hook != NULL)
    {
        g_ap2cp_wake_hook(irq_tx_base, set_offset, mask, g_ap2cp_wake_ctx);
    }

    u560_vsleep_profile_note_ap2cp_doorbell(mask, U560_VSLEEP_WAKE_SOURCE_VIRTIO);
    virtio_amp_write32(irq_tx_base, set_offset * 4U, mask);
}

static void virtio_amp_raise_event(virtio_transport *transport, uint32_t event, int update_notify_reg)
{
    if ((transport == NULL) || (event == 0U))
    {
        return;
    }

    if (update_notify_reg != 0)
    {
        virtio_amp_write32(transport->base, VIRTIO_AMP_QUEUE_NOTIFY, event);
        transport->profile.last_queue_notify = event;
    }

    virtio_amp_notify_ap2cp(transport->irq_tx_base, transport->set_offset, event);
}

static void *virtio_amp_alloc(virtio_transport *transport, size_t size, size_t align)
{
    uintptr_t base;
    uintptr_t aligned;

    if ((transport == NULL) || (transport->alloc_base == 0U) || (transport->alloc_size == 0U))
    {
        return NULL;
    }

    if (align == 0U)
    {
        align = 1U;
    }

    base = transport->alloc_base + transport->alloc_offset;
    aligned = (base + (uintptr_t)(align - 1U)) & ~(uintptr_t)(align - 1U);

    if ((aligned < transport->alloc_base) ||
        ((aligned - transport->alloc_base) + size > transport->alloc_size))
    {
        return NULL;
    }

    transport->alloc_offset = (aligned - transport->alloc_base) + size;
    memset((void *)aligned, 0, size);
    return (void *)aligned;
}

static void virtio_amp_free(virtio_transport *transport, void *ptr)
{
    (void)transport;
    (void)ptr;
}

static uint64_t virtio_amp_device_addr(virtio_transport *transport, void *ptr)
{
    (void)transport;
    return (uint64_t)(uintptr_t)ptr;
}

static uint32_t virtio_amp_read_device_features(virtio_transport *transport, uint32_t selector)
{
    if (selector == 0U)
    {
        return virtio_amp_read32(transport->base, VIRTIO_AMP_DEV_FEATURE_LO);
    }

    return virtio_amp_read32(transport->base, VIRTIO_AMP_DEV_FEATURE_HI);
}

static void virtio_amp_write_driver_features(virtio_transport *transport,
                                             uint32_t selector,
                                             uint32_t value)
{
    uint32_t user_features = 0U;

    if (selector == 0U)
    {
        virtio_amp_write32(transport->base, VIRTIO_AMP_DRV_FEATURE_LO, value);
    }
    else
    {
        virtio_amp_write32(transport->base, VIRTIO_AMP_DRV_FEATURE_HI, value);
    }

    /* Backend samples user_feature when FRREADY arrives, so publish the
     * free-running idx semantics during feature negotiation instead of
     * waiting for the first queue kick.
     */
    user_features |= VIRTIO_AMP_UF_AVAIL_IDX_FREERUN;
    user_features |= VIRTIO_AMP_UF_USED_IDX_FREERUN;
    virtio_amp_write32(transport->base, VIRTIO_AMP_USER_FEATURE, user_features);
    transport->user_features_shadow = user_features;
    transport->profile.last_user_features = user_features;

    VIRTIO_INIT_LOG("virtio-amp: drv_features sel=%lu value=0x%08lx user=0x%08lx",
                    (unsigned long)selector,
                    (unsigned long)value,
                    (unsigned long)user_features);
}

static uint32_t virtio_amp_get_status(virtio_transport *transport)
{
    return virtio_amp_read32(transport->base, VIRTIO_AMP_STATUS);
}

static void virtio_amp_set_status(virtio_transport *transport, uint32_t status)
{
    uint32_t old_status;
    uint32_t new_status;

    if (transport == NULL)
    {
        return;
    }

    old_status = transport->status_shadow;
    new_status = status;

    virtio_amp_write32(transport->base, VIRTIO_AMP_STATUS, new_status);
    transport->status_shadow = new_status;
    VIRTIO_INIT_LOG("virtio-amp: status 0x%08lx -> 0x%08lx",
                    (unsigned long)old_status,
                    (unsigned long)new_status);

    if (new_status == 0U)
    {
        transport->ready_notified = 0U;

        if (transport->device_id == VIRTIO_ID_NET)
        {
            virtio_amp_raise_event(transport, VIRTIO_AMP_NET_RESET, 0);
            VIRTIO_INIT_LOG("virtio-amp: raise NET_RESET");
        }
        else if (transport->device_id == VIRTIO_ID_CONSOLE)
        {
            virtio_amp_raise_event(transport, VIRTIO_AMP_CON_RESET, 0);
            VIRTIO_INIT_LOG("virtio-amp: raise CON_RESET");
        }

        return;
    }

    if (((old_status & VIRTIO_STATUS_DRIVER_OK) == 0U) &&
        ((new_status & VIRTIO_STATUS_DRIVER_OK) != 0U) &&
        (transport->ready_notified == 0U))
    {
        transport->ready_notified = 1U;

        if (transport->device_id == VIRTIO_ID_NET)
        {
            virtio_amp_raise_event(transport, VIRTIO_AMP_NET_FRREADY, 1);
            VIRTIO_INIT_LOG("virtio-amp: raise NET_FRREADY");
        }
        else if (transport->device_id == VIRTIO_ID_CONSOLE)
        {
            virtio_amp_raise_event(transport, VIRTIO_AMP_CON_READY, 1);
            VIRTIO_INIT_LOG("virtio-amp: raise CON_READY");
        }
    }
}

static void virtio_amp_read_config(virtio_transport *transport, uint32_t offset, void *dst, size_t len)
{
    uint8_t *out = (uint8_t *)dst;
    size_t i;

    for (i = 0; i < len; i++)
    {
        out[i] = virtio_amp_read8(transport->base, VIRTIO_AMP_CONFIG + offset + (uint32_t)i);
    }
}

static int virtio_amp_setup_queue(virtio_transport *transport, uint32_t queue_idx, virtqueue *vq)
{
    uint64_t desc_addr;
    uint64_t avail_addr;
    uint64_t used_addr;

    if ((transport == NULL) || (vq == NULL))
    {
        return -1;
    }

    if (virtio_amp_read32(transport->base, VIRTIO_QUEUE_READY(queue_idx)) != 0U)
    {
        return -1;
    }

    virtio_amp_write32(transport->base, VIRTIO_QUEUE_NUM(queue_idx), vq->num);

    desc_addr = virtio_amp_device_addr(transport, vq->desc);
    avail_addr = virtio_amp_device_addr(transport, vq->avail);
    used_addr = virtio_amp_device_addr(transport, vq->used);

    virtio_amp_write32(transport->base, VIRTIO_QUEUE_DESCADDR(queue_idx), (uint32_t)desc_addr);
    virtio_amp_write32(transport->base, VIRTIO_QUEUE_AVAILADDR(queue_idx), (uint32_t)avail_addr);
    virtio_amp_write32(transport->base, VIRTIO_QUEUE_USEDADDR(queue_idx), (uint32_t)used_addr);
    virtio_amp_write32(transport->base, VIRTIO_QUEUE_SHMADDR(queue_idx), (uint32_t)transport->shm_base);
    virtio_amp_write32(transport->base, VIRTIO_QUEUE_SHMLEN(queue_idx), (uint32_t)transport->shm_size);
    virtio_amp_write32(transport->base, VIRTIO_QUEUE_READY(queue_idx), 1U);

    VIRTIO_INIT_LOG("virtio-amp: queue%lu num=%lu desc=0x%08lx avail=0x%08lx used=0x%08lx shm=0x%08lx/0x%08lx",
                    (unsigned long)queue_idx,
                    (unsigned long)vq->num,
                    (unsigned long)desc_addr,
                    (unsigned long)avail_addr,
                    (unsigned long)used_addr,
                    (unsigned long)transport->shm_base,
                    (unsigned long)transport->shm_size);

    return 0;
}

static void virtio_amp_kick_queue(virtio_transport *transport, uint32_t queue_idx)
{
    uint32_t mask = (1U << queue_idx);

    virtio_amp_write32(transport->base, VIRTIO_AMP_QUEUE_NOTIFY, mask);
    transport->profile.last_queue_notify = mask;

    if (transport->version > 1U)
    {
        uint32_t cnt = virtio_amp_read32(transport->base, VIRTIO_AMP_AP2CP_INT_CNT);
        virtio_amp_write32(transport->base, VIRTIO_AMP_AP2CP_INT_CNT, cnt + 1U);
        virtio_amp_write32(transport->base, VIRTIO_AMP_USER_FEATURE,
                           VIRTIO_AMP_UF_AVAIL_IDX_FREERUN | VIRTIO_AMP_UF_USED_IDX_FREERUN);
        transport->user_features_shadow = VIRTIO_AMP_UF_AVAIL_IDX_FREERUN | VIRTIO_AMP_UF_USED_IDX_FREERUN;
        transport->profile.last_user_features = transport->user_features_shadow;
        transport->profile.last_ap2cp_int_count = cnt + 1U;
    }

    virtio_amp_notify_ap2cp(transport->irq_tx_base, transport->set_offset, mask);
}

static uint32_t virtio_amp_ack_interrupt(virtio_transport *transport)
{
    uint32_t status;

    if ((transport == NULL) || (transport->irq_rx_base == 0U))
    {
        return 0U;
    }

    status = virtio_amp_read32(transport->irq_rx_base, transport->status_offset * 4U);
    if (status != 0U)
    {
        virtio_amp_write32(transport->irq_rx_base, transport->clr_offset * 4U, status);
        if (transport->version > 1U)
        {
            uint32_t cnt = virtio_amp_read32(transport->base, VIRTIO_AMP_CP2AP_INT_CNT);
            transport->profile.last_cp2ap_int_count = cnt;
        }
    }

    return status;
}

static void virtio_amp_cleanup(virtio_transport *transport)
{
    if (transport != NULL)
    {
        transport->alloc_offset = 0U;
        transport->status_shadow = 0U;
        transport->ready_notified = 0U;
    }
}

static const virtio_transport_ops g_virtio_amp_ops = {
    .init = virtio_amp_transport_init,
    .cleanup = virtio_amp_cleanup,
    .alloc = virtio_amp_alloc,
    .free = virtio_amp_free,
    .device_addr = virtio_amp_device_addr,
    .read_device_features = virtio_amp_read_device_features,
    .write_driver_features = virtio_amp_write_driver_features,
    .get_status = virtio_amp_get_status,
    .set_status = virtio_amp_set_status,
    .read_config = virtio_amp_read_config,
    .setup_queue = virtio_amp_setup_queue,
    .kick_queue = virtio_amp_kick_queue,
    .ack_interrupt = virtio_amp_ack_interrupt,
};

void virtio_amp_init_config(virtio_transport_config *config,
                            uintptr_t regs_base,
                            uintptr_t ap2cp_int_base,
                            uintptr_t cp2ap_int_base,
                            uint32_t set_offset,
                            uintptr_t vring_base,
                            size_t vring_size,
                            uintptr_t shm_base,
                            size_t shm_size)
{
    if (config == NULL)
    {
        return;
    }

    memset(config, 0, sizeof(*config));
    config->type = VIRTIO_TRANSPORT_AMP;
    config->cfg.amp.regs_base = regs_base;
    config->cfg.amp.ap2cp_int_base = ap2cp_int_base;
    config->cfg.amp.cp2ap_int_base = cp2ap_int_base;
    config->cfg.amp.set_offset = set_offset;
    config->cfg.amp.vring_base = vring_base;
    config->cfg.amp.vring_size = vring_size;
    config->cfg.amp.shm_base = shm_base;
    config->cfg.amp.shm_size = shm_size;
}

int virtio_amp_transport_init(virtio_transport *transport, const virtio_transport_config *config)
{
    if ((transport == NULL) || (config == NULL))
    {
        return -1;
    }

    transport->ops = &g_virtio_amp_ops;
    transport->ops_shadow = &g_virtio_amp_ops;
    transport->type = VIRTIO_TRANSPORT_AMP;
    transport->base = config->cfg.amp.regs_base;
    transport->irq_tx_base = config->cfg.amp.ap2cp_int_base;
    transport->irq_rx_base = config->cfg.amp.cp2ap_int_base;
    transport->alloc_base = config->cfg.amp.vring_base;
    transport->alloc_size = config->cfg.amp.vring_size;
    transport->alloc_offset = 0U;
    transport->shm_base = config->cfg.amp.shm_base;
    transport->shm_size = config->cfg.amp.shm_size;
    transport->set_offset = config->cfg.amp.set_offset;
    transport->status_offset = (config->cfg.amp.set_offset == 1U) ? 0U : 1U;
    transport->clr_offset = 2U;
    transport->queue_align = VIRTIO_AMP_QUEUE_ALIGN_BYTES;
    transport->status_shadow = 0U;
    transport->ready_notified = 0U;
    transport->user_features_shadow = 0U;
    /*
     * This flag is coupled to the vring memory allocation/placement, not to
     * the AMP transport type itself. AMP vrings are allocated from
     * config->cfg.amp.vring_base (U560_TOPRAM_VIRTIO_VRING_BASE, 0x60207000)
     * inside the TOPRAM shared window, and bsp_mmu maps
     * 0x60200000..0x602FFFFF as sect_normal_nocache. The whole ring is
     * therefore non-cacheable and coherent without maintenance, so
     * virtqueue may skip all clean/invalidate.
     *
     * If the vring base, allocator, size or MMU section attributes change,
     * this assignment MUST be revisited; ring_cacheable=0 silently disables
     * virtqueue cache maintenance for the entire ring.
     */
    transport->ring_cacheable = 0U;

    if ((transport->base == 0U) ||
        (transport->alloc_base == 0U) || (transport->alloc_size == 0U) ||
        (transport->shm_base == 0U) || (transport->shm_size == 0U))
    {
        return -1;
    }

    if (virtio_amp_read32(transport->base, VIRTIO_AMP_MAGIC_VALUE) != VIRTIO_AMP_MAGIC)
    {
        return -1;
    }

    transport->version = virtio_amp_read32(transport->base, VIRTIO_AMP_VERSION);
    transport->device_id = virtio_amp_read32(transport->base, VIRTIO_AMP_DEVICE_ID);
    transport->vendor_id = virtio_amp_read32(transport->base, VIRTIO_AMP_VENDOR_ID);

    if ((transport->version < 1U) || (transport->version > 2U))
    {
        return -1;
    }

    VIRTIO_INIT_LOG("virtio-amp: regs=0x%08lx irq_tx=0x%08lx irq_rx=0x%08lx vring=0x%08lx/0x%08lx shm=0x%08lx/0x%08lx set=%lu",
                    (unsigned long)transport->base,
                    (unsigned long)transport->irq_tx_base,
                    (unsigned long)transport->irq_rx_base,
                    (unsigned long)transport->alloc_base,
                    (unsigned long)transport->alloc_size,
                    (unsigned long)transport->shm_base,
                    (unsigned long)transport->shm_size,
                    (unsigned long)transport->set_offset);
    VIRTIO_INIT_LOG("virtio-amp: version=%lu device=%lu vendor=0x%08lx qalign=%lu",
                    (unsigned long)transport->version,
                    (unsigned long)transport->device_id,
                    (unsigned long)transport->vendor_id,
                    (unsigned long)transport->queue_align);

    return 0;
}

int virtio_amp_read_cp_assert_info(const virtio_transport *transport, virtio_amp_cp_assert_info *info)
{
    uintptr_t base;
    uint32_t i;

    if ((transport == NULL) || (info == NULL) || (transport->type != VIRTIO_TRANSPORT_AMP))
    {
        return -1;
    }

    memset(info, 0, sizeof(*info));
    base = transport->base;
    if (base == 0U)
    {
        return -1;
    }

    info->magic = virtio_amp_read32(base, VIRTIO_AMP_EXTRA_MAGIC);
    info->time = virtio_amp_read32(base, VIRTIO_AMP_EXTRA_TIME);
    for (i = 0U; i < (uint32_t)sizeof(info->reason_raw); i++)
    {
        uint8_t ch = virtio_amp_read8(base, VIRTIO_AMP_EXTRA_REASON + i);

        info->reason_raw[i] = ch;
        if ((i < (uint32_t)(sizeof(info->reason_str) - 1U)) && (ch != 0U))
        {
            info->reason_str[i] = (char)(isprint((int)ch) ? ch : '.');
        }
    }
    info->reason_str[sizeof(info->reason_str) - 1U] = '\0';

    if (info->magic == VIRTIO_AMP_EXT_INFO_MAGIC)
    {
        info->valid = 1U;
    }

    return 0;
}
