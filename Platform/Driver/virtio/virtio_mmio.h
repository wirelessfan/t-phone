/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : virtio_mmio.h
Description : Memory-mapped virtio transport.
History:
***************************************************************************/

#ifndef VIRTIO_MMIO_H
#define VIRTIO_MMIO_H

#include <stdint.h>

#include "virtio_transport.h"

#define VIRTIO_MMIO_MAGIC                0x74726976U
#define VIRTIO_MMIO_CONFIG_OFFSET        0x100U

#define VIRTIO_MMIO_MAGIC_VALUE          0x000U
#define VIRTIO_MMIO_VERSION              0x004U
#define VIRTIO_MMIO_DEVICE_ID            0x008U
#define VIRTIO_MMIO_VENDOR_ID            0x00CU
#define VIRTIO_MMIO_DEVICE_FEATURES      0x010U
#define VIRTIO_MMIO_DEVICE_FEATURES_SEL  0x014U
#define VIRTIO_MMIO_DRIVER_FEATURES      0x020U
#define VIRTIO_MMIO_DRIVER_FEATURES_SEL  0x024U
#define VIRTIO_MMIO_QUEUE_SEL            0x030U
#define VIRTIO_MMIO_QUEUE_NUM_MAX        0x034U
#define VIRTIO_MMIO_QUEUE_NUM            0x038U
#define VIRTIO_MMIO_QUEUE_ALIGN          0x03CU
#define VIRTIO_MMIO_QUEUE_PFN            0x040U
#define VIRTIO_MMIO_QUEUE_READY          0x044U
#define VIRTIO_MMIO_QUEUE_NOTIFY         0x050U
#define VIRTIO_MMIO_INTERRUPT_STATUS     0x060U
#define VIRTIO_MMIO_INTERRUPT_ACK        0x064U
#define VIRTIO_MMIO_STATUS               0x070U
#define VIRTIO_MMIO_QUEUE_DESC_LOW       0x080U
#define VIRTIO_MMIO_QUEUE_DESC_HIGH      0x084U
#define VIRTIO_MMIO_QUEUE_AVAIL_LOW      0x090U
#define VIRTIO_MMIO_QUEUE_AVAIL_HIGH     0x094U
#define VIRTIO_MMIO_QUEUE_USED_LOW       0x0A0U
#define VIRTIO_MMIO_QUEUE_USED_HIGH      0x0A4U
#define VIRTIO_MMIO_CONFIG_GENERATION    0x0FCU

typedef struct {
    __IOM uint32_t MagicValue;
    __IOM uint32_t Version;
    __IOM uint32_t DeviceID;
    __IOM uint32_t VendorID;
    __IOM uint32_t DeviceFeatures;
    __IOM uint32_t DeviceFeaturesSel;
    __IOM uint32_t Reserved0[2];
    __IOM uint32_t DriverFeatures;
    __IOM uint32_t DriverFeaturesSel;
    __IOM uint32_t Reserved1[2];
    __IOM uint32_t QueueSel;
    __IOM uint32_t QueueNumMax;
    __IOM uint32_t QueueNum;
    __IOM uint32_t Reserved2[2];
    __IOM uint32_t QueueReady;
    __IOM uint32_t Reserved3[2];
    __IOM uint32_t QueueNotify;
    __IOM uint32_t Reserved4[3];
    __IOM uint32_t InterruptStatus;
    __IOM uint32_t InterruptACK;
    __IOM uint32_t Reserved5[2];
    __IOM uint32_t Status;
    __IOM uint32_t Reserved6[3];
    __IOM uint32_t QueueDescLow;
    __IOM uint32_t QueueDescHigh;
    __IOM uint32_t Reserved7[2];
    __IOM uint32_t QueueAvailLow;
    __IOM uint32_t QueueAvailHigh;
    __IOM uint32_t Reserved8[2];
    __IOM uint32_t QueueUsedLow;
    __IOM uint32_t QueueUsedHigh;
    __IOM uint32_t Reserved9[21];
    __IOM uint32_t ConfigGeneration;
    __IOM uint32_t Config[0];
} virtio_regs;

static inline uint32_t virtio_mmio_read32(uintptr_t base, uint32_t offset)
{
    return *(volatile uint32_t *)(base + offset);
}

static inline uint8_t virtio_mmio_read8(uintptr_t base, uint32_t offset)
{
    return *(volatile uint8_t *)(base + offset);
}

static inline void virtio_mmio_write32(uintptr_t base, uint32_t offset, uint32_t value)
{
    *(volatile uint32_t *)(base + offset) = value;
}

uintptr_t virtio_mmio_get_base(void);
void virtio_mmio_set_base(uintptr_t base);
void virtio_mmio_init_config(virtio_transport_config *config, uintptr_t base);
int virtio_mmio_transport_init(virtio_transport *transport, const virtio_transport_config *config);

#endif /* VIRTIO_MMIO_H */
