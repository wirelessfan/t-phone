/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : virtio_amp.h
Description : Virtio transport over the AMP interface.
History:
***************************************************************************/

#ifndef VIRTIO_AMP_H
#define VIRTIO_AMP_H

#include "virtio_transport.h"

#define VIRTIO_AMP_MAGIC                  0x74726976U

#define VIRTIO_AMP_MAGIC_VALUE            0x000U
#define VIRTIO_AMP_VERSION                0x004U
#define VIRTIO_AMP_DEVICE_ID              0x008U
#define VIRTIO_AMP_VENDOR_ID              0x00cU
#define VIRTIO_AMP_STATUS                 0x010U
#define VIRTIO_AMP_DEV_FEATURE_LO         0x014U
#define VIRTIO_AMP_DEV_FEATURE_HI         0x018U
#define VIRTIO_AMP_DRV_FEATURE_LO         0x01cU
#define VIRTIO_AMP_DRV_FEATURE_HI         0x020U
#define VIRTIO_AMP_QUEUE_NOTIFY           0x024U
#define VIRTIO_AMP_CONFIG                 0x028U
#define VIRTIO_AMP_CONFIG_GENERATION      0x040U
#define VIRTIO_AMP_CP2AP_INT_CNT          0x044U
#define VIRTIO_AMP_USER_FEATURE           0x048U
#define VIRTIO_AMP_AP2CP_INT_CNT          0x04cU
#define VIRTIO_AMP_EXTRA_BASE             0x0d0U
#define VIRTIO_AMP_EXTRA_MAGIC            (VIRTIO_AMP_EXTRA_BASE + 0x00U)
#define VIRTIO_AMP_EXTRA_TIME             (VIRTIO_AMP_EXTRA_BASE + 0x04U)
#define VIRTIO_AMP_EXTRA_REASON           (VIRTIO_AMP_EXTRA_BASE + 0x08U)

#define VIRTIO_AMP_UF_AVAIL_IDX_FREERUN   0x1U
#define VIRTIO_AMP_UF_USED_IDX_FREERUN    0x2U

#define VIRTIO_AMP_EXT_INFO_MAGIC         0xdeadbeefU

#define VIRTIO_AMP_NET_BKTX_FRDONE        0x1U
#define VIRTIO_AMP_NET_FRTX_BKRX          0x2U
#define VIRTIO_AMP_NET_FRREADY            0x4U
#define VIRTIO_AMP_NET_RESET              0x8U
#define VIRTIO_AMP_NET_BKREADY            0x400U
#define VIRTIO_AMP_CPASSERT_INT           (1U << 15)

#define VIRTIO_AMP_CON_TX                 0x10U
#define VIRTIO_AMP_CON_RX                 0x20U
#define VIRTIO_AMP_CON_READY              0x40U
#define VIRTIO_AMP_CON_RESET              0x80U

#define VIRTIO_QUEUE_BASE(idx)            (0x050U + ((idx) * 0x40U))
#define VIRTIO_QUEUE_NUM_MAX(idx)         (VIRTIO_QUEUE_BASE(idx) + 0x0U)
#define VIRTIO_QUEUE_NUM(idx)             (VIRTIO_QUEUE_BASE(idx) + 0x4U)
#define VIRTIO_QUEUE_ALIGN(idx)           (VIRTIO_QUEUE_BASE(idx) + 0x8U)
#define VIRTIO_QUEUE_PFN(idx)             (VIRTIO_QUEUE_BASE(idx) + 0x0cU)
#define VIRTIO_QUEUE_READY(idx)           (VIRTIO_QUEUE_BASE(idx) + 0x10U)
#define VIRTIO_QUEUE_RESETCNT(idx)        (VIRTIO_QUEUE_BASE(idx) + 0x14U)
#define VIRTIO_QUEUE_DESCADDR(idx)        (VIRTIO_QUEUE_BASE(idx) + 0x18U)
#define VIRTIO_QUEUE_AVAILADDR(idx)       (VIRTIO_QUEUE_BASE(idx) + 0x20U)
#define VIRTIO_QUEUE_USEDADDR(idx)        (VIRTIO_QUEUE_BASE(idx) + 0x28U)
#define VIRTIO_QUEUE_SHMADDR(idx)         (VIRTIO_QUEUE_BASE(idx) + 0x30U)
#define VIRTIO_QUEUE_SHMLEN(idx)          (VIRTIO_QUEUE_BASE(idx) + 0x34U)

#define VIRTIO_AMP_QUEUE_ALIGN_BYTES      64U

typedef struct
{
    uint32_t valid;
    uint32_t magic;
    uint32_t time;
    uint8_t reason_raw[40];
    char reason_str[41];
} virtio_amp_cp_assert_info;

typedef void (*virtio_amp_ap2cp_wake_t)(uintptr_t irq_tx_base,
                                        uint32_t set_offset,
                                        uint32_t mask,
                                        void *ctx);

/*
 * All AP->CP doorbells are written directly to the SoC SET register.  The
 * optional wake hook then requests a CM3-assisted PS wake when necessary.
 */
void virtio_amp_set_ap2cp_wake_hook(virtio_amp_ap2cp_wake_t hook, void *ctx);
void virtio_amp_notify_ap2cp(uintptr_t irq_tx_base, uint32_t set_offset, uint32_t mask);

void virtio_amp_init_config(virtio_transport_config *config,
                            uintptr_t regs_base,
                            uintptr_t ap2cp_int_base,
                            uintptr_t cp2ap_int_base,
                            uint32_t set_offset,
                            uintptr_t vring_base,
                            size_t vring_size,
                            uintptr_t shm_base,
                            size_t shm_size);
int virtio_amp_transport_init(virtio_transport *transport, const virtio_transport_config *config);
int virtio_amp_read_cp_assert_info(const virtio_transport *transport, virtio_amp_cp_assert_info *info);

#endif /* VIRTIO_AMP_H */
