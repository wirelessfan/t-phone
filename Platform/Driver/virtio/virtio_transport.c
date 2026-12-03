/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : virtio_transport.c
Description : Virtio transport selection and initialization.
History:
***************************************************************************/

#include "virtio_transport.h"

#include <string.h>

#include "virtio_mmio.h"

#if defined(CONFIG_VIRTIO_ENABLE_AMP) && (CONFIG_VIRTIO_ENABLE_AMP != 0)
#include "virtio_amp.h"
#endif

int virtio_transport_init(virtio_transport *transport, const virtio_transport_config *config)
{
    if ((transport == NULL) || (config == NULL))
    {
        return -1;
    }

    memset(transport, 0, sizeof(*transport));
    transport->type = config->type;
    transport->profile.init_count = 1U;
    /* Conservative default: assume rings are cacheable until the transport
     * init says otherwise, so a new transport cannot silently skip needed
     * cache maintenance. */
    transport->ring_cacheable = 1U;

    switch (config->type)
    {
        case VIRTIO_TRANSPORT_MMIO:
            return virtio_mmio_transport_init(transport, config);
#if defined(CONFIG_VIRTIO_ENABLE_AMP) && (CONFIG_VIRTIO_ENABLE_AMP != 0)
        case VIRTIO_TRANSPORT_AMP:
            return virtio_amp_transport_init(transport, config);
#endif
        default:
            return -1;
    }
}

void virtio_transport_cleanup(virtio_transport *transport)
{
    const virtio_transport_ops *ops;

    if ((transport == NULL) || ((transport->ops == NULL) && (transport->ops_shadow == NULL)))
    {
        return;
    }

    ops = virtio_transport_resolve_ops(transport);
    ops->cleanup(transport);
    memset(transport, 0, sizeof(*transport));
}

void virtio_transport_get_profile_snapshot(const virtio_transport *transport,
                                           virtio_transport_profile_snapshot *snapshot)
{
    if (snapshot == NULL)
    {
        return;
    }

    memset(snapshot, 0, sizeof(*snapshot));
    if (transport == NULL)
    {
        return;
    }

    snapshot->type = transport->type;
    snapshot->version = transport->version;
    snapshot->device_id = transport->device_id;
    snapshot->vendor_id = transport->vendor_id;
    snapshot->queue_align = transport->queue_align;
    snapshot->status_shadow = transport->status_shadow;
    snapshot->ready_notified = transport->ready_notified;
    snapshot->ops_ptr = (uint32_t)(uintptr_t)transport->ops;
    snapshot->ops_shadow_ptr = (uint32_t)(uintptr_t)transport->ops_shadow;
    snapshot->profile = transport->profile;

#if defined(CONFIG_VIRTIO_ENABLE_AMP) && (CONFIG_VIRTIO_ENABLE_AMP != 0)
    if ((transport->type == VIRTIO_TRANSPORT_AMP) && (transport->base != 0U) && (transport->version > 1U))
    {
        snapshot->profile.last_cp2ap_int_count =
            *(volatile uint32_t *)(transport->base + VIRTIO_AMP_CP2AP_INT_CNT);
        snapshot->profile.last_ap2cp_int_count =
            *(volatile uint32_t *)(transport->base + VIRTIO_AMP_AP2CP_INT_CNT);
    }
#endif
}
