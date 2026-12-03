/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : virtio_net.c
Description : Virtio network device and packet queues.
History:
***************************************************************************/

#include "virtio_net.h"
#include "uni_netbuf_cp_ext.h"

#include <stdio.h>
#include <string.h>

#include "virtio_amp.h"
#include "virtio_debug.h"
#include "FreeRTOS.h"
#include "task.h"

static virtio_transport_config g_default_transport_config;
static int g_default_transport_config_valid = 0;

/* Only notification is deferred. No locks span a whole USB aggregate.
 * Non-owner senders flush all published work immediately, preserving their
 * existing latency. A full ring is also notified before reporting failure. */
static void virtio_net_tx_kick_pending_locked(virtio_net_device *dev)
{
    uint16_t pending = dev->tx_kick_pending;
    if (pending != 0U) {
        virtqueue_kick(&dev->tx_queue);
        dev->tx_kick_pending = 0U;
    }
}

int virtio_net_tx_kick_batch_begin(virtio_net_device *dev)
{
    virtqueue_irq_state_t irq_state;
    if ((dev == NULL) || !dev->initialized ||
        (xTaskGetCurrentTaskHandle() == NULL)) return 0;
    irq_state = virtqueue_lock_irqsave();
    if (dev->tx_kick_batch_owner != 0U) {
        virtqueue_unlock_irqrestore(irq_state);
        return 0;
    }
    dev->tx_kick_batch_owner = (uintptr_t)xTaskGetCurrentTaskHandle();
    virtqueue_unlock_irqrestore(irq_state);
    return 1;
}

void virtio_net_tx_kick_batch_flush(virtio_net_device *dev)
{
    virtqueue_irq_state_t irq_state;
    if ((dev == NULL) || !dev->initialized) return;
    irq_state = virtqueue_lock_irqsave();
    if (dev->tx_kick_batch_owner == (uintptr_t)xTaskGetCurrentTaskHandle()) {
        virtio_net_tx_kick_pending_locked(dev);
    }
    virtqueue_unlock_irqrestore(irq_state);
}

void virtio_net_tx_kick_batch_end(virtio_net_device *dev)
{
    virtqueue_irq_state_t irq_state;
    if ((dev == NULL) || !dev->initialized) return;
    irq_state = virtqueue_lock_irqsave();
    if (dev->tx_kick_batch_owner == (uintptr_t)xTaskGetCurrentTaskHandle()) {
        virtio_net_tx_kick_pending_locked(dev);
        dev->tx_kick_batch_owner = 0U;
    }
    virtqueue_unlock_irqrestore(irq_state);
}

static int virtio_net_fill_rx_buffers(virtio_net_device *dev);
static void virtio_net_tx_reclaim(virtio_net_device *dev, uint8_t from_isr);
static int virtio_net_tx_reclaim_one_locked(virtio_net_device *dev, uni_netbuf **released_netbuf);
static uint32_t virtio_net_get_queue_size(const virtio_net_device *dev, uint32_t queue_idx);
static int virtio_net_ptr_overlaps_shm(const virtio_transport *transport, const void *ptr, size_t size);
static int virtio_net_submit_rx_buffer(virtio_net_device *dev, uni_netbuf *netbuf);
static int virtio_net_submit_rx_buffer_locked(virtio_net_device *dev,
                                              uni_netbuf *netbuf,
                                              uint8_t *storage,
                                              uint32_t buf_len);
static void virtio_net_cache_clean_payload(uni_netbuf *netbuf, void *addr, size_t len);

#define VIRTIO_NET_GUARD_TX_BAD_HEAD            0x00010001U
#define VIRTIO_NET_GUARD_TX_ADD_FAIL            0x00010002U
#define VIRTIO_NET_GUARD_TX_ALLOC_FAIL          0x00010003U
#define VIRTIO_NET_GUARD_RX_BAD_USED_LEN        0x00020001U
#define VIRTIO_NET_GUARD_RX_BAD_DESC            0x00020002U
#define VIRTIO_NET_GUARD_RX_REFILL_ALLOC_FAIL   0x00020003U

/*
 * RX 回填 kick 的自限批量：rx_take 只累计 pending，达到该数量才自行 kick
 * 一次，其余交给 drain 结束后的 virtio_net_rx_kick_flush()。后端需要空闲
 * buffer 时自己检查 avail ring，因此每个 burst 一次 kick 已足够；该上限只
 * 保证超大 burst 或调用方忘记 flush 时后端不会长期拿不到新 buffer。
 */
#define VIRTIO_NET_RX_REFILL_KICK_BATCH         32U

/**
 * 记录一次保护性失败快照。
 *
 * 使用场景：
 * 在 TX/RX 路径命中一致性检查、边界检查或补桶失败时调用，
 * 便于上层诊断最近一次异常发生的位置和参数。
 */
static void virtio_net_record_guard(virtio_net_device *dev, uint32_t code, uint32_t arg0, uint32_t arg1)
{
    if (dev == NULL)
    {
        return;
    }

    dev->profile.guard_fail_count++;
    dev->profile.last_guard_code = code;
    dev->profile.last_guard_arg0 = arg0;
    dev->profile.last_guard_arg1 = arg1;
}

/**
 * 释放一个 virtqueue 描述符链。
 *
 * 使用场景：
 * TX 完成回收后，或链式描述符添加失败需要回滚时，把整条链表重新挂回空闲链。
 */
static void virtio_net_free_desc_chain(virtqueue *vq, uint16_t head_idx)
{
    uint16_t idx = head_idx;

    while (1)
    {
        uint16_t flags = vq->desc[idx].flags;
        uint16_t next = vq->desc[idx].next;

        virtqueue_free_desc(vq, idx);

        if ((flags & VIRTQ_DESC_F_NEXT) == 0U)
        {
            break;
        }

        idx = next;
    }
}

/**
 * 将设备状态标记为 FAILED。
 *
 * 使用场景：
 * 初始化阶段出现不可恢复错误时调用，通知对端和 transport
 * 当前 virtio-net 设备不能继续工作。
 */
static void virtio_net_set_failed(virtio_net_device *dev)
{
    if ((dev != NULL) && (dev->transport.ops != NULL))
    {
        virtio_transport_set_status(&dev->transport, VIRTIO_STATUS_FAILED);
    }
}

/**
 * 对即将交给对端读取的缓冲区执行 cache clean。
 *
 * 使用场景：
 * TX 提交前、RX buffer 回填前调用；如果 netbuf 已经位于 uncached 区域则直接跳过。
 */
static void virtio_net_cache_clean_payload(uni_netbuf *netbuf, void *addr, size_t len)
{
    uint32_t flags = uni_netbuf_flags(netbuf);

    if ((flags & UNI_NETBUF_F_UNCACHED) != 0U)
    {
        return;
    }

    if (uni_netbuf_dma_clean_range(addr, (uint32_t)len)) return;
    virtio_cache_clean_range(addr, len);
    uni_netbuf_note_cache_clean(netbuf, (uint32_t)len);
}

/**
 * 计算当前 transport 需要的 virtio-net 头长度。
 *
 * 使用场景：
 * 初始化和 buffer 大小规划时调用，用来统一 AMP 后端和标准 MMIO 路径的帧偏移。
 */
static uint16_t virtio_net_get_hdr_len(const virtio_net_device *dev)
{
    /*
     * The U560 AMP backend consumes a legacy/v1 virtio-net header that always
     * includes num_buffers, even when MRG_RXBUF is not advertised.
     * Keep MMIO/QEMU on the spec-derived 10-byte path, but force 12 bytes for
     * AMP so both sides agree on the Ethernet frame offset.
     */
    if ((dev != NULL) && (dev->transport.type == VIRTIO_TRANSPORT_AMP))
    {
        return (uint16_t)sizeof(virtio_net_hdr);
    }

    if ((dev != NULL) && ((dev->features & VIRTIO_NET_F_MRG_RXBUF) != 0U))
    {
        return (uint16_t)sizeof(virtio_net_hdr);
    }

    return 10U;
}

/**
 * 计算一个包在 uni_netbuf 中需要的总物理空间。
 *
 * 使用场景：
 * 申请 TX/RX netbuf 时调用，确保 front pad、virtio 头和 payload 都能放下。
 */
static uint32_t virtio_net_total_buffer_len(const virtio_net_device *dev, uint32_t payload_len)
{
    return UNI_NETBUF_FRONT_PAD + (uint32_t)dev->hdr_len + payload_len;
}

/**
 * 解析最终使用的 transport 配置。
 *
 * 使用场景：
 * 设备初始化入口调用；优先使用调用者传入配置，其次使用全局默认配置，
 * 最后回退到 mmio 缺省配置。
 */
static int virtio_net_prepare_transport_config(virtio_transport_config *config,
                                               const virtio_transport_config *user_config)
{
    if (config == NULL)
    {
        return -1;
    }

    if (user_config != NULL)
    {
        *config = *user_config;
        return 0;
    }

    if (g_default_transport_config_valid != 0)
    {
        *config = g_default_transport_config;
        return 0;
    }

    virtio_mmio_init_config(config, virtio_mmio_get_base());
    return 0;
}

/**
 * 预分配 RX posted buffer 池。
 *
 * 使用场景：
 * 初始化成功建立 queue 后调用；为后续 RX ring 回填准备固定数量的 device-visible netbuf。
 */
static int virtio_net_init_buffers(virtio_net_device *dev)
{
    int i;

    for (i = 0; i < VIRTIO_NET_RX_BUFFERS; i++)
    {
        dev->rx_buffers[i] = uni_netbuf_alloc_ex(virtio_net_total_buffer_len(dev, VIRTIO_NET_MAX_PACKET_SIZE),
                                                 UNI_NETBUF_F_DEVICE_VISIBLE,
                                                 UNI_NETBUF_CLASS_RX_POSTED);
        if (dev->rx_buffers[i] == NULL)
        {
            return -1;
        }
        if (uni_netbuf_storage_size(dev->rx_buffers[i]) <
            virtio_net_total_buffer_len(dev, VIRTIO_NET_MAX_PACKET_SIZE))
        {
            return -1;
        }
    }

    return 0;
}

/**
 * 获取指定 virtqueue 的实际队列深度。
 *
 * 使用场景：
 * 初始化 RX/TX queue 前调用；AMP 模式下会根据硬件 `QUEUE_NUM_MAX`
 * 自动收缩到对端真实支持的深度。
 */
static uint32_t virtio_net_get_queue_size(const virtio_net_device *dev, uint32_t queue_idx)
{
    uint32_t queue_size = (queue_idx == VIRTIO_NET_RX_QUEUE) ? VIRTIO_NET_RX_QUEUE_SIZE : VIRTIO_NET_TX_QUEUE_SIZE;

    if ((dev != NULL) && (dev->transport.type == VIRTIO_TRANSPORT_AMP))
    {
        uint32_t queue_num_max = *(volatile uint32_t *)(dev->transport.base + VIRTIO_QUEUE_NUM_MAX(queue_idx));
        if ((queue_num_max != 0U) && (queue_num_max < queue_size))
        {
            queue_size = queue_num_max;
        }
    }

    return queue_size;
}

/**
 * 判断一段地址是否落在共享内存窗口内。
 *
 * 使用场景：
 * AMP 模式下做安全检查时调用，确保提交给后端的 RX/TX buffer
 * 真实位于 CP 可见的共享窗口里。
 */
static int virtio_net_ptr_overlaps_shm(const virtio_transport *transport, const void *ptr, size_t size)
{
    uintptr_t start;
    uintptr_t end;
    uintptr_t shm_start;
    uintptr_t shm_end;

    if ((transport == NULL) || (ptr == NULL) || (size == 0U))
    {
        return 0;
    }

    if ((transport->shm_base == 0U) || (transport->shm_size == 0U))
    {
        return 0;
    }

    start = (uintptr_t)ptr;
    end = start + size;
    shm_start = transport->shm_base;
    shm_end = shm_start + transport->shm_size;

    if ((end < start) || (shm_end < shm_start))
    {
        return 0;
    }

    return (start < shm_end) && (end > shm_start);
}

/**
 * 设置全局默认 transport 配置。
 *
 * 使用场景：
 * 板级代码在调用 `virtio_net_init()` 前预置默认 base、transport 类型和共享内存布局，
 * 后续未显式传参的实例都会复用这份配置。
 */
void virtio_net_set_default_transport_config(const virtio_transport_config *config)
{
    if (config == NULL)
    {
        virtio_net_clear_default_transport_config();
        return;
    }

    g_default_transport_config = *config;
    g_default_transport_config_valid = 1;
}

/**
 * 清空全局默认 transport 配置。
 *
 * 使用场景：
 * 测试切换 transport 参数或卸载板级默认设置时调用，避免后续实例继续继承旧配置。
 */
void virtio_net_clear_default_transport_config(void)
{
    memset(&g_default_transport_config, 0, sizeof(g_default_transport_config));
    g_default_transport_config_valid = 0;
}

/**
 * 回收已经被后端消费完成的 TX 描述符和 netbuf。
 *
 * 使用场景：
 * TX 提交前和中断处理时调用；它负责读取 used ring、释放 netbuf 引用并归还描述符链。
 */
static int virtio_net_tx_reclaim_one_locked(virtio_net_device *dev, uni_netbuf **released_netbuf)
{
    int desc_idx;
    uint32_t used_len;

    if (released_netbuf != NULL)
    {
        *released_netbuf = NULL;
    }

    desc_idx = virtqueue_get_buf(&dev->tx_queue, &used_len);
    if (desc_idx < 0)
    {
        return 0;
    }
    (void)used_len;

    if (((uint32_t)desc_idx < VIRTIO_NET_TX_QUEUE_SIZE) &&
        (dev->tx_buffers[desc_idx] != NULL))
    {
        if (released_netbuf != NULL)
        {
            *released_netbuf = dev->tx_buffers[desc_idx];
        }
        dev->tx_buffers[desc_idx] = NULL;
    }

    virtio_net_free_desc_chain(&dev->tx_queue, (uint16_t)desc_idx);
    return 1;
}

static void virtio_net_tx_reclaim(virtio_net_device *dev, uint8_t from_isr)
{
    uint32_t reclaimed = 0U;

    if ((dev == NULL) || (dev->initialized == 0))
    {
        return;
    }

    while (1)
    {
        uni_netbuf *released_netbuf = NULL;
        virtqueue_irq_state_t irq_state = virtqueue_lock_irqsave();
        int got_one = virtio_net_tx_reclaim_one_locked(dev, &released_netbuf);
        virtqueue_unlock_irqrestore(irq_state);

        if (got_one == 0)
        {
            break;
        }

        if (released_netbuf != NULL)
        {
            if (from_isr != 0U)
            {
                uni_netbuf_release_from_isr(released_netbuf);
            }
            else
            {
                uni_netbuf_release(released_netbuf);
            }
        }
        reclaimed++;
    }

    if (reclaimed != 0U)
    {
        dev->profile.tx_reclaim_runs++;
        dev->profile.tx_reclaim_descs += reclaimed;
    }
}

/**
 * 使用默认 transport 配置初始化 virtio-net 设备。
 *
 * 使用场景：
 * 常规启动路径调用；当板级已经通过默认配置完成 transport 注入时，
 * 这是最简的初始化入口。
 */
int virtio_net_init(virtio_net_device *dev)
{
    return virtio_net_init_with_config(dev, NULL);
}

/**
 * 按指定 transport 配置完成 virtio-net 全量初始化。
 *
 * 使用场景：
 * 需要显式指定 MMIO/AMP 参数、共享内存布局或队列对齐时调用；
 * 该函数会完成 feature 协商、queue 建立、RX pool 预填和 DRIVER_OK 上线。
 */
int virtio_net_init_with_config(virtio_net_device *dev, const virtio_transport_config *config)
{
    virtio_transport_config resolved_config;
    uint32_t dev_feat_sel0;
    uint32_t dev_feat_sel1 = 0U;
    uint32_t drv_feat_sel0 = 0U;
    uint32_t drv_feat_sel1 = 0U;
    uint32_t rx_queue_size;
    uint32_t tx_queue_size;
    int legacy;

    if (dev == NULL)
    {
        return -1;
    }

    memset(dev, 0, sizeof(*dev));
#if U560_NET_PATH_DIAG_ENABLE
    dev->rx_diag.stats.counter_hz = __get_CNTFRQ();
    dev->rx_diag.stats.posted_min = UINT32_MAX;
#endif
    dev->profile.init_count = 1U;

    if (virtio_net_prepare_transport_config(&resolved_config, config) != 0)
    {
        return -1;
    }

    if (uni_netbuf_init() != 0)
    {
        return -1;
    }

    if (virtio_transport_init(&dev->transport, &resolved_config) != 0)
    {
        return -1;
    }

    VIRTIO_INIT_LOG("virtio-net: transport=%s base=0x%08lx version=%lu device=%lu vendor=0x%08lx",
                    (resolved_config.type == VIRTIO_TRANSPORT_AMP) ? "amp" : "mmio",
                    (unsigned long)dev->transport.base,
                    (unsigned long)dev->transport.version,
                    (unsigned long)dev->transport.device_id,
                    (unsigned long)dev->transport.vendor_id);
    VIRTIO_INIT_LOG("virtio-net: dev=0x%08lx transport=0x%08lx shm=0x%08lx/0x%08lx",
                    (unsigned long)(uintptr_t)dev,
                    (unsigned long)(uintptr_t)&dev->transport,
                    (unsigned long)dev->transport.shm_base,
                    (unsigned long)dev->transport.shm_size);
    VIRTIO_INIT_LOG("virtio-net: ops=0x%08lx shadow=0x%08lx",
                    (unsigned long)(uintptr_t)dev->transport.ops,
                    (unsigned long)(uintptr_t)dev->transport.ops_shadow);

    if (virtio_net_ptr_overlaps_shm(&dev->transport, dev, sizeof(*dev)) != 0)
    {
        VIRTIO_INIT_LOG("virtio-net: device object overlaps shared memory window");
        virtio_transport_cleanup(&dev->transport);
        return -1;
    }

    if (dev->transport.device_id != VIRTIO_ID_NET)
    {
        virtio_transport_cleanup(&dev->transport);
        return -1;
    }

    legacy = (dev->transport.version == 1U) ? 1 : 0;
    dev->base = dev->transport.base;
    dev->version = dev->transport.version;
    dev->regs = (virtio_regs *)dev->transport.base;

    virtio_transport_set_status(&dev->transport, 0U);
    virtio_transport_set_status(&dev->transport, VIRTIO_STATUS_ACKNOWLEDGE);
    virtio_transport_set_status(&dev->transport, VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER);

    dev_feat_sel0 = virtio_transport_read_device_features(&dev->transport, 0U);

    if (legacy == 0)
    {
        dev_feat_sel1 = virtio_transport_read_device_features(&dev->transport, 1U);
        if ((dev_feat_sel1 & 0x1U) == 0U)
        {
            virtio_net_set_failed(dev);
            virtio_transport_cleanup(&dev->transport);
            return -1;
        }

        drv_feat_sel1 |= 0x1U;
        dev->features |= VIRTIO_F_VERSION_1_BIT;
    }

    if ((dev_feat_sel0 & VIRTIO_NET_F_MAC) != 0U)
    {
        drv_feat_sel0 |= VIRTIO_NET_F_MAC;
        dev->features |= VIRTIO_NET_F_MAC;
    }

    if ((dev_feat_sel0 & VIRTIO_NET_F_MRG_RXBUF) != 0U)
    {
        drv_feat_sel0 |= VIRTIO_NET_F_MRG_RXBUF;
        dev->features |= VIRTIO_NET_F_MRG_RXBUF;
    }

    virtio_transport_write_driver_features(&dev->transport, 0U, drv_feat_sel0);
    if (legacy == 0)
    {
        virtio_transport_write_driver_features(&dev->transport, 1U, drv_feat_sel1);
    }

    VIRTIO_INIT_LOG("virtio-net: dev_features lo=0x%08lx hi=0x%08lx drv_features lo=0x%08lx hi=0x%08lx",
                    (unsigned long)dev_feat_sel0,
                    (unsigned long)dev_feat_sel1,
                    (unsigned long)drv_feat_sel0,
                    (unsigned long)drv_feat_sel1);

    virtio_transport_set_status(&dev->transport,
                                virtio_transport_get_status(&dev->transport) | VIRTIO_STATUS_FEATURES_OK);
    if ((virtio_transport_get_status(&dev->transport) & VIRTIO_STATUS_FEATURES_OK) == 0U)
    {
        virtio_net_set_failed(dev);
        virtio_transport_cleanup(&dev->transport);
        return -1;
    }

    if ((dev->features & VIRTIO_NET_F_MAC) != 0U)
    {
        virtio_transport_read_config(&dev->transport, 0U, dev->mac, sizeof(dev->mac));
    }

    dev->hdr_len = virtio_net_get_hdr_len(dev);
    rx_queue_size = virtio_net_get_queue_size(dev, VIRTIO_NET_RX_QUEUE);
    tx_queue_size = virtio_net_get_queue_size(dev, VIRTIO_NET_TX_QUEUE);

    VIRTIO_INIT_LOG("virtio-net: mac=%02x:%02x:%02x:%02x:%02x:%02x hdr_len=%u queue rx=%lu tx=%lu",
                    dev->mac[0], dev->mac[1], dev->mac[2],
                    dev->mac[3], dev->mac[4], dev->mac[5],
                    (unsigned int)dev->hdr_len,
                    (unsigned long)rx_queue_size,
                    (unsigned long)tx_queue_size);

    if (virtqueue_init(&dev->rx_queue,
                       &dev->transport,
                       VIRTIO_NET_RX_QUEUE,
                       rx_queue_size,
                       dev->transport.queue_align) != 0)
    {
        virtio_net_set_failed(dev);
        virtio_net_cleanup(dev);
        return -1;
    }

    if (virtio_transport_setup_queue(&dev->transport, VIRTIO_NET_RX_QUEUE, &dev->rx_queue) != 0)
    {
        virtio_net_set_failed(dev);
        virtio_net_cleanup(dev);
        return -1;
    }

    if (virtqueue_init(&dev->tx_queue,
                       &dev->transport,
                       VIRTIO_NET_TX_QUEUE,
                       tx_queue_size,
                       dev->transport.queue_align) != 0)
    {
        virtio_net_set_failed(dev);
        virtio_net_cleanup(dev);
        return -1;
    }

    if (virtio_transport_setup_queue(&dev->transport, VIRTIO_NET_TX_QUEUE, &dev->tx_queue) != 0)
    {
        virtio_net_set_failed(dev);
        virtio_net_cleanup(dev);
        return -1;
    }

    /* On AMP, split vrings live in TOPRAM while packet buffers must come from
     * the shared DRAM window visible to the CP backend. Repoint allocations
     * after queue setup so rx/tx buffers do not exhaust the tiny vring area.
     */
    if ((dev->transport.type == VIRTIO_TRANSPORT_AMP) &&
        (dev->transport.shm_base != 0U) &&
        (dev->transport.shm_size != 0U))
    {
        dev->transport.alloc_base = dev->transport.shm_base;
        dev->transport.alloc_size = dev->transport.shm_size;
        dev->transport.alloc_offset = 0U;
        VIRTIO_INIT_LOG("virtio-net: amp buffer alloc shm=0x%08lx/0x%08lx",
                        (unsigned long)dev->transport.alloc_base,
                        (unsigned long)dev->transport.alloc_size);
    }

    if (virtio_net_init_buffers(dev) != 0)
    {
        virtio_net_set_failed(dev);
        virtio_net_cleanup(dev);
        return -1;
    }

    if (virtio_net_fill_rx_buffers(dev) < 0)
    {
        virtio_net_set_failed(dev);
        virtio_net_cleanup(dev);
        return -1;
    }

    virtio_transport_set_status(&dev->transport,
                                virtio_transport_get_status(&dev->transport) | VIRTIO_STATUS_DRIVER_OK);
    virtqueue_kick(&dev->rx_queue);

    dev->status = (uint16_t)virtio_transport_get_status(&dev->transport);
    dev->profile.rx_avail_window_min =
        (uint16_t)(dev->rx_queue.avail_idx_shadow - dev->rx_queue.used->idx);
    dev->profile.tx_free_window_min = dev->tx_queue.num_free;
    dev->initialized = 1;
    VIRTIO_INIT_LOG("virtio-net: init done status=0x%08lx",
                    (unsigned long)virtio_transport_get_status(&dev->transport));
    return 0;
}

/**
 * 清理 virtio-net 设备并释放全部本地资源。
 *
 * 使用场景：
 * 初始化中途失败回滚、设备下线或系统关机时调用；
 * 它会撤销 queue、释放 RX/TX netbuf 并清掉 transport 状态。
 */
void virtio_net_cleanup(virtio_net_device *dev)
{
    int i;

    if (dev == NULL)
    {
        return;
    }

    if (dev->transport.ops != NULL)
    {
        virtio_transport_set_status(&dev->transport, 0U);
    }

    if (dev->rx_pending != NULL)
    {
        uni_netbuf_release(dev->rx_pending);
        dev->rx_pending = NULL;
    }
    for (i = 0; i < VIRTIO_NET_RX_BUFFERS; i++)
    {
        if (dev->rx_buffers[i] != NULL)
        {
            uni_netbuf_release(dev->rx_buffers[i]);
            dev->rx_buffers[i] = NULL;
        }
    }

    for (i = 0; i < VIRTIO_NET_RX_QUEUE_SIZE; i++)
    {
        if (dev->rx_desc_buffers[i] != NULL)
        {
            uni_netbuf_release(dev->rx_desc_buffers[i]);
            dev->rx_desc_buffers[i] = NULL;
        }
    }

    for (i = 0; i < VIRTIO_NET_TX_QUEUE_SIZE; i++)
    {
        if (dev->tx_buffers[i] != NULL)
        {
            uni_netbuf_release(dev->tx_buffers[i]);
            dev->tx_buffers[i] = NULL;
        }
    }

    virtqueue_free(&dev->rx_queue);
    virtqueue_free(&dev->tx_queue);
    virtio_transport_cleanup(&dev->transport);
    memset(dev, 0, sizeof(*dev));
}

/**
 * 导出当前协商得到的 MAC 地址。
 *
 * 使用场景：
 * netif 创建后需要向 lwIP、桥接层或诊断界面暴露后端 MAC 时调用。
 */
void virtio_net_get_mac(virtio_net_device *dev, uint8_t *mac)
{
    if ((dev != NULL) && (mac != NULL))
    {
        memcpy(mac, dev->mac, 6U);
    }
}

/**
 * 打印最基本的 TX/RX 统计。
 *
 * 使用场景：
 * CLI 调试或 bring-up 期间快速查看设备是否在收发包、是否累计错误时调用。
 */
void virtio_net_print_stats(virtio_net_device *dev)
{
    if (dev == NULL)
    {
        return;
    }

    printf("virtio-net statistics:\r\n");
    printf("  TX packets: %lu\r\n", (unsigned long)dev->tx_packets);
    printf("  RX packets: %lu\r\n", (unsigned long)dev->rx_packets);
    printf("  TX errors:  %lu\r\n", (unsigned long)dev->tx_errors);
    printf("  RX errors:  %lu\r\n", (unsigned long)dev->rx_errors);
}

/**
 * 采集一份完整的 profile 快照。
 *
 * 使用场景：
 * `virtio-info`、USB diag、netbuf telemetry 或离线性能分析需要读取
 * 当前设备状态时调用。
 */
void virtio_net_get_profile_snapshot(const virtio_net_device *dev, virtio_net_profile_snapshot *snapshot)
{
    if (snapshot == NULL)
    {
        return;
    }

    memset(snapshot, 0, sizeof(*snapshot));
    if (dev == NULL)
    {
        return;
    }

    snapshot->initialized = (uint32_t)((dev->initialized != 0) ? 1U : 0U);
    snapshot->tx_packets = dev->tx_packets;
    snapshot->rx_packets = dev->rx_packets;
    {
        virtqueue_irq_state_t irq_state = virtqueue_lock_irqsave();
        snapshot->rx_seen_packets = dev->rx_seen_packets;
        snapshot->rx_seen_bytes = dev->rx_seen_bytes;
        virtqueue_unlock_irqrestore(irq_state);
    }
    snapshot->tx_errors = dev->tx_errors;
    snapshot->rx_errors = dev->rx_errors;
    snapshot->rx_arp = dev->rx_arp;
    snapshot->rx_ip = dev->rx_ip;
    snapshot->rx_other = dev->rx_other;
    snapshot->features = dev->features;
    snapshot->hdr_len = dev->hdr_len;
    memcpy(snapshot->mac, dev->mac, sizeof(snapshot->mac));
    snapshot->status = dev->status;
    snapshot->profile = dev->profile;
#if U560_NET_PATH_DIAG_ENABLE
    {
        virtqueue_irq_state_t irq_state = virtqueue_lock_irqsave();
        snapshot->rx_diag = dev->rx_diag.stats;
        virtqueue_unlock_irqrestore(irq_state);
    }
#endif
}

void virtio_net_get_window_low(virtio_net_device *dev, uint32_t *rx_avail, uint32_t *tx_free)
{
    virtqueue_irq_state_t irq;

    if (dev == NULL) return;
    irq = virtqueue_lock_irqsave();
    if (rx_avail != NULL) *rx_avail = dev->profile.rx_avail_window_min;
    if (tx_free != NULL) *tx_free = dev->profile.tx_free_window_min;
    dev->profile.rx_avail_window_min =
        (uint16_t)(dev->rx_queue.avail_idx_shadow - dev->rx_queue.used->idx);
    dev->profile.tx_free_window_min = dev->tx_queue.num_free;
    virtqueue_unlock_irqrestore(irq);
}

/**
 * 发送一个已经由调用者持有并布局完成的 uni_netbuf。
 *
 * 使用场景：
 * zero-copy 或半零拷贝路径调用；调用者已经准备好 device-visible buffer，
 * 本函数只负责补 virtio 头、提交描述符并把所有权转交给 TX reclaim。
 */
int virtio_net_tx_owned(virtio_net_device *dev, uni_netbuf *netbuf, uint32_t len)
{
    virtio_net_hdr *hdr;
    uint8_t *tx_buf;
    uint8_t *payload;
    uint16_t expected_head_idx;
    uint16_t required_descs;
    uint64_t addrs[2];
    uint32_t lens[2];
    uint16_t flags[2];
    uint16_t head_idx;
    uint32_t tx_len;
    int ret;
    virtqueue_irq_state_t irq_state;

    if ((dev == NULL) || (dev->initialized == 0) || (netbuf == NULL) || (len == 0U))
    {
        return -1;
    }

    if (len > VIRTIO_NET_MAX_PACKET_SIZE)
    {
        dev->tx_errors++;
        return -1;
    }

    tx_buf = uni_netbuf_phys_data(netbuf);
    if ((tx_buf == NULL) ||
        (uni_netbuf_phys_capacity(netbuf) < ((uint32_t)dev->hdr_len + len)))
    {
        dev->tx_errors++;
        return -1;
    }

    tx_len = (len < 60U) ? 60U : len;
    if (uni_netbuf_phys_capacity(netbuf) < ((uint32_t)dev->hdr_len + tx_len))
    {
        dev->tx_errors++;
        return -1;
    }

    payload = uni_netbuf_data(netbuf);
    if (payload == NULL)
    {
        dev->tx_errors++;
        return -1;
    }

    /* Make the whole destination span (header + payload + pad) writable
     * before any store, growing the dirty prefix only to the written
     * extent; then sync exactly the source bytes the memmove reads. */
    uni_netbuf_cpu_write_range_len(tx_buf, dev->hdr_len + tx_len);
    if (payload != (tx_buf + dev->hdr_len))
    {
        uni_netbuf_cpu_read_range_len(payload, len);
        memmove(tx_buf + dev->hdr_len, payload, len);
    }
    if (tx_len > len)
    {
        memset(tx_buf + dev->hdr_len + len, 0, tx_len - len);
    }

    /* Relocate before writing the transport header: a source frame can start
     * inside the destination header, and invalidation must precede any CPU
     * stores that could share its boundary cacheline. */
    hdr = (virtio_net_hdr *)tx_buf;
    memset(hdr, 0, dev->hdr_len);
    hdr->gso_type = VIRTIO_NET_HDR_GSO_NONE;
    if ((dev->features & VIRTIO_NET_F_MRG_RXBUF) != 0U ||
        dev->transport.type == VIRTIO_TRANSPORT_AMP)
    {
        hdr->num_buffers = 1U;
    }

    uni_netbuf_reset(netbuf,
                     (uint16_t)(uni_netbuf_pad_size(netbuf) + dev->hdr_len),
                     (uint16_t)len);
    virtio_net_cache_clean_payload(netbuf, tx_buf, dev->hdr_len + tx_len);

    virtio_net_tx_reclaim(dev, 0U);

    irq_state = virtqueue_lock_irqsave();

    if (dev->tx_queue.num_free < dev->profile.tx_free_window_min)
        dev->profile.tx_free_window_min = dev->tx_queue.num_free;

    required_descs = (dev->transport.type == VIRTIO_TRANSPORT_AMP) ? 1U : 2U;
    if (dev->tx_queue.num_free < required_descs)
    {
        virtio_net_tx_kick_pending_locked(dev);
        dev->tx_errors++;
        dev->profile.tx_no_desc_count++;
        virtqueue_unlock_irqrestore(irq_state);
        return VIRTIO_NET_TX_NO_DESC;
    }

    expected_head_idx = dev->tx_queue.free_head;
    if ((expected_head_idx >= dev->tx_queue.num) || (expected_head_idx >= VIRTIO_NET_TX_QUEUE_SIZE))
    {
        dev->tx_errors++;
        dev->profile.tx_bad_head_count++;
        virtio_net_record_guard(dev,
                                VIRTIO_NET_GUARD_TX_BAD_HEAD,
                                expected_head_idx,
                                dev->tx_queue.num);
        virtqueue_unlock_irqrestore(irq_state);
        return -1;
    }

    if (dev->tx_buffers[expected_head_idx] != NULL)
    {
        dev->tx_errors++;
        dev->profile.tx_bad_head_count++;
        virtio_net_record_guard(dev,
                                VIRTIO_NET_GUARD_TX_BAD_HEAD,
                                expected_head_idx,
                                dev->tx_queue.last_used_idx);
        virtqueue_unlock_irqrestore(irq_state);
        return -1;
    }

    if (dev->transport.type == VIRTIO_TRANSPORT_AMP)
    {
        ret = virtqueue_add_buf(&dev->tx_queue,
                                virtio_transport_device_addr(&dev->transport, tx_buf),
                                dev->hdr_len + tx_len,
                                0U,
                                &head_idx);
    }
    else
    {
        addrs[0] = virtio_transport_device_addr(&dev->transport, hdr);
        lens[0] = dev->hdr_len;
        flags[0] = 0U;
        addrs[1] = virtio_transport_device_addr(&dev->transport, tx_buf + dev->hdr_len);
        lens[1] = tx_len;
        flags[1] = 0U;

        ret = virtqueue_add_chain(&dev->tx_queue, addrs, lens, flags, 2U, &head_idx);
    }

    if ((ret != 0) || (head_idx != expected_head_idx))
    {
        dev->tx_errors++;
        dev->profile.tx_add_fail_count++;
        virtio_net_record_guard(dev,
                                VIRTIO_NET_GUARD_TX_ADD_FAIL,
                                (uint32_t)expected_head_idx,
                                (ret != 0) ? 0xFFFFFFFFU : (uint32_t)head_idx);
        virtqueue_unlock_irqrestore(irq_state);
        return -1;
    }

    if (dev->tx_queue.num_free < dev->profile.tx_free_window_min)
        dev->profile.tx_free_window_min = dev->tx_queue.num_free;

    dev->tx_buffers[expected_head_idx] = netbuf;
    virtqueue_unlock_irqrestore(irq_state);

    /* Reserved descriptors cannot complete until published to avail. */
    uni_netbuf_track_direction(netbuf, UNI_NETBUF_DIR_UP);
    uni_netbuf_set_live_owner(netbuf, UNI_NETBUF_OWNER_VIRTIO);

    irq_state = virtqueue_lock_irqsave();
    virtqueue_push_avail(&dev->tx_queue, expected_head_idx);
    dev->tx_kick_pending++;
    if ((dev->tx_kick_batch_owner == 0U) ||
        (dev->tx_kick_batch_owner != (uintptr_t)xTaskGetCurrentTaskHandle()) ||
        (dev->tx_queue.num_free < required_descs) ||
        (dev->tx_kick_pending >= 32U)) {
        virtio_net_tx_kick_pending_locked(dev);
    }
    virtqueue_unlock_irqrestore(irq_state);

    dev->tx_packets++;
    dev->profile.last_tx_len = tx_len;
    return 0;
}

/**
 * 发送一段普通线性数据。
 *
 * 使用场景：
 * 调用方只有 `data + len`，没有现成 uni_netbuf 时使用；
 * 本函数会先申请 netbuf、拷贝 payload，再复用 `virtio_net_tx_owned()` 提交。
 */
int virtio_net_tx(virtio_net_device *dev, const uint8_t *data, uint32_t len)
{
    uni_netbuf *netbuf;
    uint8_t *payload;
    int ret;

    if ((dev == NULL) || (dev->initialized == 0) || (data == NULL) || (len == 0U))
    {
        return -1;
    }

    netbuf = uni_netbuf_alloc_ex(virtio_net_total_buffer_len(dev, len),
                                 UNI_NETBUF_F_DEVICE_VISIBLE |
                                 UNI_NETBUF_F_PREFER_NORMAL,
                                 UNI_NETBUF_CLASS_FAST_FORWARD);
    if (netbuf == NULL)
    {
        dev->tx_errors++;
        virtio_net_record_guard(dev, VIRTIO_NET_GUARD_TX_ALLOC_FAIL, len, dev->hdr_len);
        return -1;
    }

    uni_netbuf_reset(netbuf,
                     (uint16_t)(uni_netbuf_pad_size(netbuf) + dev->hdr_len),
                     (uint16_t)len);
    payload = uni_netbuf_data(netbuf);
    if (payload == NULL)
    {
        uni_netbuf_release(netbuf);
        dev->tx_errors++;
        return -1;
    }

    memcpy(payload, data, len);
    ret = virtio_net_tx_owned(dev, netbuf, len);
    if (ret != 0)
    {
        uni_netbuf_release(netbuf);
    }

    return ret;
}

/**
 * 把一个 RX posted netbuf 回填到 RX queue。
 *
 * 使用场景：
 * 初始化预填、RX 取包后的 replacement 回填、以及错误恢复时都会调用，
 * 它负责把 buffer 挂回给后端继续写入。
 */
static int virtio_net_submit_rx_buffer_locked(virtio_net_device *dev,
                                              uni_netbuf *netbuf,
                                              uint8_t *storage,
                                              uint32_t buf_len)
{
    uint16_t desc_idx;

    /* 从 RX queue 空闲链表中分配一个描述符 */
    desc_idx = virtqueue_alloc_desc(&dev->rx_queue);
    if (desc_idx == 0xFFFFU)
    {
        return -1;
    }

    /* 填充描述符：后端可写入的缓冲区地址、长度、只写标记 */
    dev->rx_queue.desc[desc_idx].addr = virtio_transport_device_addr(&dev->transport, storage);
    dev->rx_queue.desc[desc_idx].len = buf_len;
    dev->rx_queue.desc[desc_idx].flags = VIRTQ_DESC_F_WRITE;
    dev->rx_queue.desc[desc_idx].next = 0U;
    /* 记录 netbuf 归属，供 RX 取包时回找 */
    dev->rx_desc_buffers[desc_idx] = netbuf;
    /* 将描述符推入 avail ring，通知后端有新缓冲区可用 */
    virtqueue_push_avail(&dev->rx_queue, desc_idx);
    return 0;
}

static int virtio_net_submit_rx_buffer(virtio_net_device *dev, uni_netbuf *netbuf)
{
    uint8_t *storage;
    uint32_t buf_len;
    int ret;
    virtqueue_irq_state_t irq_state;

    if ((dev == NULL) || (netbuf == NULL))
    {
        return -1;
    }

    /* 获取 netbuf 物理地址和所需缓冲区总长度 */
    storage = uni_netbuf_phys_data(netbuf);
    buf_len = (uint32_t)dev->hdr_len + VIRTIO_NET_MAX_PACKET_SIZE;
    if ((storage == NULL) || (uni_netbuf_phys_capacity(netbuf) < buf_len))
    {
        return -1;
    }

    /* 重置 netbuf data 指针：跳过 pad + hdr_len，payload 从头开始 */
    uni_netbuf_reset(netbuf,
                     (uint16_t)(uni_netbuf_pad_size(netbuf) + dev->hdr_len),
                     0U);
    /* Drain prior CPU writes before CP ownership; pure DMA recycling is header-only. */
    uni_netbuf_dma_rx_prepare(netbuf);

    /* 关中断保护，将描述符写入 RX queue */
    irq_state = virtqueue_lock_irqsave();
    ret = virtio_net_submit_rx_buffer_locked(dev, netbuf, storage, buf_len);
    virtqueue_unlock_irqrestore(irq_state);
    if (ret == 0)
    {
        /* 成功后标记 netbuf 归属 virtio 后端 */
        uni_netbuf_set_live_owner(netbuf, UNI_NETBUF_OWNER_VIRTIO);
    }

    return ret;
}

/**
 * 批量把预分配的 RX pool 填入 RX queue。
 *
 * 使用场景：
 * 初始化阶段首次灌满 RX ring 时调用；成功后会统一 kick 一次通知后端开始投递。
 */
static int virtio_net_fill_rx_buffers(virtio_net_device *dev)
{
    int count = 0;
    int i;

    if (dev == NULL)
    {
        return -1;
    }

    for (i = 0; i < VIRTIO_NET_RX_BUFFERS; i++)
    {
        if (dev->rx_buffers[i] == NULL)
        {
            continue;
        }

        if (virtio_net_submit_rx_buffer(dev, dev->rx_buffers[i]) != 0)
        {
            break;
        }

        dev->rx_buffers[i] = NULL;
        count++;
    }

    if (count > 0)
    {
        dev->profile.rx_refill_count += (uint32_t)count;
        dev->profile.rx_refill_kicks++;
        virtqueue_kick(&dev->rx_queue);
    }

    return count;
}

/**
 * 记录一次成功回填，并按需执行自限 kick。
 *
 * 使用场景：
 * rx_take 的成功路径和错误回收路径每次向 avail ring 回填一个 buffer 后调用。
 * kick 被推迟到累计 VIRTIO_NET_RX_REFILL_KICK_BATCH 次或 drain 结束后的
 * virtio_net_rx_kick_flush()，把每包一次的 kick/寄存器写降为每批一次。
 */
static void virtio_net_rx_note_refill(virtio_net_device *dev)
{
    dev->profile.rx_refill_count++;
    dev->rx_refill_pending++;
    if (dev->rx_refill_pending >= VIRTIO_NET_RX_REFILL_KICK_BATCH)
    {
        dev->rx_refill_pending = 0U;
        dev->profile.rx_refill_kicks++;
        virtqueue_kick(&dev->rx_queue);
    }
}

/**
 * 把累计的 RX 回填一次性 kick 给后端。
 *
 * 使用场景：
 * 上层 drain 循环（virtio_netif_input_task 的内层 while）退出时调用，
 * 保证本批取走的每个 buffer 都已回填并通知后端。
 */
void virtio_net_rx_kick_flush(virtio_net_device *dev)
{
    if ((dev == NULL) || (dev->initialized == 0) || (dev->rx_refill_pending == 0U))
    {
        return;
    }

    dev->rx_refill_pending = 0U;
    dev->profile.rx_refill_kicks++;
    virtqueue_kick(&dev->rx_queue);
}

int virtio_net_rx_pending(const virtio_net_device *dev)
{
    if ((dev == NULL) || (dev->initialized == 0))
    {
        return 0;
    }

    /* used ring 位于非缓存共享内存，直接读取即为最新值；last_used_idx 仅由
     * 任务侧 rx_take 更新，16 位对齐读原子。 */
    return (dev->rx_queue.used->idx != dev->rx_queue.last_used_idx) ? 1 : 0;
}

/* Keep failed reposts owned until a later retry or device cleanup. */
static int virtio_net_rx_repost(virtio_net_device *dev, uni_netbuf *nb)
{
    if (virtio_net_submit_rx_buffer(dev, nb) != 0)
    {
        dev->rx_pending = nb;
        dev->rx_errors++;
        if ((dev->rx_errors & (dev->rx_errors - 1U)) == 0U)
            printf("virtio RX repost failed: errors=%lu\r\n", (unsigned long)dev->rx_errors);
        return VIRTIO_RX_ERROR;
    }
    dev->rx_pending = NULL;
    dev->rx_refill_needed = 0U;
    virtio_net_rx_note_refill(dev);
    return VIRTIO_RX_DROPPED;
}

/* Only VIRTIO_RX_PACKET transfers ownership to the caller. */
int virtio_net_rx_take_admit(virtio_net_device *dev, uni_netbuf **netbuf,
                             uint8_t **payload, uint32_t *len,
                             virtio_rx_admit_fn admit, void *arg)
{
    uint32_t used_len, data_len, guard_before;
    int idx, allowed = 1;
    uni_netbuf *nb, *replacement;
    uint8_t *storage;
    virtqueue_irq_state_t irq;
    if (dev == NULL || !dev->initialized || netbuf == NULL || payload == NULL || len == NULL)
        return VIRTIO_RX_ERROR;
    *netbuf = NULL;
    if (dev->rx_refill_needed && dev->rx_pending == NULL)
    {
        dev->rx_pending = uni_netbuf_alloc_main_only_ex(
            virtio_net_total_buffer_len(dev, VIRTIO_NET_MAX_PACKET_SIZE),
            UNI_NETBUF_F_DEVICE_VISIBLE, UNI_NETBUF_CLASS_RX_POSTED);
        if (dev->rx_pending == NULL) return VIRTIO_RX_RETRY;
    }
    if (dev->rx_pending != NULL && virtio_net_rx_repost(dev, dev->rx_pending) == VIRTIO_RX_ERROR)
        return VIRTIO_RX_ERROR;
    irq = virtqueue_lock_irqsave();
    guard_before = dev->rx_queue.profile.guard_fail_count;
    idx = virtqueue_get_buf(&dev->rx_queue, &used_len);
    {
        uint16_t avail = (uint16_t)(dev->rx_queue.avail_idx_shadow - dev->rx_queue.used->idx);
        if (avail < dev->profile.rx_avail_window_min)
            dev->profile.rx_avail_window_min = avail;
    }
#if U560_NET_PATH_DIAG_ENABLE
    {
        /* Reuse the index that get_buf already invalidated/read; no extra
         * shared-ring invalidate or USB-ISR access to the virtio queue. */
        uint16_t observed_used = idx >= 0 ?
            dev->rx_queue.profile.last_seen_used_idx : dev->rx_queue.used->idx;
        unsigned pending = (uint16_t)(observed_used - dev->rx_queue.last_used_idx +
                                     (idx >= 0 ? 1U : 0U));
        virtio_net_rx_diag_take(&dev->rx_diag,
            dev->rx_diag.irq_pending ? __get_CNTPCT() : 0U, pending,
            (uint16_t)(dev->rx_queue.avail_idx_shadow - observed_used),
            idx >= 0);
    }
#endif
    if (idx < 0)
    {
        virtqueue_unlock_irqrestore(irq);
        return dev->rx_queue.profile.guard_fail_count == guard_before ? VIRTIO_RX_EMPTY : VIRTIO_RX_ERROR;
    }
    nb = dev->rx_desc_buffers[idx];
    dev->rx_desc_buffers[idx] = NULL;
    virtqueue_free_desc(&dev->rx_queue, (uint16_t)idx);
    virtqueue_unlock_irqrestore(irq);
    if (nb == NULL)
    {
        dev->rx_errors++;
        dev->profile.rx_bad_desc_count++;
        virtio_net_record_guard(dev, VIRTIO_NET_GUARD_RX_BAD_DESC, (uint32_t)idx, used_len);
        uni_netbuf_note_direction_drop(UNI_NETBUF_DIR_DOWN);
        if ((dev->rx_errors & (dev->rx_errors - 1U)) == 0U)
            printf("virtio RX missing buffer: desc=%d\r\n", idx);
        dev->rx_refill_needed = 1U;
        return VIRTIO_RX_ERROR;
    }
    storage = uni_netbuf_phys_data(nb);
    if (used_len < dev->hdr_len || used_len - dev->hdr_len > VIRTIO_NET_MAX_PACKET_SIZE ||
        used_len > uni_netbuf_phys_capacity(nb) || storage == NULL ||
        (dev->transport.type == VIRTIO_TRANSPORT_AMP &&
         !virtio_net_ptr_overlaps_shm(&dev->transport, storage, used_len) &&
         !uni_netbuf_cp_ext_contains(storage, used_len)))
    {
        dev->rx_errors++;
        dev->profile.rx_bad_used_len_count++;
        virtio_net_record_guard(dev, VIRTIO_NET_GUARD_RX_BAD_USED_LEN, used_len, dev->hdr_len);
        uni_netbuf_note_direction_drop(UNI_NETBUF_DIR_DOWN);
        if ((dev->rx_errors & (dev->rx_errors - 1U)) == 0U)
            printf("virtio RX invalid buffer: desc=%d len=%lu\r\n", idx, (unsigned long)used_len);
        return virtio_net_rx_repost(dev, nb);
    }
    data_len = used_len - dev->hdr_len;
    {
        virtqueue_irq_state_t irq_state = virtqueue_lock_irqsave();
        dev->rx_seen_packets++;
        dev->rx_seen_bytes += data_len;
        virtqueue_unlock_irqrestore(irq_state);
    }
    uni_netbuf_dma_rx_complete(nb, uni_netbuf_pad_size(nb) + dev->hdr_len, data_len);
    uni_netbuf_reset(nb, (uint16_t)(uni_netbuf_pad_size(nb) + dev->hdr_len), (uint16_t)data_len);
    if (admit != NULL) allowed = admit(arg, uni_netbuf_data(nb), data_len, VIRTIO_RX_CHECK);
    if (!allowed)
    {
        uni_netbuf_note_direction_drop(UNI_NETBUF_DIR_DOWN);
        return virtio_net_rx_repost(dev, nb);
    }
    replacement = uni_netbuf_alloc_main_only_ex(
        virtio_net_total_buffer_len(dev, VIRTIO_NET_MAX_PACKET_SIZE),
        UNI_NETBUF_F_DEVICE_VISIBLE, UNI_NETBUF_CLASS_RX_POSTED);
    if (replacement == NULL)
    {
        if (allowed)
        {
            dev->profile.rx_refill_alloc_fail_count++;
            if (allowed == VIRTIO_RX_ADMIT_ACK)
            {
                uni_netbuf *ack = NULL;
                dev->profile.rx_ack_rescue_attempts++;
                if (data_len > U560_VIRTIO_NETBUF_ACK_SLOT_SIZE - UNI_NETBUF_FRONT_PAD)
                    dev->profile.rx_ack_rescue_oversize++;
                else
                {
                    ack = uni_netbuf_alloc_ack(data_len);
                    if (ack == NULL) dev->profile.rx_ack_rescue_empty++;
                }
                if (ack != NULL)
                {
                    /* Copy the complete ACK before repost can hand nb to CP.
                     * ACK storage stays AP-owned through USB completion. */
                    uni_netbuf_cpu_read_range_len(uni_netbuf_data(nb), data_len);
                    memcpy(uni_netbuf_data(ack), uni_netbuf_data(nb), data_len);
                    uni_netbuf_note_memcpy(data_len);
                    if (virtio_net_rx_repost(dev, nb) == VIRTIO_RX_ERROR)
                    {
                        dev->profile.rx_ack_rescue_repost_fail++;
                        uni_netbuf_release(ack);
                        uni_netbuf_note_direction_drop(UNI_NETBUF_DIR_DOWN);
                        return VIRTIO_RX_ERROR;
                    }
                    nb = ack;
                    dev->profile.rx_ack_rescue_ok++;
                    goto deliver_packet;
                }
            }
        }
        /* Preserve master: deliver nb and repay the refill before the next take. */
        dev->rx_refill_needed = 1U;
    }
    else
    {
        /* A failed replacement stays driver-owned without discarding nb. */
        (void)virtio_net_rx_repost(dev, replacement);
    }
deliver_packet:
    uni_netbuf_track_direction(nb, UNI_NETBUF_DIR_DOWN);
    *netbuf = nb;
    *payload = uni_netbuf_data(nb);
    *len = data_len;
    dev->rx_packets++;
    dev->profile.last_rx_len = data_len;
    return VIRTIO_RX_PACKET;
}

int virtio_net_rx_take(virtio_net_device *dev, uni_netbuf **netbuf,
                       uint8_t **payload, uint32_t *len)
{
    return virtio_net_rx_take_admit(dev, netbuf, payload, len, NULL, NULL);
}

/**
 * 从 RX queue 取包并拷贝到调用者提供的线性缓存。
 *
 * 使用场景：
 * 旧接口或简单调试路径不关心 netbuf 生命周期时调用；
 * 内部会走 `virtio_net_rx_take()`，然后做一次 payload 拷贝。
 */
int virtio_net_rx(virtio_net_device *dev, uint8_t *buffer, uint32_t *len)
{
    uni_netbuf *netbuf;
    uint8_t *payload;
    uint32_t rx_len;
    int ret;

    if ((buffer == NULL) || (len == NULL))
    {
        return -1;
    }

    ret = virtio_net_rx_take(dev, &netbuf, &payload, &rx_len);
    /* Flush recycled buffers even when no packet is returned. */
    virtio_net_rx_kick_flush(dev);
    if (ret != VIRTIO_RX_PACKET)
    {
        return -1;
    }

    uni_netbuf_cpu_read_all(netbuf);
    memcpy(buffer, payload, rx_len);
    *len = rx_len;
    uni_netbuf_release(netbuf);
    return 0;
}

/**
 * virtio-net 中断顶半部入口。
 *
 * 使用场景：
 * GIC/IRQ 回调直接调用；负责应答 transport 中断并把状态交给统一的中断处理函数。
 */
void virtio_net_isr(virtio_net_device *dev)
{
    uint32_t isr_status;

    if ((dev == NULL) || (dev->initialized == 0))
    {
        return;
    }

    isr_status = virtio_transport_ack_interrupt(&dev->transport);
    virtio_net_handle_interrupt_status(dev, isr_status);
}

/**
 * 处理已经读取出的 virtio 中断状态。
 *
 * 使用场景：
 * 中断顶半部或测试桩手动传入 `isr_status` 时调用；
 * 当前主要处理 VRING 完成中断并触发 TX reclaim，同时累计配置中断统计。
 */
void virtio_net_handle_interrupt_status(virtio_net_device *dev, uint32_t isr_status)
{
    if ((dev == NULL) || (dev->initialized == 0))
    {
        return;
    }

    dev->profile.irq_count++;
    dev->profile.last_irq_status = isr_status;
    if ((isr_status & (VIRTIO_INTERRUPT_VRING | VIRTIO_AMP_INT_VRING)) != 0U)
    {
        uint16_t avail = (uint16_t)(dev->rx_queue.avail_idx_shadow - dev->rx_queue.used->idx);
        if (avail < dev->profile.rx_avail_window_min)
            dev->profile.rx_avail_window_min = avail;
        dev->profile.vring_irq_count++;
#if U560_NET_PATH_DIAG_ENABLE
        virtio_net_rx_diag_irq(&dev->rx_diag, __get_CNTPCT());
#endif
        virtio_net_tx_reclaim(dev, 1U);
    }

    if ((isr_status & (VIRTIO_INTERRUPT_CONFIG | VIRTIO_AMP_INT_CONFIG)) != 0U)
    {
        dev->profile.config_irq_count++;
    }
}
