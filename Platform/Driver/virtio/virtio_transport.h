/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : virtio_transport.h
Description : Virtio transport selection and initialization.
History:
***************************************************************************/

#ifndef VIRTIO_TRANSPORT_H
#define VIRTIO_TRANSPORT_H

#include <stddef.h>
#include <stdint.h>

#include "core_ca.h"
#include "bsp_cache.h"

#ifndef __IOM
#define __IOM volatile
#endif

#define VIRTIO_ID_NET                     1U
#define VIRTIO_ID_BLOCK                   2U
#define VIRTIO_ID_CONSOLE                 3U

#define VIRTIO_STATUS_ACKNOWLEDGE         (1U << 0)
#define VIRTIO_STATUS_DRIVER              (1U << 1)
#define VIRTIO_STATUS_DRIVER_OK           (1U << 2)
#define VIRTIO_STATUS_FEATURES_OK         (1U << 3)
#define VIRTIO_STATUS_DEVICE_NEEDS_RESET  (1U << 6)
#define VIRTIO_STATUS_FAILED              (1U << 7)

#define VIRTIO_F_VERSION_1_BIT            32U

#define VIRTIO_NET_F_MAC_BIT              5U
#define VIRTIO_NET_F_MRG_RXBUF_BIT        15U

#define VIRTIO_NET_F_MAC                  (1U << VIRTIO_NET_F_MAC_BIT)
#define VIRTIO_NET_F_MRG_RXBUF            (1U << VIRTIO_NET_F_MRG_RXBUF_BIT)

#define VIRTQ_DESC_F_NEXT                 1U
#define VIRTQ_DESC_F_WRITE                2U
#define VIRTQ_DESC_F_INDIRECT             4U

#define VIRTQ_AVAIL_F_NO_INTERRUPT        1U
#define VIRTQ_USED_F_NO_NOTIFY            1U

#define VIRTIO_NET_HDR_GSO_NONE           0U
#define VIRTIO_CACHE_LINE_SIZE            32U

#define VIRTIO_INTERRUPT_VRING            (1U << 0)
#define VIRTIO_INTERRUPT_CONFIG           (1U << 1)

#define VIRTIO_AMP_INT_VRING              (1U << 0)
#define VIRTIO_AMP_INT_CONFIG             (1U << 1)

#define VIRTQUEUE_PROFILE_F_VALID         (1U << 0)
#define VIRTQUEUE_PROFILE_F_SPLIT         (1U << 1)

struct virtio_transport;

typedef struct {
    uint64_t addr;
    uint32_t len;
    uint16_t flags;
    uint16_t next;
} __attribute__((packed)) virtq_desc;

typedef struct {
    uint16_t flags;
    uint16_t idx;
    uint16_t ring[];
} __attribute__((packed)) virtq_avail;

typedef struct {
    uint32_t id;
    uint32_t len;
} __attribute__((packed)) virtq_used_elem;

typedef struct {
    uint16_t flags;
    uint16_t idx;
    virtq_used_elem ring[];
} __attribute__((packed)) virtq_used;

typedef struct {
    uint32_t alloc_desc_count;
    uint32_t free_desc_count;
    uint32_t add_buf_count;
    uint32_t add_chain_count;
    uint32_t push_avail_count;
    uint32_t kick_count;
    uint32_t get_buf_count;
    uint32_t guard_fail_count;
    uint32_t alloc_bad_head_count;
    uint32_t free_bad_desc_count;
    uint32_t push_bad_desc_count;
    uint32_t used_bad_idx_count;
    uint32_t used_bad_id_count;
    uint16_t last_kick_avail_idx;
    uint16_t last_seen_used_idx;
    uint16_t last_bad_desc;
    uint16_t last_bad_used_idx;
    /* Published chains not yet consumed by AP get_buf; reset at queue init. */
    uint16_t held_peak;
} virtqueue_profile;

typedef struct {
    uint16_t state_flags;
    uint16_t queue_index;
    uint16_t queue_size;
    uint16_t free_head;
    uint16_t num_free;
    uint16_t avail_idx_shadow;
    uint16_t used_idx;
    uint16_t last_used_idx;
    uint16_t avail_outstanding;
    uint16_t used_pending;
    uint16_t last_kick_avail_idx;
    uint16_t last_seen_used_idx;
    uint32_t alloc_desc_count;
    uint32_t free_desc_count;
    uint32_t add_buf_count;
    uint32_t add_chain_count;
    uint32_t push_avail_count;
    uint32_t kick_count;
    uint32_t get_buf_count;
    uint32_t guard_fail_count;
    uint32_t alloc_bad_head_count;
    uint32_t free_bad_desc_count;
    uint32_t push_bad_desc_count;
    uint32_t used_bad_idx_count;
    uint32_t used_bad_id_count;
    uint16_t last_bad_desc;
    uint16_t last_bad_used_idx;
    uint16_t held_count;
    uint16_t held_peak;
} virtqueue_profile_snapshot;

typedef struct {
    uint32_t init_count;
    uint32_t read_feature_count;
    uint32_t write_feature_count;
    uint32_t get_status_count;
    uint32_t set_status_count;
    uint32_t read_config_count;
    uint32_t setup_queue_count;
    uint32_t kick_queue_count;
    uint32_t ack_interrupt_count;
    uint32_t last_status_written;
    uint32_t last_status_read;
    uint32_t last_irq_status;
    uint32_t last_queue_index;
    uint32_t last_queue_notify;
    uint32_t last_user_features;
    uint32_t last_ap2cp_int_count;
    uint32_t last_cp2ap_int_count;
    uint32_t ops_recover_count;
    uint32_t last_ops_ptr;
} virtio_transport_profile;

typedef struct {
    uint32_t type;
    uint32_t version;
    uint32_t device_id;
    uint32_t vendor_id;
    uint32_t queue_align;
    uint32_t status_shadow;
    uint32_t ready_notified;
    uint32_t ops_ptr;
    uint32_t ops_shadow_ptr;
    virtio_transport_profile profile;
} virtio_transport_profile_snapshot;

typedef struct {
    uint32_t saved_cpsr;
} virtqueue_irq_state_t;

typedef struct virtqueue {
    uint32_t num;
    uint32_t ring_align;
    uint32_t used_offset;
    void *mem;
    size_t mem_size;
    struct virtio_transport *transport;
    /* Copied from the transport at init: rings in non-cacheable memory
     * (AMP/TOPRAM) need no cache maintenance, and the whole-ring loops
     * are pure per-packet overhead there. */
    uint8_t ring_cacheable;
    uint16_t queue_index;
    virtq_desc *desc;
    virtq_avail *avail;
    virtq_used *used;
    uint16_t last_used_idx;
    uint16_t avail_idx_shadow;
    uint16_t free_head;
    uint16_t num_free;
    virtqueue_profile profile;
} virtqueue;

typedef enum {
    VIRTIO_TRANSPORT_MMIO = 1,
    VIRTIO_TRANSPORT_AMP = 2,
} virtio_transport_type;

typedef struct {
    uintptr_t base;
} virtio_mmio_transport_config;

typedef struct {
    uintptr_t regs_base;
    uintptr_t ap2cp_int_base;
    uintptr_t cp2ap_int_base;
    uint32_t set_offset;
    uintptr_t vring_base;
    size_t vring_size;
    uintptr_t shm_base;
    size_t shm_size;
} virtio_amp_transport_config;

typedef struct {
    virtio_transport_type type;
    union {
        virtio_mmio_transport_config mmio;
        virtio_amp_transport_config amp;
    } cfg;
} virtio_transport_config;

typedef struct virtio_transport_ops {
    int (*init)(struct virtio_transport *transport, const virtio_transport_config *config);
    void (*cleanup)(struct virtio_transport *transport);
    void *(*alloc)(struct virtio_transport *transport, size_t size, size_t align);
    void (*free)(struct virtio_transport *transport, void *ptr);
    uint64_t (*device_addr)(struct virtio_transport *transport, void *ptr);
    uint32_t (*read_device_features)(struct virtio_transport *transport, uint32_t selector);
    void (*write_driver_features)(struct virtio_transport *transport, uint32_t selector, uint32_t value);
    uint32_t (*get_status)(struct virtio_transport *transport);
    void (*set_status)(struct virtio_transport *transport, uint32_t status);
    void (*read_config)(struct virtio_transport *transport, uint32_t offset, void *dst, size_t len);
    int (*setup_queue)(struct virtio_transport *transport, uint32_t queue_idx, virtqueue *vq);
    void (*kick_queue)(struct virtio_transport *transport, uint32_t queue_idx);
    uint32_t (*ack_interrupt)(struct virtio_transport *transport);
} virtio_transport_ops;

typedef struct virtio_transport {
    const virtio_transport_ops *ops;
    const virtio_transport_ops *ops_shadow;
    virtio_transport_type type;
    uintptr_t base;
    uintptr_t irq_tx_base;
    uintptr_t irq_rx_base;
    uintptr_t alloc_base;
    size_t alloc_size;
    size_t alloc_offset;
    uintptr_t shm_base;
    size_t shm_size;
    uint32_t version;
    uint32_t device_id;
    uint32_t vendor_id;
    uint32_t queue_align;
    uint32_t set_offset;
    uint32_t status_offset;
    uint32_t clr_offset;
    uint32_t status_shadow;
    uint32_t ready_notified;
    uint32_t user_features_shadow;
    /* 1 = ring memory is cacheable and needs explicit maintenance.
     * Defaults to 1 (conservative). This value is coupled to the transport's
     * vring allocation/placement and MMU mapping: set it to 0 only when the
     * entire ring region is guaranteed non-cacheable. AMP clears it because
     * its vrings are allocated from the TOPRAM shared window mapped as
     * sect_normal_nocache; changing that allocation or mapping requires
     * revisiting this flag. */
    uint8_t ring_cacheable;
    virtio_transport_profile profile;
} virtio_transport;

static inline const virtio_transport_ops *virtio_transport_resolve_ops(virtio_transport *transport)
{
    const virtio_transport_ops *ops;

    if (transport == NULL)
    {
        return NULL;
    }

    ops = transport->ops;
    if ((transport->ops_shadow != NULL) && (ops != transport->ops_shadow))
    {
        transport->profile.ops_recover_count++;
        transport->profile.last_ops_ptr = (uint32_t)(uintptr_t)ops;
        transport->ops = transport->ops_shadow;
        ops = transport->ops_shadow;
    }

    return ops;
}

static inline uint32_t virtio_transport_read_device_features(virtio_transport *transport, uint32_t selector)
{
    const virtio_transport_ops *ops = virtio_transport_resolve_ops(transport);
    uint32_t value = ops->read_device_features(transport, selector);

    transport->profile.read_feature_count++;
    return value;
}

static inline void virtio_transport_write_driver_features(virtio_transport *transport,
                                                          uint32_t selector,
                                                          uint32_t value)
{
    const virtio_transport_ops *ops = virtio_transport_resolve_ops(transport);

    transport->profile.write_feature_count++;
    ops->write_driver_features(transport, selector, value);
}

static inline uint32_t virtio_transport_get_status(virtio_transport *transport)
{
    const virtio_transport_ops *ops = virtio_transport_resolve_ops(transport);
    uint32_t status = ops->get_status(transport);

    transport->profile.get_status_count++;
    transport->profile.last_status_read = status;
    return status;
}

static inline void virtio_transport_set_status(virtio_transport *transport, uint32_t status)
{
    const virtio_transport_ops *ops = virtio_transport_resolve_ops(transport);

    transport->profile.set_status_count++;
    transport->profile.last_status_written = status;
    ops->set_status(transport, status);
}

static inline void virtio_transport_read_config(virtio_transport *transport,
                                                uint32_t offset,
                                                void *dst,
                                                size_t len)
{
    const virtio_transport_ops *ops = virtio_transport_resolve_ops(transport);

    transport->profile.read_config_count++;
    ops->read_config(transport, offset, dst, len);
}

static inline void *virtio_transport_alloc(virtio_transport *transport, size_t size, size_t align)
{
    const virtio_transport_ops *ops = virtio_transport_resolve_ops(transport);

    return ops->alloc(transport, size, align);
}

static inline void virtio_transport_free(virtio_transport *transport, void *ptr)
{
    const virtio_transport_ops *ops = virtio_transport_resolve_ops(transport);

    ops->free(transport, ptr);
}

static inline uint64_t virtio_transport_device_addr(virtio_transport *transport, void *ptr)
{
    const virtio_transport_ops *ops = virtio_transport_resolve_ops(transport);

    return ops->device_addr(transport, ptr);
}

static inline uint32_t virtio_transport_ack_interrupt(virtio_transport *transport)
{
    const virtio_transport_ops *ops = virtio_transport_resolve_ops(transport);
    uint32_t status = ops->ack_interrupt(transport);

    transport->profile.ack_interrupt_count++;
    transport->profile.last_irq_status = status;
    return status;
}

static inline int virtio_transport_setup_queue(virtio_transport *transport,
                                               uint32_t queue_idx,
                                               virtqueue *vq)
{
    const virtio_transport_ops *ops = virtio_transport_resolve_ops(transport);

    transport->profile.setup_queue_count++;
    transport->profile.last_queue_index = queue_idx;
    return ops->setup_queue(transport, queue_idx, vq);
}

static inline void virtio_transport_kick_queue(virtio_transport *transport, uint32_t queue_idx)
{
    const virtio_transport_ops *ops = virtio_transport_resolve_ops(transport);

    transport->profile.kick_queue_count++;
    transport->profile.last_queue_index = queue_idx;
    ops->kick_queue(transport, queue_idx);
}

static inline void virtio_cache_clean_range(void *addr, size_t len)
{
    if ((addr == NULL) || (len == 0U))
    {
        return;
    }

    bsp_dcache_clean_range((uintptr_t)addr, len);
}

static inline void virtio_cache_invalidate_range(void *addr, size_t len)
{
    if ((addr == NULL) || (len == 0U))
    {
        return;
    }

    bsp_dcache_invalidate_range((uintptr_t)addr, len);
}

/*
 * Single-core local IRQ save/restore helper for callers that need to protect a
 * full virtqueue transaction against task/IRQ interleaving on the local CPU.
 * This is intentionally separate from the queue APIs themselves so the driver
 * decides the lock granularity.
 */
static inline virtqueue_irq_state_t virtqueue_lock_irqsave(void)
{
    virtqueue_irq_state_t state;

    state.saved_cpsr = __get_CPSR();
    if ((state.saved_cpsr & 0x80U) == 0U)
    {
        __disable_irq();
    }

    return state;
}

static inline void virtqueue_unlock_irqrestore(virtqueue_irq_state_t state)
{
    if ((state.saved_cpsr & 0x80U) == 0U)
    {
        __enable_irq();
    }
}

int virtio_transport_init(virtio_transport *transport, const virtio_transport_config *config);
void virtio_transport_cleanup(virtio_transport *transport);

int virtqueue_init(virtqueue *vq,
                   virtio_transport *transport,
                   uint16_t queue_index,
                   uint32_t num,
                   uint32_t ring_align);
void virtqueue_free(virtqueue *vq);
uint16_t virtqueue_alloc_desc(virtqueue *vq);
void virtqueue_free_desc(virtqueue *vq, uint16_t desc_idx);
int virtqueue_add_buf(virtqueue *vq, uint64_t addr, uint32_t len, uint16_t flags, uint16_t *desc_idx);
int virtqueue_add_chain(virtqueue *vq,
                        uint64_t *addrs,
                        uint32_t *lens,
                        uint16_t *flags_arr,
                        uint16_t count,
                        uint16_t *head_idx);
void virtqueue_push_avail(virtqueue *vq, uint16_t desc_idx);
void virtqueue_kick(virtqueue *vq);
int virtqueue_get_buf(virtqueue *vq, uint32_t *len);
void virtqueue_get_profile_snapshot(const virtqueue *vq, virtqueue_profile_snapshot *snapshot);
void virtio_transport_get_profile_snapshot(const virtio_transport *transport,
                                           virtio_transport_profile_snapshot *snapshot);

#endif /* VIRTIO_TRANSPORT_H */
