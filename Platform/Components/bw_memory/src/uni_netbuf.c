/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : uni_netbuf.c
Description : Shared network packet buffer management.
History:
***************************************************************************/

#include "uni_netbuf.h"
#include "uni_netbuf_cp_ext.h"

#include <stddef.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "u560_addr.h"
#include "bsp_cache.h"
#include "bsp_mmu.h"

typedef struct
{
    uint32_t total;
    uint32_t free_count;
    uint32_t low_watermark;
    uint32_t window_low_watermark;
    uint32_t alloc_count;
    uint32_t free_ops;
    uint32_t alloc_fail_count;
} uni_netbuf_pool_stats;

typedef struct
{
    uint32_t in_use_total;
    uint32_t peak_in_use_total;
    uint32_t main_in_use;
    uint32_t peak_main_in_use;
    uint32_t normal_in_use;
    uint32_t peak_normal_in_use;
    uint32_t alloc_count;
    uint32_t free_ops;
    uint32_t alloc_fail_count;
} uni_netbuf_class_stats;

typedef struct
{
    uint32_t in_use_total;
    uint32_t peak_in_use_total;
    uint32_t main_in_use;
    uint32_t peak_main_in_use;
    uint32_t normal_in_use;
    uint32_t peak_normal_in_use;
} uni_netbuf_owner_stats;

typedef struct
{
    uint32_t main_in_use;
    uint32_t peak_main_in_use;
    uint32_t normal_in_use;
    uint32_t peak_normal_in_use;
} uni_netbuf_class_owner_stats;

typedef struct
{
    uint32_t prefer_normal_requests;
    uint32_t prefer_normal_hits;
    uint32_t prefer_normal_fallback_main;
    uint32_t normal_spare_hits;
    uint32_t direct_main_hits;
    uint32_t normal_only_requests;
    uint32_t normal_only_hits;
    uint32_t normal_only_fail;
    uint32_t cache_clean_ops;
    uint32_t cache_clean_bytes;
    uint32_t cache_invalidate_ops;
    uint32_t cache_invalidate_bytes;
    uint32_t cache_clean_invalidate_ops;
    uint32_t cache_clean_invalidate_bytes;
    uint32_t memcpy_ops;
    uint32_t memcpy_bytes;
    uint32_t tx_fallback_copy_ops;
    uint32_t tx_fallback_copy_bytes;
    uint32_t rx_fallback_copy_ops;
    uint32_t rx_fallback_copy_bytes;
} uni_netbuf_debug_stats;

typedef struct
{
    uni_netbuf *free_list;
    uni_netbuf_pool_stats stats;
} uni_netbuf_pool;

static uni_netbuf g_main_nodes[U560_VIRTIO_NETBUF_MAIN_COUNT];
static uni_netbuf g_normal_nodes[U560_VIRTIO_NETBUF_NORMAL_COUNT];
static uint8_t g_normal_storage[U560_VIRTIO_NETBUF_NORMAL_SIZE] __attribute__((aligned(64)));
static uni_netbuf g_ack_nodes[U560_VIRTIO_NETBUF_ACK_COUNT];
static uint8_t g_ack_storage[U560_VIRTIO_NETBUF_ACK_SIZE] __attribute__((aligned(64)));
typedef char ack_slot_has_frame_space[U560_VIRTIO_NETBUF_ACK_SLOT_SIZE > UNI_NETBUF_FRONT_PAD ? 1 : -1];
typedef char ack_slot_cache_aligned[U560_VIRTIO_NETBUF_ACK_SLOT_SIZE % 64U == 0U ? 1 : -1];
static uni_netbuf_direction_stats g_direction_stats[3];
static uni_netbuf_pool g_main_pool;
static uni_netbuf_pool g_normal_pool;
static uni_netbuf_pool g_ack_pool;
static uni_netbuf_class_stats g_class_stats[UNI_NETBUF_CLASS_COUNT];
static uni_netbuf_owner_stats g_owner_stats[UNI_NETBUF_OWNER_COUNT];
static uni_netbuf_class_owner_stats g_class_owner_stats[UNI_NETBUF_CLASS_COUNT][UNI_NETBUF_OWNER_COUNT];
static uni_netbuf_debug_stats g_debug_stats;
static int g_uni_netbuf_initialized = 0;
static uni_netbuf_cp_ext_diag g_cp_ext;
#if U560_CP_MAINBUF_EXT_SUPPORTED
static uni_netbuf *g_cp_ext_nodes;
static int g_cp_ext_installing;
#endif

static void uni_netbuf_class_on_alloc(uni_netbuf *node);
static void uni_netbuf_owner_on_add(uni_netbuf_class_t class_id,
                                    uni_netbuf_owner_t owner_id,
                                    uint8_t pool_id);
static void uni_netbuf_note_alloc_failure_locked(uni_netbuf_class_t class_id);
static void uni_netbuf_note_cache_op(uint32_t *ops_counter,
                                     uint32_t *bytes_counter,
                                     const uni_netbuf *netbuf,
                                     uint32_t len);
static void uni_netbuf_note_copy_op(uint32_t *ops_counter,
                                    uint32_t *bytes_counter,
                                    uint32_t len);

static uni_netbuf_class_t uni_netbuf_class_sanitize(uni_netbuf_class_t class_id)
{
    if (((uint32_t)class_id) >= ((uint32_t)UNI_NETBUF_CLASS_COUNT))
    {
        return UNI_NETBUF_CLASS_NORMAL_DATA;
    }

    return class_id;
}

static const char *g_uni_netbuf_class_names[UNI_NETBUF_CLASS_COUNT] =
{
    "rx_posted",
    "fast_forward",
    "normal_data",
    "control_critical",
};

static uni_netbuf_owner_t uni_netbuf_owner_sanitize(uni_netbuf_owner_t owner_id)
{
    if (((uint32_t)owner_id) >= ((uint32_t)UNI_NETBUF_OWNER_COUNT))
    {
        return UNI_NETBUF_OWNER_NONE;
    }

    return owner_id;
}

static const char *g_uni_netbuf_owner_names[UNI_NETBUF_OWNER_COUNT] =
{
    "none",
    "usb",
    "wifi",
    "virtio",
    "lwip",
    "app",
    "control",
};

static void uni_netbuf_sync_packet(uni_netbuf *netbuf)
{
    if (netbuf == NULL)
    {
        return;
    }

    netbuf->pkt_hdr.data_ptr = netbuf->storage + netbuf->data_offset;
    netbuf->pkt_hdr.data_len = netbuf->data_len;
#ifdef CONFIG_SDIO_ADMA
    netbuf->pkt_hdr.data_oprt = netbuf->pkt_hdr.data_ptr;
#endif
    if (netbuf->pkt_hdr.pkt_type == UNI_PKTTYPE_NULL)
    {
        netbuf->pkt_hdr.pkt_type = UNI_PKTTYPE_ETHER;
    }
    netbuf->pkt_hdr.frag_next = NULL;
}

static uni_netbuf *uni_netbuf_validate_ptr(uni_netbuf *candidate)
{
    uintptr_t addr;
    uintptr_t base;
    uintptr_t end;
    size_t stride;

    if (candidate == NULL)
    {
        return NULL;
    }

    addr = (uintptr_t)candidate;

    base = (uintptr_t)&g_main_nodes[0];
    end = (uintptr_t)(&g_main_nodes[0] + U560_VIRTIO_NETBUF_MAIN_COUNT);
    stride = sizeof(g_main_nodes[0]);
    if ((addr >= base) && (addr < end) && (((addr - base) % stride) == 0U))
    {
        return candidate;
    }

    base = (uintptr_t)&g_normal_nodes[0];
    end = (uintptr_t)(&g_normal_nodes[0] + U560_VIRTIO_NETBUF_NORMAL_COUNT);
    stride = sizeof(g_normal_nodes[0]);
    if ((addr >= base) && (addr < end) && (((addr - base) % stride) == 0U))
    {
        return candidate;
    }

    base = (uintptr_t)&g_ack_nodes[0];
    end = (uintptr_t)(&g_ack_nodes[0] + U560_VIRTIO_NETBUF_ACK_COUNT);
    if ((addr >= base) && (addr < end) && (((addr - base) % stride) == 0U))
    {
        return candidate;
    }

#if U560_CP_MAINBUF_EXT_SUPPORTED
    base = (uintptr_t)g_cp_ext_nodes;
    if (g_cp_ext.slots != 0U && addr >= base &&
        addr - base < g_cp_ext.slots * stride && ((addr - base) % stride) == 0U)
        return candidate;
#endif

    return NULL;
}

static void uni_netbuf_pool_seed(uni_netbuf_pool *pool,
                                   uni_netbuf *nodes,
                                   uint32_t count,
                                   uint8_t *base,
                                   uint16_t slot_size,
                                   uint8_t pool_id)
{
    uint32_t i;

    pool->free_list = NULL;
    memset(&pool->stats, 0, sizeof(pool->stats));
    pool->stats.total = count;
    pool->stats.free_count = count;
    pool->stats.low_watermark = count;
    pool->stats.window_low_watermark = count;

    for (i = 0; i < count; i++)
    {
        uni_netbuf *node = &nodes[i];

        memset(node, 0, sizeof(*node));
        node->storage = base + (i * (uint32_t)slot_size);
        node->storage_len = slot_size;
        node->pool_id = pool_id;
        node->pkt_hdr.pkt_type = UNI_PKTTYPE_ETHER;
        node->next = pool->free_list;
        pool->free_list = node;
    }
}

static uni_netbuf_pool *uni_netbuf_get_pool(uint8_t pool_id)
{
    switch (pool_id)
    {
        case UNI_NETBUF_POOL_MAIN:
            return &g_main_pool;

        case UNI_NETBUF_POOL_NORMAL:
            return &g_normal_pool;

        case UNI_NETBUF_POOL_ACK:
            return &g_ack_pool;

        default:
            return NULL;
    }
}

static uni_netbuf *uni_netbuf_pool_pop(uni_netbuf_pool *pool, uint16_t alloc_flags)
{
    uni_netbuf *node;

    if ((pool == NULL) || (pool->free_list == NULL))
    {
        if (pool != NULL)
        {
            pool->stats.alloc_fail_count++;
        }
        return NULL;
    }

    node = pool->free_list;
    pool->free_list = node->next;
    pool->stats.free_count--;
    pool->stats.alloc_count++;
    if (pool->stats.free_count < pool->stats.low_watermark)
    {
        pool->stats.low_watermark = pool->stats.free_count;
    }
    if (pool->stats.free_count < pool->stats.window_low_watermark)
    {
        pool->stats.window_low_watermark = pool->stats.free_count;
    }

    node->next = NULL;
    node->refs = 1U;
    node->flags = alloc_flags;
    node->direction = UNI_NETBUF_DIR_NONE;
    node->data_offset = 0U;
    node->data_len = 0U;
    node->pkt_hdr.data_ptr = NULL;
    node->pkt_hdr.data_len = 0U;
    node->pkt_hdr.pkt_type = UNI_PKTTYPE_ETHER;
    node->pkt_hdr.net_id = 0U;
    node->pkt_hdr.frag_next = NULL;
#ifdef CONFIG_SDIO_ADMA
    node->pkt_hdr.data_oprt = NULL;
#endif
    memset(node->cookie.bytes, 0, sizeof(node->cookie.bytes));
    return node;
}

static void uni_netbuf_pool_push(uni_netbuf_pool *pool, uni_netbuf *node)
{
    if ((pool == NULL) || (node == NULL))
    {
        return;
    }

    if (node->direction != UNI_NETBUF_DIR_NONE)
    {
        g_direction_stats[node->direction].current--;
        node->direction = UNI_NETBUF_DIR_NONE;
    }
    node->data_offset = 0U;
    node->data_len = 0U;
    node->flags = 0U;
    node->refs = 0U;
    node->pkt_hdr.data_ptr = NULL;
    node->pkt_hdr.data_len = 0U;
    node->pkt_hdr.pkt_type = UNI_PKTTYPE_ETHER;
    node->pkt_hdr.net_id = 0U;
    node->pkt_hdr.frag_next = NULL;
#ifdef CONFIG_SDIO_ADMA
    node->pkt_hdr.data_oprt = NULL;
#endif
    memset(node->cookie.bytes, 0, sizeof(node->cookie.bytes));
    node->next = pool->free_list;
    pool->free_list = node;
    pool->stats.free_count++;
    pool->stats.free_ops++;
}

static uni_netbuf *uni_netbuf_from_storage_ptr(uint8_t *buffer)
{
    uintptr_t addr;
    uintptr_t base;
    uintptr_t end;
    uint32_t idx;
    uintptr_t slot_start;
    uintptr_t slot_end;

    if (buffer == NULL)
    {
        return NULL;
    }

    addr = (uintptr_t)buffer;

    base = (uintptr_t)&g_normal_storage[0];
    end = (uintptr_t)(&g_normal_storage[0] + U560_VIRTIO_NETBUF_NORMAL_SIZE);
    if ((addr >= base) && (addr < end))
    {
        idx = (uint32_t)((addr - base) / U560_VIRTIO_NETBUF_NORMAL_SLOT_SIZE);
        if (idx >= U560_VIRTIO_NETBUF_NORMAL_COUNT)
        {
            return NULL;
        }
        slot_start = base + ((uintptr_t)idx * U560_VIRTIO_NETBUF_NORMAL_SLOT_SIZE);
        slot_end = slot_start + U560_VIRTIO_NETBUF_NORMAL_SLOT_SIZE;
        if ((addr >= slot_start) && (addr < slot_end))
        {
            return &g_normal_nodes[idx];
        }
        return NULL;
    }

    base = (uintptr_t)&g_ack_storage[0];
    end = base + U560_VIRTIO_NETBUF_ACK_SIZE;
    if ((addr >= base) && (addr < end))
    {
        idx = (uint32_t)((addr - base) / U560_VIRTIO_NETBUF_ACK_SLOT_SIZE);
        return &g_ack_nodes[idx];
    }

    base = (uintptr_t)U560_VIRTIO_NETBUF_MAIN_BASE;
    end = (uintptr_t)U560_VIRTIO_NETBUF_MAIN_END;
    if ((addr >= base) && (addr < end))
    {
        idx = (uint32_t)((addr - base) / U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE);
        if (idx >= U560_VIRTIO_NETBUF_MAIN_COUNT)
        {
            return NULL;
        }
        slot_start = base + ((uintptr_t)idx * U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE);
        slot_end = slot_start + U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE;
        if ((addr >= slot_start) && (addr < slot_end))
        {
            return &g_main_nodes[idx];
        }
        return NULL;
    }

#if U560_CP_MAINBUF_EXT_SUPPORTED
    base = g_cp_ext.start_addr;
    if (g_cp_ext.slots != 0U && addr >= base &&
        addr - base < g_cp_ext.slots * U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE)
        return &g_cp_ext_nodes[(addr - base) / U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE];
#endif

    return NULL;
}

/* CA7 L1/L2 cachelines are contained by this 64-byte slot granule. Slots and
 * both pool bases are aligned to it, so post-DMA invalidation never cleans a
 * partial dirty line back over bytes just written by CP. */
#define UNI_CACHE_GRANULE 64U
#define UNI_CACHE_RX_PREPARED 0x8000U

void uni_netbuf_cpu_read_all(uni_netbuf *nb)
{
    uint32_t vstart;
    if (nb == NULL) return;
    if (nb->cache_head_end == 0U) return; /* whole slot already CPU-valid */
    if ((nb->cache_head_end & UNI_CACHE_RX_PREPARED) != 0U) {
        /* Drop-recovery reuse: no trusted prefix, sync the whole slot. */
        nb->cache_valid_end = 0U;
    }
    vstart = nb->cache_valid_end;
    if (!uni_netbuf_is_uncached(nb) && vstart < nb->storage_len) {
        /* Preserve NAT/transport writes in the prefix; discard only the
         * untouched, possibly speculative/stale DMA tail. */
        bsp_dcache_invalidate_range((uintptr_t)nb->storage + vstart, nb->storage_len - vstart);
        uni_netbuf_note_cache_invalidate(nb, nb->storage_len - vstart);
    }
    nb->cache_head_end = 0U;
    nb->cache_valid_end = 0U;
}

void uni_netbuf_cpu_read_range(const void *addr)
{
    uni_netbuf *nb = uni_netbuf_from_storage_ptr((uint8_t *)addr);
    if (nb != NULL && nb->refs != 0U) uni_netbuf_cpu_read_all(nb);
}

void uni_netbuf_cpu_read_range_len(const void *addr, uint32_t len)
{
    uni_netbuf *nb = uni_netbuf_from_storage_ptr((uint8_t *)addr);
    uint32_t offset, end, valid;
    if (nb == NULL || nb->refs == 0U || len == 0U) return;
    if ((nb->cache_head_end & UNI_CACHE_RX_PREPARED) != 0U) {
        /* Drop-recovery reuse: no trusted prefix, sync the whole slot. */
        uni_netbuf_cpu_read_all(nb);
        return;
    }
    if (nb->cache_head_end == 0U) return; /* whole slot already CPU-valid */
    offset = (uint32_t)((uintptr_t)addr - (uintptr_t)nb->storage);
    end = offset + len;
    if (end > nb->storage_len) end = nb->storage_len;
    valid = nb->cache_valid_end;
    if (end <= valid) return; /* requested bytes already valid */
    /* Extend only the READ-VALID prefix to the cachelines the reader
     * touches. The possibly-dirty prefix that later RX/TX cleans track
     * is left untouched, so pure recycling still cleans just the header
     * span even after a full-body read-only copy. */
    end = (end + UNI_CACHE_GRANULE - 1U) & ~(UNI_CACHE_GRANULE - 1U);
    if (end > nb->storage_len) end = nb->storage_len;
    if (end <= valid) return;
    if (!uni_netbuf_is_uncached(nb)) {
        bsp_dcache_invalidate_range((uintptr_t)nb->storage + valid, end - valid);
        uni_netbuf_note_cache_invalidate(nb, end - valid);
    }
    nb->cache_valid_end = (uint16_t)end;
}

void uni_netbuf_cpu_write_range_len(const void *addr, uint32_t len)
{
    uni_netbuf *nb = uni_netbuf_from_storage_ptr((uint8_t *)addr);
    uint32_t offset, end, head, valid;
    if (nb == NULL || nb->refs == 0U || len == 0U) return;
    if ((nb->cache_head_end & UNI_CACHE_RX_PREPARED) != 0U) {
        uni_netbuf_cpu_read_all(nb);
    }
    head = nb->cache_head_end;
    if (head == 0U) return; /* whole slot already CPU-owned */
    offset = (uint32_t)((uintptr_t)addr - (uintptr_t)nb->storage);
    end = offset + len;
    if (end > nb->storage_len) end = nb->storage_len;
    if (end <= head) return; /* inside the writable prefix */
    /* Newly writable lines are invalidated first so partial-line
     * read-modify-write stores see current RAM; the dirty prefix then
     * grows to cover exactly the written extent. */
    end = (end + UNI_CACHE_GRANULE - 1U) & ~(UNI_CACHE_GRANULE - 1U);
    if (end > nb->storage_len) end = nb->storage_len;
    if (end <= head) return;
    valid = nb->cache_valid_end;
    if (!uni_netbuf_is_uncached(nb) && end > valid) {
        bsp_dcache_invalidate_range((uintptr_t)nb->storage + valid, end - valid);
        uni_netbuf_note_cache_invalidate(nb, end - valid);
    }
    nb->cache_head_end = (uint16_t)end;
    nb->cache_valid_end = (uint16_t)end;
}

void uni_netbuf_dma_rx_prepare(uni_netbuf *nb)
{
    uint32_t span;
    if (nb == NULL || uni_netbuf_is_uncached(nb)) return;
    span = nb->cache_head_end & ~UNI_CACHE_RX_PREPARED;
    if (!span) span = nb->storage_len;
    /* A CPU-assembled buffer must drain its dirty body before CP may write.
     * Pure DMA->NAT->DMA recycling maintains only the previous header. */
    bsp_dcache_clean_invalidate_range((uintptr_t)nb->storage, span);
    uni_netbuf_note_cache_clean_invalidate(nb, span);
    nb->cache_head_end = (uint16_t)(span | UNI_CACHE_RX_PREPARED);
}

static void uni_netbuf_rx_header(uni_netbuf *nb, uint32_t end)
{
    uint32_t old = nb->cache_valid_end;
    end = (end + UNI_CACHE_GRANULE - 1U) & ~(UNI_CACHE_GRANULE - 1U);
    if (end > nb->storage_len) end = nb->storage_len;
    if (end > old) {
        bsp_dcache_invalidate_range((uintptr_t)nb->storage + old, end - old);
        uni_netbuf_note_cache_invalidate(nb, end - old);
        /* The header prefix is CPU-valid and writable (NAT edits); it is
         * also the region later cleans must drain. */
        nb->cache_head_end = (uint16_t)end;
        nb->cache_valid_end = (uint16_t)end;
    }
}

void uni_netbuf_dma_rx_complete(uni_netbuf *nb, uint32_t offset, uint32_t len)
{
    uint8_t *f;
    uint32_t ihl, l4, hlen;
    if (nb == NULL || uni_netbuf_is_uncached(nb) || offset > nb->storage_len ||
        len > nb->storage_len - offset) return;
    nb->cache_head_end = 0U;
    nb->cache_valid_end = 0U;
    uni_netbuf_rx_header(nb, offset + (len < 34U ? len : 34U));
    f = nb->storage + offset;
    if (len < 34U || f[12] != 8U || f[13] != 0U || (f[14] >> 4) != 4U) return;
    ihl = (f[14] & 15U) * 4U;
    if (ihl < 20U || ihl > len - 14U) return;
    l4 = 14U + ihl;
    hlen = (f[23] == 6U) ? 20U : ((f[23] == 17U) ? 8U : 0U);
    if (hlen > len - l4) return;
    uni_netbuf_rx_header(nb, offset + l4 + hlen);
    if (f[23] == 6U) {
        hlen = (f[l4 + 12U] >> 4) * 4U;
        if (hlen >= 20U && hlen <= len - l4)
            uni_netbuf_rx_header(nb, offset + l4 + hlen);
    }
}

int uni_netbuf_dma_clean_range(const void *addr, uint32_t len)
{
    uni_netbuf *nb = uni_netbuf_from_storage_ptr((uint8_t *)addr);
    uint32_t offset, span;
    if (nb == NULL || nb->refs == 0U) return 0;
    if (nb->cache_head_end & UNI_CACHE_RX_PREPARED) uni_netbuf_cpu_read_all(nb);
    offset = (uint32_t)((uintptr_t)addr - (uintptr_t)nb->storage);
    if (len > nb->storage_len - offset) {
        /* Unknown DMA extent: make the body valid before generic handling. */
        uni_netbuf_cpu_read_all(nb);
        return 0;
    }
    if (uni_netbuf_is_uncached(nb)) return 1;
    span = len;
    if (nb->cache_head_end) {
        span = offset < nb->cache_head_end ? nb->cache_head_end - offset : 0U;
        if (span > len) span = len;
    }
    if (span) {
        bsp_dcache_clean_range((uintptr_t)addr, span);
        uni_netbuf_note_cache_clean(nb, span);
    }
    return 1;
}

static uni_netbuf *uni_netbuf_from_any_ref(void *ref)
{
    uni_netbuf *netbuf;

    if (ref == NULL)
    {
        return NULL;
    }

    netbuf = uni_netbuf_from_packet((uni_packet_info_t *)ref);
    if (netbuf != NULL)
    {
        return netbuf;
    }

    return uni_netbuf_from_storage_ptr((uint8_t *)ref);
}

static uni_netbuf *uni_netbuf_alloc_with_headroom_internal(uint32_t length,
                                                           uint16_t headroom,
                                                           uint32_t flags,
                                                           uni_netbuf_class_t class_id)
{
    uni_netbuf *netbuf;
    uint32_t min_len;

    if (length == 0U)
    {
        return NULL;
    }

    min_len = (uint32_t)headroom + length;
    if (min_len < length)
    {
        return NULL;
    }

    netbuf = uni_netbuf_alloc_ex(min_len, flags, class_id);
    if (netbuf == NULL)
    {
        return NULL;
    }

    if (headroom > (uint16_t)uni_netbuf_pad_size(netbuf))
    {
        uni_netbuf_release(netbuf);
        return NULL;
    }

    return netbuf;
}

static void uni_netbuf_mark_allocated(uni_netbuf *node,
                                      uint32_t flags,
                                      uni_netbuf_class_t class_id)
{
    if (node == NULL)
    {
        return;
    }

    /* Cacheability is a property of the linked pool, not a caller flag.
     * T4 MAIN is cached; legacy P1 MAIN still occupies the NC window. */
    node->flags = (uint16_t)(flags & ~((uint32_t)UNI_NETBUF_F_UNCACHED));
#if (U560_VIRTIO_NETBUF_MAIN_BASE >= U560_DRAM_DMA_BASE) && \
    (U560_VIRTIO_NETBUF_MAIN_END <= U560_DRAM_DMA_END)
    if (node->pool_id == UNI_NETBUF_POOL_MAIN)
    {
        node->flags |= UNI_NETBUF_F_UNCACHED;
    }
#endif

    node->class_id = (uint8_t)class_id;
    /* RX replacements retain the DMA-only tail. All CPU allocations get a
     * valid whole slot before callers can copy/assemble arbitrary payloads. */
    if (class_id != UNI_NETBUF_CLASS_RX_POSTED) uni_netbuf_cpu_read_all(node);
    node->owner_id = (uint8_t)UNI_NETBUF_OWNER_NONE;
    uni_netbuf_class_on_alloc(node);
    uni_netbuf_owner_on_add(class_id, UNI_NETBUF_OWNER_NONE, node->pool_id);
}

static void uni_netbuf_class_on_alloc(uni_netbuf *node)
{
    uni_netbuf_class_stats *stats;

    if (node == NULL)
    {
        return;
    }

    stats = &g_class_stats[node->class_id];
    stats->in_use_total++;
    stats->alloc_count++;
    if (stats->in_use_total > stats->peak_in_use_total)
    {
        stats->peak_in_use_total = stats->in_use_total;
    }

    if (node->pool_id == UNI_NETBUF_POOL_NORMAL)
    {
        stats->normal_in_use++;
        if (stats->normal_in_use > stats->peak_normal_in_use)
        {
            stats->peak_normal_in_use = stats->normal_in_use;
        }
    }
    else if (node->pool_id == UNI_NETBUF_POOL_MAIN)
    {
        stats->main_in_use++;
        if (stats->main_in_use > stats->peak_main_in_use)
        {
            stats->peak_main_in_use = stats->main_in_use;
        }
    }
}

static void uni_netbuf_owner_on_add(uni_netbuf_class_t class_id,
                                    uni_netbuf_owner_t owner_id,
                                    uint8_t pool_id)
{
    uni_netbuf_owner_stats *owner_stats;
    uni_netbuf_class_owner_stats *matrix_stats;

    owner_stats = &g_owner_stats[owner_id];
    matrix_stats = &g_class_owner_stats[class_id][owner_id];

    owner_stats->in_use_total++;
    if (owner_stats->in_use_total > owner_stats->peak_in_use_total)
    {
        owner_stats->peak_in_use_total = owner_stats->in_use_total;
    }

    if (pool_id == UNI_NETBUF_POOL_NORMAL)
    {
        owner_stats->normal_in_use++;
        matrix_stats->normal_in_use++;
        if (owner_stats->normal_in_use > owner_stats->peak_normal_in_use)
        {
            owner_stats->peak_normal_in_use = owner_stats->normal_in_use;
        }
        if (matrix_stats->normal_in_use > matrix_stats->peak_normal_in_use)
        {
            matrix_stats->peak_normal_in_use = matrix_stats->normal_in_use;
        }
    }
    else if (pool_id == UNI_NETBUF_POOL_MAIN)
    {
        owner_stats->main_in_use++;
        matrix_stats->main_in_use++;
        if (owner_stats->main_in_use > owner_stats->peak_main_in_use)
        {
            owner_stats->peak_main_in_use = owner_stats->main_in_use;
        }
        if (matrix_stats->main_in_use > matrix_stats->peak_main_in_use)
        {
            matrix_stats->peak_main_in_use = matrix_stats->main_in_use;
        }
    }
}

static void uni_netbuf_owner_on_remove(uni_netbuf_class_t class_id,
                                       uni_netbuf_owner_t owner_id,
                                       uint8_t pool_id)
{
    uni_netbuf_owner_stats *owner_stats;
    uni_netbuf_class_owner_stats *matrix_stats;

    owner_stats = &g_owner_stats[owner_id];
    matrix_stats = &g_class_owner_stats[class_id][owner_id];

    if (owner_stats->in_use_total != 0U)
    {
        owner_stats->in_use_total--;
    }

    if (pool_id == UNI_NETBUF_POOL_NORMAL)
    {
        if (owner_stats->normal_in_use != 0U)
        {
            owner_stats->normal_in_use--;
        }
        if (matrix_stats->normal_in_use != 0U)
        {
            matrix_stats->normal_in_use--;
        }
    }
    else if (pool_id == UNI_NETBUF_POOL_MAIN)
    {
        if (owner_stats->main_in_use != 0U)
        {
            owner_stats->main_in_use--;
        }
        if (matrix_stats->main_in_use != 0U)
        {
            matrix_stats->main_in_use--;
        }
    }
}

static void uni_netbuf_class_on_free(const uni_netbuf *node)
{
    uni_netbuf_class_stats *stats;

    if (node == NULL)
    {
        return;
    }

    stats = &g_class_stats[node->class_id];
    if (stats->in_use_total != 0U)
    {
        stats->in_use_total--;
    }

    if (node->pool_id == UNI_NETBUF_POOL_NORMAL)
    {
        if (stats->normal_in_use != 0U)
        {
            stats->normal_in_use--;
        }
    }
    else if (node->pool_id == UNI_NETBUF_POOL_MAIN)
    {
        if (stats->main_in_use != 0U)
        {
            stats->main_in_use--;
        }
    }

    stats->free_ops++;
}

static void uni_netbuf_owner_transfer_locked(uni_netbuf *node, uni_netbuf_owner_t new_owner_id)
{
    uni_netbuf_class_t class_id;
    uni_netbuf_owner_t old_owner_id;

    if (node == NULL)
    {
        return;
    }

    new_owner_id = uni_netbuf_owner_sanitize(new_owner_id);
    old_owner_id = uni_netbuf_owner_sanitize((uni_netbuf_owner_t)node->owner_id);
    if (old_owner_id == new_owner_id)
    {
        return;
    }

    class_id = uni_netbuf_class_sanitize((uni_netbuf_class_t)node->class_id);
    uni_netbuf_owner_on_remove(class_id, old_owner_id, node->pool_id);
    node->owner_id = (uint8_t)new_owner_id;
    uni_netbuf_owner_on_add(class_id, new_owner_id, node->pool_id);
}

static void uni_netbuf_note_alloc_failure_locked(uni_netbuf_class_t class_id)
{
    g_class_stats[class_id].alloc_fail_count++;
}

static void uni_netbuf_note_cache_op(uint32_t *ops_counter,
                                     uint32_t *bytes_counter,
                                     const uni_netbuf *netbuf,
                                     uint32_t len)
{
    UBaseType_t saved_mask;
    if ((ops_counter == NULL) || (bytes_counter == NULL) ||
        (netbuf == NULL) || (len == 0U) || (uni_netbuf_is_uncached(netbuf) != 0))
    {
        return;
    }

    /* USB zero-copy rearm/completion can run in an ISR. The saved IRQ mask
     * also works when these counters are updated by a task. */
    saved_mask = taskENTER_CRITICAL_FROM_ISR();
    (*ops_counter)++;
    *bytes_counter += len;
    taskEXIT_CRITICAL_FROM_ISR(saved_mask);
}

static void uni_netbuf_note_copy_op(uint32_t *ops_counter,
                                    uint32_t *bytes_counter,
                                    uint32_t len)
{
    if (len == 0U)
    {
        return;
    }

    taskENTER_CRITICAL();
    g_debug_stats.memcpy_ops++;
    g_debug_stats.memcpy_bytes += len;
    if ((ops_counter != NULL) && (bytes_counter != NULL))
    {
        (*ops_counter)++;
        *bytes_counter += len;
    }
    taskEXIT_CRITICAL();
}

int uni_netbuf_init(void)
{
    if (g_uni_netbuf_initialized != 0)
    {
        return 0;
    }

    uni_netbuf_pool_seed(&g_main_pool,
                           g_main_nodes,
                           U560_VIRTIO_NETBUF_MAIN_COUNT,
                           (uint8_t *)U560_VIRTIO_NETBUF_MAIN_BASE,
                           (uint16_t)U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE,
                           UNI_NETBUF_POOL_MAIN);
    uni_netbuf_pool_seed(&g_normal_pool,
                           g_normal_nodes,
                           U560_VIRTIO_NETBUF_NORMAL_COUNT,
                           &g_normal_storage[0],
                           (uint16_t)U560_VIRTIO_NETBUF_NORMAL_SLOT_SIZE,
                           UNI_NETBUF_POOL_NORMAL);
    uni_netbuf_pool_seed(&g_ack_pool, g_ack_nodes, U560_VIRTIO_NETBUF_ACK_COUNT,
                        g_ack_storage, U560_VIRTIO_NETBUF_ACK_SLOT_SIZE,
                        UNI_NETBUF_POOL_ACK);
    memset(g_class_stats, 0, sizeof(g_class_stats));
    memset(g_owner_stats, 0, sizeof(g_owner_stats));
    memset(g_class_owner_stats, 0, sizeof(g_class_owner_stats));
    memset(&g_debug_stats, 0, sizeof(g_debug_stats));
    g_uni_netbuf_initialized = 1;
    return 0;
}

/* Payload and metadata share the grant; no existing AP heap is consumed. */
static int uni_netbuf_extend_main_from_cp_impl(uint32_t start_addr, uint32_t len)
{
#if U560_CP_MAINBUF_EXT_SUPPORTED
    uni_netbuf_pool extra;
    uni_netbuf *nodes;
    uint32_t count;
    int ret;
    if (len < U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE + sizeof(uni_netbuf) ||
        len > U560_CP_MAINBUF_EXT_MAX_SIZE || (start_addr & (UNI_CACHE_GRANULE - 1u)) != 0u ||
        start_addr < U560_CP_DRAM_BASE || start_addr > U560_CP_DRAM_BASE + U560_CP_DRAM_SIZE - len)
        return UNI_NETBUF_CP_EXT_INVALID;

    taskENTER_CRITICAL();
    if (g_cp_ext.slots != 0U)
        ret = (g_cp_ext.start_addr == start_addr && g_cp_ext.len == len) ?
            UNI_NETBUF_CP_EXT_OK : UNI_NETBUF_CP_EXT_CONFLICT;
    else if (!g_uni_netbuf_initialized || g_cp_ext_installing)
        ret = UNI_NETBUF_CP_EXT_BUSY;
    else
    {
        g_cp_ext_installing = 1;
        ret = 1;
    }
    taskEXIT_CRITICAL();
    if (ret != 1) return ret;

    ret = bsp_mmu_map_cp_lease_cached(start_addr, len);
    if (ret != 0)
    {
        taskENTER_CRITICAL();
        g_cp_ext_installing = 0;
        taskEXIT_CRITICAL();
        return UNI_NETBUF_CP_EXT_MAP_FAILED;
    }
    count = len / (U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE + sizeof(uni_netbuf));
    nodes = (uni_netbuf *)(uintptr_t)(start_addr + count * U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE);
    uni_netbuf_pool_seed(&extra, nodes, count, (uint8_t *)(uintptr_t)start_addr,
                        U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE, UNI_NETBUF_POOL_MAIN);
    taskENTER_CRITICAL();
    g_cp_ext_nodes = nodes;
    g_cp_ext.start_addr = start_addr;
    g_cp_ext.len = len;
    g_cp_ext.metadata_bytes = count * sizeof(uni_netbuf);
    g_cp_ext.slots = count;
    /* Preserve outstanding buffers, counters and historical low watermark. */
    nodes[0].next = g_main_pool.free_list;
    g_main_pool.free_list = extra.free_list;
    g_main_pool.stats.total += count;
    g_main_pool.stats.free_count += count;
    g_cp_ext_installing = 0;
    taskEXIT_CRITICAL();
    return UNI_NETBUF_CP_EXT_OK;
#else
    (void)start_addr;
    (void)len;
    return UNI_NETBUF_CP_EXT_UNSUPPORTED;
#endif
}

int uni_netbuf_extend_main_from_cp(uint32_t start_addr, uint32_t len)
{
    int ret = uni_netbuf_extend_main_from_cp_impl(start_addr, len);
    taskENTER_CRITICAL();
    g_cp_ext.last_result = ret;
    taskEXIT_CRITICAL();
    return ret;
}

int uni_netbuf_cp_ext_contains(const void *ptr, uint32_t len)
{
#if U560_CP_MAINBUF_EXT_SUPPORTED
    uintptr_t addr = (uintptr_t)ptr;
    uintptr_t offset;
    uint32_t slots, base;
    taskENTER_CRITICAL();
    slots = g_cp_ext.slots;
    base = g_cp_ext.start_addr;
    taskEXIT_CRITICAL();
    if (slots == 0U || len == 0U || addr < base) return 0;
    offset = addr - base;
    return offset < slots * U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE &&
        len <= U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE - offset % U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE;
#else
    (void)ptr;
    (void)len;
    return 0;
#endif
}

void uni_netbuf_cp_ext_get_diag(uni_netbuf_cp_ext_diag *diag)
{
    if (diag == NULL) return;
    taskENTER_CRITICAL();
    *diag = g_cp_ext;
    taskEXIT_CRITICAL();
}

uni_netbuf *uni_netbuf_alloc(uint32_t min_len, uint32_t flags)
{
    return uni_netbuf_alloc_ex(min_len, flags, UNI_NETBUF_CLASS_NORMAL_DATA);
}

uni_netbuf *uni_netbuf_alloc_slow(uint32_t min_len, uint32_t flags)
{
    return uni_netbuf_alloc_prefer_normal(min_len, flags);
}

uni_netbuf *uni_netbuf_alloc_slow_ex(uint32_t min_len, uint32_t flags, uni_netbuf_class_t class_id)
{
    return uni_netbuf_alloc_prefer_normal_ex(min_len, flags, class_id);
}

uni_netbuf *uni_netbuf_alloc_prefer_normal(uint32_t min_len, uint32_t flags)
{
    return uni_netbuf_alloc_prefer_normal_ex(min_len, flags, UNI_NETBUF_CLASS_NORMAL_DATA);
}

uni_netbuf *uni_netbuf_alloc_prefer_normal_ex(uint32_t min_len,
                                            uint32_t flags,
                                            uni_netbuf_class_t class_id)
{
    return uni_netbuf_alloc_ex(min_len,
                               flags | UNI_NETBUF_F_PREFER_NORMAL,
                               class_id);
}

uni_netbuf *uni_netbuf_alloc_normal_only(uint32_t min_len, uint32_t flags)
{
    return uni_netbuf_alloc_normal_only_ex(min_len, flags, UNI_NETBUF_CLASS_NORMAL_DATA);
}

uni_netbuf *uni_netbuf_alloc_normal_only_ex(uint32_t min_len,
                                          uint32_t flags,
                                          uni_netbuf_class_t class_id)
{
    uni_netbuf *node = NULL;

    if ((g_uni_netbuf_initialized == 0) || (min_len == 0U) ||
        (min_len > U560_VIRTIO_NETBUF_NORMAL_SLOT_SIZE))
    {
        return NULL;
    }

    class_id = uni_netbuf_class_sanitize(class_id);
    flags &= ~((uint32_t)UNI_NETBUF_F_PREFER_NORMAL);

    taskENTER_CRITICAL();
    g_debug_stats.normal_only_requests++;
    node = uni_netbuf_pool_pop(&g_normal_pool, (uint16_t)flags);
    if (node != NULL)
    {
        uni_netbuf_mark_allocated(node, flags, class_id);
        g_debug_stats.normal_only_hits++;
    }
    else
    {
        g_debug_stats.normal_only_fail++;
        uni_netbuf_note_alloc_failure_locked(class_id);
    }
    taskEXIT_CRITICAL();

    return node;
}

uni_netbuf *uni_netbuf_alloc_ack(uint32_t frame_len)
{
    uni_netbuf *node;
    if (!g_uni_netbuf_initialized || frame_len == 0U ||
        frame_len > U560_VIRTIO_NETBUF_ACK_SLOT_SIZE - UNI_NETBUF_FRONT_PAD)
        return NULL;
    taskENTER_CRITICAL();
    node = uni_netbuf_pool_pop(&g_ack_pool, 0U);
    if (node != NULL)
        uni_netbuf_mark_allocated(node, 0U, UNI_NETBUF_CLASS_CONTROL_CRITICAL);
    else
        uni_netbuf_note_alloc_failure_locked(UNI_NETBUF_CLASS_CONTROL_CRITICAL);
    taskEXIT_CRITICAL();
    if (node != NULL)
        uni_netbuf_reset(node, UNI_NETBUF_FRONT_PAD, (uint16_t)frame_len);
    return node;
}

void uni_netbuf_get_ack_pool_stats(uni_netbuf_pool_stats_snapshot *stats)
{
    if (stats == NULL) return;
    taskENTER_CRITICAL();
    stats->total = g_ack_pool.stats.total;
    stats->free_count = g_ack_pool.stats.free_count;
    stats->low_watermark = g_ack_pool.stats.low_watermark;
    stats->alloc_count = g_ack_pool.stats.alloc_count;
    stats->free_ops = g_ack_pool.stats.free_ops;
    stats->alloc_fail_count = g_ack_pool.stats.alloc_fail_count;
    taskEXIT_CRITICAL();
}

uni_netbuf *uni_netbuf_alloc_main_only(uint32_t min_len, uint32_t flags)
{
    return uni_netbuf_alloc_main_only_ex(min_len, flags, UNI_NETBUF_CLASS_NORMAL_DATA);
}

/*
 * 仅从 main pool 分配，不做任何回退。
 *
 * 与 uni_netbuf_alloc_ex 的区别：本函数不尝试 normal pool，main pool 耗尽
 * 直接返回 NULL。适合调用者明确需要大缓冲区（≤1664 B）且不接受小池降级的场景，
 * 例如 RX posted buffer 必须容纳最大 MTU 的完整数据包。
 *
 * @param min_len  所需的最小缓冲区大小，超过 1664 B 直接返回 NULL
 * @param flags    分配标志位，内部会清除 UNI_NETBUF_F_PREFER_NORMAL（无意义）
 * @param class_id netbuf 用途分类，用于调试和遥测
 *
 * @return 成功返回 main pool 中的 netbuf，失败返回 NULL
 */
uni_netbuf *uni_netbuf_alloc_main_only_ex(uint32_t min_len,
                                          uint32_t flags,
                                          uni_netbuf_class_t class_id)
{
    uni_netbuf *node = NULL;

    /* min_len 超限或未初始化直接拒绝 */
    if ((g_uni_netbuf_initialized == 0) || (min_len == 0U) ||
        (min_len > U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE))
    {
        return NULL;
    }

    class_id = uni_netbuf_class_sanitize(class_id);
    /* main-only 场景下 PREFER_NORMAL 无意义，清零避免误导遥测 */
    flags &= ~((uint32_t)UNI_NETBUF_F_PREFER_NORMAL);

    /* 单次尝试 main pool，不成功便失败 */
    taskENTER_CRITICAL();
    node = uni_netbuf_pool_pop(&g_main_pool, (uint16_t)flags);
    if (node != NULL)
    {
        uni_netbuf_mark_allocated(node, flags, class_id);
        g_debug_stats.direct_main_hits++;
    }
    else
    {
        uni_netbuf_note_alloc_failure_locked(class_id);
    }
    taskEXIT_CRITICAL();

    return node;
}

/*
 * 三级回退分配器：从 normal（小池）或 main（大池）中分配一个 netbuf。
 *
 * 两个内存池的槽位大小：
 *   normal pool — 256 B（U560_VIRTIO_NETBUF_NORMAL_SLOT_SIZE），适合小包/快速分配
 *   main   pool — 1664 B（U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE），适合大包/完整 MTU
 *
 * 分配策略（按优先级回退）：
 *   1. prefer_normal 路径：如果调用者通过 UNI_NETBUF_F_PREFER_NORMAL 标志明确
 *      偏好小池，且 min_len ≤ normal slot，则优先从 normal pool 分配；
 *      适合高频小包场景，减少 main pool 竞争。
 *   2. main pool 路径：min_len ≤ 1664 B 时从 main pool 分配；
 *      这是大多数 RX/TX 数据包的默认路径。
 *   3. normal pool 兜底：如果前两步都失败且 min_len ≤ normal slot，再次尝试
 *      normal pool；用于 main pool 耗尽时借用小池救急。
 *
 * @param min_len  所需的最小缓冲区大小（不含 pad 和头预留空间）
 * @param flags    分配标志位，如 UNI_NETBUF_F_DEVICE_VISIBLE、UNI_NETBUF_F_PREFER_NORMAL
 * @param class_id netbuf 用途分类（RX_POSTED / NORMAL_DATA 等），用于调试和遥测
 *
 * @return 成功返回 netbuf 指针，失败返回 NULL（三个池的对应路径都已耗尽）
 */
uni_netbuf *uni_netbuf_alloc_ex(uint32_t min_len, uint32_t flags, uni_netbuf_class_t class_id)
{
    uni_netbuf *node;
    int prefer_normal;
    int try_normal;
    int try_main;
    int tried_prefer_normal = 0;

    if ((g_uni_netbuf_initialized == 0) || (min_len == 0U))
    {
        return NULL;
    }

    /* 解析标志位和大小约束 */
    prefer_normal = ((flags & UNI_NETBUF_F_PREFER_NORMAL) != 0U) ? 1 : 0;
    class_id = uni_netbuf_class_sanitize(class_id);
    try_normal = (min_len <= U560_VIRTIO_NETBUF_NORMAL_SLOT_SIZE) ? 1 : 0;
    try_main = (min_len <= U560_VIRTIO_NETBUF_MAIN_SLOT_SIZE) ? 1 : 0;

    node = NULL;

    /* 第一级：prefer_normal 路径 —— 调用者偏好小池且大小满足，先从小池拿 */
    if ((prefer_normal != 0) && (try_normal != 0))
    {
        taskENTER_CRITICAL();
        g_debug_stats.prefer_normal_requests++;
        node = uni_netbuf_pool_pop(&g_normal_pool, (uint16_t)flags);
        if (node != NULL)
        {
            uni_netbuf_mark_allocated(node, flags, class_id);
            g_debug_stats.prefer_normal_hits++;
        }
        taskEXIT_CRITICAL();
        tried_prefer_normal = 1;
    }

    /* 第二级：main pool —— 大缓冲区的主分配路径 */
    if ((node == NULL) && (try_main != 0))
    {
        taskENTER_CRITICAL();
        node = uni_netbuf_pool_pop(&g_main_pool, (uint16_t)flags);
        if (node != NULL)
        {
            uni_netbuf_mark_allocated(node, flags, class_id);
            if (tried_prefer_normal != 0)
            {
                /* prefer_normal 没命中，回退到 main pool 成功 */
                g_debug_stats.prefer_normal_fallback_main++;
            }
            else
            {
                g_debug_stats.direct_main_hits++;
            }
        }
        taskEXIT_CRITICAL();
    }

    /* 第三级：normal pool 兜底 —— main pool 耗尽时用小池救急 */
    if ((node == NULL) && (try_normal != 0))
    {
        taskENTER_CRITICAL();
        node = uni_netbuf_pool_pop(&g_normal_pool, (uint16_t)flags);
        if (node != NULL)
        {
            uni_netbuf_mark_allocated(node, flags, class_id);
            g_debug_stats.normal_spare_hits++;
        }
        taskEXIT_CRITICAL();
    }

    if (node == NULL)
    {
        taskENTER_CRITICAL();
        uni_netbuf_note_alloc_failure_locked(class_id);
        taskEXIT_CRITICAL();
    }

    return node;
}

/*
 * 增加 netbuf 的引用计数（线程上下文）。
 *
 * netbuf 使用引用计数管理生命周期：分配时 refs=1，每次 retain 加 1，
 * 每次 release 减 1，减到 0 时归还内存池。
 * 防御性设计：refs==0 表示 netbuf 尚未被分配或已归还池中，此时 retain 无操作。
 */
void uni_netbuf_retain(uni_netbuf *netbuf)
{
    if (netbuf == NULL)
    {
        return;
    }

    taskENTER_CRITICAL();
    /* 仅当 netbuf 处于已分配状态（refs > 0）时才增加引用 */
    if (netbuf->refs != 0U)
    {
        netbuf->refs++;
    }
    taskEXIT_CRITICAL();
}

/*
 * 增加 netbuf 的引用计数（中断上下文）。
 *
 * 与 uni_netbuf_retain 语义相同，使用 taskENTER_CRITICAL_FROM_ISR 保护。
 */
void uni_netbuf_retain_from_isr(uni_netbuf *netbuf)
{
    UBaseType_t saved_mask;

    if (netbuf == NULL)
    {
        return;
    }

    saved_mask = taskENTER_CRITICAL_FROM_ISR();
    if (netbuf->refs != 0U)
    {
        netbuf->refs++;
    }
    taskEXIT_CRITICAL_FROM_ISR(saved_mask);
}

/*
 * 减少 netbuf 的引用计数（线程上下文），减到 0 时归还内存池。
 *
 * 释放流程：
 *   1. refs 已为 0 → 防御性返回（避免 double-free）
 *   2. refs-- 后仍 > 0 → 还有其他持有者，直接返回
 *   3. refs-- 后 == 0 → 最后一个持有者释放：
 *      a) 通知 owner 追踪器（调试/泄漏检测用）
 *      b) 通知 class 回调（如 RX_POSTED 的统计更新）
 *      c) 将 netbuf 归还其所属内存池（normal 或 main pool）
 */
void uni_netbuf_release(uni_netbuf *netbuf)
{
    uni_netbuf_pool *pool;

    if (netbuf == NULL)
    {
        return;
    }

    taskENTER_CRITICAL();
    /* 已归还的 netbuf 再次 release，防御性忽略 */
    if (netbuf->refs == 0U)
    {
        taskEXIT_CRITICAL();
        return;
    }

    netbuf->refs--;
    /* 仍有其他持有者，暂不归还池 */
    if (netbuf->refs != 0U)
    {
        taskEXIT_CRITICAL();
        return;
    }

    /* 最后一个引用释放：通知追踪层 → class 回调 → 归还池 */
    uni_netbuf_owner_on_remove((uni_netbuf_class_t)netbuf->class_id,
                               (uni_netbuf_owner_t)netbuf->owner_id,
                               netbuf->pool_id);
    uni_netbuf_class_on_free(netbuf);
    pool = uni_netbuf_get_pool(netbuf->pool_id);
    uni_netbuf_pool_push(pool, netbuf);
    taskEXIT_CRITICAL();
}

/*
 * 减少 netbuf 的引用计数（中断上下文），减到 0 时归还内存池。
 *
 * 与 uni_netbuf_release 语义相同，使用 taskENTER_CRITICAL_FROM_ISR 保护。
 */
void uni_netbuf_release_from_isr(uni_netbuf *netbuf)
{
    UBaseType_t saved_mask;
    uni_netbuf_pool *pool;

    if (netbuf == NULL)
    {
        return;
    }

    saved_mask = taskENTER_CRITICAL_FROM_ISR();
    if (netbuf->refs == 0U)
    {
        taskEXIT_CRITICAL_FROM_ISR(saved_mask);
        return;
    }

    netbuf->refs--;
    if (netbuf->refs != 0U)
    {
        taskEXIT_CRITICAL_FROM_ISR(saved_mask);
        return;
    }

    /* 最后一个引用释放 */
    uni_netbuf_owner_on_remove((uni_netbuf_class_t)netbuf->class_id,
                               (uni_netbuf_owner_t)netbuf->owner_id,
                               netbuf->pool_id);
    uni_netbuf_class_on_free(netbuf);
    pool = uni_netbuf_get_pool(netbuf->pool_id);
    uni_netbuf_pool_push(pool, netbuf);
    taskEXIT_CRITICAL_FROM_ISR(saved_mask);
}

void uni_netbuf_reset(uni_netbuf *netbuf, uint16_t data_offset, uint16_t data_len)
{
    if (netbuf == NULL)
    {
        return;
    }

    if (data_offset > netbuf->storage_len)
    {
        data_offset = netbuf->storage_len;
    }

    if (data_len > (uint16_t)(netbuf->storage_len - data_offset))
    {
        data_len = (uint16_t)(netbuf->storage_len - data_offset);
    }

    netbuf->data_offset = data_offset;
    netbuf->data_len = data_len;
    uni_netbuf_sync_packet(netbuf);
}

uint8_t *uni_netbuf_storage(uni_netbuf *netbuf)
{
    return (netbuf != NULL) ? netbuf->storage : NULL;
}

uint32_t uni_netbuf_storage_size(const uni_netbuf *netbuf)
{
    return (netbuf != NULL) ? (uint32_t)netbuf->storage_len : 0U;
}

uint32_t uni_netbuf_pad_size(const uni_netbuf *netbuf)
{
    uint32_t storage_len;

    if (netbuf == NULL)
    {
        return 0U;
    }

    storage_len = (uint32_t)netbuf->storage_len;
    return (storage_len < UNI_NETBUF_FRONT_PAD) ? storage_len : UNI_NETBUF_FRONT_PAD;
}

uint8_t *uni_netbuf_phys_data(uni_netbuf *netbuf)
{
    if (netbuf == NULL)
    {
        return NULL;
    }

    return netbuf->storage + uni_netbuf_pad_size(netbuf);
}

uint32_t uni_netbuf_phys_capacity(const uni_netbuf *netbuf)
{
    uint32_t storage_len;
    uint32_t pad_len;

    if (netbuf == NULL)
    {
        return 0U;
    }

    storage_len = (uint32_t)netbuf->storage_len;
    pad_len = uni_netbuf_pad_size(netbuf);
    return (storage_len > pad_len) ? (storage_len - pad_len) : 0U;
}

uint8_t *uni_netbuf_data(uni_netbuf *netbuf)
{
    if (netbuf == NULL)
    {
        return NULL;
    }

    return netbuf->storage + netbuf->data_offset;
}

uint32_t uni_netbuf_data_capacity(const uni_netbuf *netbuf)
{
    if ((netbuf == NULL) || (netbuf->data_offset > netbuf->storage_len))
    {
        return 0U;
    }

    return (uint32_t)(netbuf->storage_len - netbuf->data_offset);
}

uint32_t uni_netbuf_data_len(const uni_netbuf *netbuf)
{
    return (netbuf != NULL) ? (uint32_t)netbuf->data_len : 0U;
}

uint32_t uni_netbuf_headroom(const uni_netbuf *netbuf)
{
    return (netbuf != NULL) ? (uint32_t)netbuf->data_offset : 0U;
}

uint32_t uni_netbuf_tailroom(const uni_netbuf *netbuf)
{
    if ((netbuf == NULL) || (netbuf->data_offset > netbuf->storage_len) || (netbuf->data_len > netbuf->storage_len))
    {
        return 0U;
    }

    return (uint32_t)(netbuf->storage_len - netbuf->data_offset - netbuf->data_len);
}

uint32_t uni_netbuf_flags(const uni_netbuf *netbuf)
{
    return (netbuf != NULL) ? (uint32_t)netbuf->flags : 0U;
}

uni_netbuf_pool_type_t uni_netbuf_pool_type(const uni_netbuf *netbuf)
{
    return (netbuf != NULL) ? (uni_netbuf_pool_type_t)netbuf->pool_id : UNI_NETBUF_POOL_NONE;
}

uni_netbuf_class_t uni_netbuf_class_type(const uni_netbuf *netbuf)
{
    return (netbuf != NULL) ? (uni_netbuf_class_t)netbuf->class_id : UNI_NETBUF_CLASS_NORMAL_DATA;
}

const char *uni_netbuf_class_name(uni_netbuf_class_t class_id)
{
    class_id = uni_netbuf_class_sanitize(class_id);
    return g_uni_netbuf_class_names[class_id];
}

uni_netbuf_owner_t uni_netbuf_live_owner(const uni_netbuf *netbuf)
{
    return (netbuf != NULL) ? (uni_netbuf_owner_t)netbuf->owner_id : UNI_NETBUF_OWNER_NONE;
}

const char *uni_netbuf_owner_name(uni_netbuf_owner_t owner_id)
{
    owner_id = uni_netbuf_owner_sanitize(owner_id);
    return g_uni_netbuf_owner_names[owner_id];
}

void uni_netbuf_set_live_owner(uni_netbuf *netbuf, uni_netbuf_owner_t owner_id)
{
    if (netbuf == NULL)
    {
        return;
    }

    taskENTER_CRITICAL();
    uni_netbuf_owner_transfer_locked(netbuf, owner_id);
    taskEXIT_CRITICAL();
}

void uni_netbuf_set_live_owner_from_isr(uni_netbuf *netbuf, uni_netbuf_owner_t owner_id)
{
    UBaseType_t saved_mask;

    if (netbuf == NULL)
    {
        return;
    }

    saved_mask = taskENTER_CRITICAL_FROM_ISR();
    uni_netbuf_owner_transfer_locked(netbuf, owner_id);
    taskEXIT_CRITICAL_FROM_ISR(saved_mask);
}

int uni_netbuf_is_uncached(const uni_netbuf *netbuf)
{
    return ((uni_netbuf_flags(netbuf) & UNI_NETBUF_F_UNCACHED) != 0U) ? 1 : 0;
}

int uni_netbuf_reserve(uni_netbuf *netbuf, uint16_t headroom)
{
    if ((netbuf == NULL) || (headroom > netbuf->storage_len))
    {
        return -1;
    }

    uni_netbuf_reset(netbuf, headroom, 0U);
    return 0;
}

uint8_t *uni_netbuf_push(uni_netbuf *netbuf, uint16_t len)
{
    if ((netbuf == NULL) || (len > netbuf->data_offset))
    {
        return NULL;
    }

    netbuf->data_offset = (uint16_t)(netbuf->data_offset - len);
    netbuf->data_len = (uint16_t)(netbuf->data_len + len);
    uni_netbuf_sync_packet(netbuf);
    return netbuf->pkt_hdr.data_ptr;
}

uint8_t *uni_netbuf_pull(uni_netbuf *netbuf, uint16_t len)
{
    if ((netbuf == NULL) || (len > netbuf->data_len))
    {
        return NULL;
    }

    netbuf->data_offset = (uint16_t)(netbuf->data_offset + len);
    netbuf->data_len = (uint16_t)(netbuf->data_len - len);
    uni_netbuf_sync_packet(netbuf);
    return netbuf->pkt_hdr.data_ptr;
}

uint8_t *uni_netbuf_put(uni_netbuf *netbuf, uint16_t len)
{
    uint8_t *tail;

    if ((netbuf == NULL) || (len > uni_netbuf_tailroom(netbuf)))
    {
        return NULL;
    }

    tail = netbuf->storage + netbuf->data_offset + netbuf->data_len;
    netbuf->data_len = (uint16_t)(netbuf->data_len + len);
    uni_netbuf_sync_packet(netbuf);
    return tail;
}

int uni_netbuf_trim(uni_netbuf *netbuf, uint16_t len)
{
    if ((netbuf == NULL) || (len > netbuf->data_len))
    {
        return -1;
    }

    netbuf->data_len = len;
    uni_netbuf_sync_packet(netbuf);
    return 0;
}

uni_packet_info_t *uni_netbuf_packet(uni_netbuf *netbuf)
{
    return (netbuf != NULL) ? &netbuf->pkt_hdr : NULL;
}

uni_netbuf *uni_netbuf_from_packet(uni_packet_info_t *pkt)
{
    uni_netbuf *candidate;

    if (pkt == NULL)
    {
        return NULL;
    }

    candidate = (uni_netbuf *)((uint8_t *)pkt - offsetof(uni_netbuf, pkt_hdr));
    candidate = uni_netbuf_validate_ptr(candidate);
    if (candidate == NULL)
    {
        return NULL;
    }

    if (&candidate->pkt_hdr != pkt)
    {
        return NULL;
    }

    return candidate;
}

void *uni_netbuf_cookie_ptr(uni_netbuf *netbuf)
{
    return (netbuf != NULL) ? (void *)netbuf->cookie.bytes : NULL;
}

void uni_netbuf_get_pool_stats(uni_netbuf_pool_stats_snapshot *main_stats,
                               uni_netbuf_pool_stats_snapshot *normal_stats)
{
    taskENTER_CRITICAL();
    if (main_stats != NULL)
    {
        main_stats->total = g_main_pool.stats.total;
        main_stats->free_count = g_main_pool.stats.free_count;
        main_stats->low_watermark = g_main_pool.stats.low_watermark;
        main_stats->alloc_count = g_main_pool.stats.alloc_count;
        main_stats->free_ops = g_main_pool.stats.free_ops;
        main_stats->alloc_fail_count = g_main_pool.stats.alloc_fail_count;
    }
    if (normal_stats != NULL)
    {
        normal_stats->total = g_normal_pool.stats.total;
        normal_stats->free_count = g_normal_pool.stats.free_count;
        normal_stats->low_watermark = g_normal_pool.stats.low_watermark;
        normal_stats->alloc_count = g_normal_pool.stats.alloc_count;
        normal_stats->free_ops = g_normal_pool.stats.free_ops;
        normal_stats->alloc_fail_count = g_normal_pool.stats.alloc_fail_count;
    }
    taskEXIT_CRITICAL();
}

void uni_netbuf_get_window_low(uint32_t *main_free, uint32_t *normal_free)
{
    taskENTER_CRITICAL();
    if (main_free != NULL)
        *main_free = g_main_pool.stats.window_low_watermark;
    if (normal_free != NULL)
        *normal_free = g_normal_pool.stats.window_low_watermark;
    g_main_pool.stats.window_low_watermark = g_main_pool.stats.free_count;
    g_normal_pool.stats.window_low_watermark = g_normal_pool.stats.free_count;
    taskEXIT_CRITICAL();
}

void uni_netbuf_get_class_stats(uni_netbuf_class_stats_snapshot *stats_array,
                                uint32_t stats_count)
{
    uint32_t i;
    uint32_t limit;

    if ((stats_array == NULL) || (stats_count == 0U))
    {
        return;
    }

    limit = (stats_count < (uint32_t)UNI_NETBUF_CLASS_COUNT) ? stats_count : (uint32_t)UNI_NETBUF_CLASS_COUNT;

    taskENTER_CRITICAL();
    for (i = 0; i < limit; i++)
    {
        stats_array[i].in_use_total = g_class_stats[i].in_use_total;
        stats_array[i].peak_in_use_total = g_class_stats[i].peak_in_use_total;
        stats_array[i].main_in_use = g_class_stats[i].main_in_use;
        stats_array[i].peak_main_in_use = g_class_stats[i].peak_main_in_use;
        stats_array[i].normal_in_use = g_class_stats[i].normal_in_use;
        stats_array[i].peak_normal_in_use = g_class_stats[i].peak_normal_in_use;
        stats_array[i].alloc_count = g_class_stats[i].alloc_count;
        stats_array[i].free_ops = g_class_stats[i].free_ops;
        stats_array[i].alloc_fail_count = g_class_stats[i].alloc_fail_count;
    }
    taskEXIT_CRITICAL();
}

void uni_netbuf_get_owner_stats(uni_netbuf_owner_stats_snapshot *stats_array,
                                uint32_t stats_count)
{
    uint32_t i;
    uint32_t limit;

    if ((stats_array == NULL) || (stats_count == 0U))
    {
        return;
    }

    limit = (stats_count < (uint32_t)UNI_NETBUF_OWNER_COUNT) ? stats_count : (uint32_t)UNI_NETBUF_OWNER_COUNT;

    taskENTER_CRITICAL();
    for (i = 0; i < limit; i++)
    {
        stats_array[i].in_use_total = g_owner_stats[i].in_use_total;
        stats_array[i].peak_in_use_total = g_owner_stats[i].peak_in_use_total;
        stats_array[i].main_in_use = g_owner_stats[i].main_in_use;
        stats_array[i].peak_main_in_use = g_owner_stats[i].peak_main_in_use;
        stats_array[i].normal_in_use = g_owner_stats[i].normal_in_use;
        stats_array[i].peak_normal_in_use = g_owner_stats[i].peak_normal_in_use;
    }
    taskEXIT_CRITICAL();
}

void uni_netbuf_get_class_owner_stats(uni_netbuf_class_owner_stats_snapshot *stats_matrix,
                                      uint32_t class_count,
                                      uint32_t owner_count)
{
    uint32_t class_limit;
    uint32_t owner_limit;
    uint32_t i;
    uint32_t j;

    if ((stats_matrix == NULL) || (class_count == 0U) || (owner_count == 0U))
    {
        return;
    }

    class_limit = (class_count < (uint32_t)UNI_NETBUF_CLASS_COUNT) ? class_count : (uint32_t)UNI_NETBUF_CLASS_COUNT;
    owner_limit = (owner_count < (uint32_t)UNI_NETBUF_OWNER_COUNT) ? owner_count : (uint32_t)UNI_NETBUF_OWNER_COUNT;

    taskENTER_CRITICAL();
    for (i = 0; i < class_limit; i++)
    {
        for (j = 0; j < owner_limit; j++)
        {
            stats_matrix[(i * owner_count) + j].main_in_use = g_class_owner_stats[i][j].main_in_use;
            stats_matrix[(i * owner_count) + j].peak_main_in_use = g_class_owner_stats[i][j].peak_main_in_use;
            stats_matrix[(i * owner_count) + j].normal_in_use = g_class_owner_stats[i][j].normal_in_use;
            stats_matrix[(i * owner_count) + j].peak_normal_in_use = g_class_owner_stats[i][j].peak_normal_in_use;
        }
    }
    taskEXIT_CRITICAL();
}

void uni_netbuf_get_debug_stats(uni_netbuf_debug_stats_snapshot *stats)
{
    if (stats == NULL)
    {
        return;
    }

    taskENTER_CRITICAL();
    memcpy(stats, &g_debug_stats, sizeof(*stats));
    taskEXIT_CRITICAL();
}

void uni_netbuf_note_cache_clean(const uni_netbuf *netbuf, uint32_t len)
{
    uni_netbuf_note_cache_op(&g_debug_stats.cache_clean_ops,
                             &g_debug_stats.cache_clean_bytes,
                             netbuf,
                             len);
}

void uni_netbuf_note_cache_invalidate(const uni_netbuf *netbuf, uint32_t len)
{
    uni_netbuf_note_cache_op(&g_debug_stats.cache_invalidate_ops,
                             &g_debug_stats.cache_invalidate_bytes,
                             netbuf,
                             len);
}

void uni_netbuf_note_cache_clean_invalidate(const uni_netbuf *netbuf, uint32_t len)
{
    uni_netbuf_note_cache_op(&g_debug_stats.cache_clean_invalidate_ops,
                             &g_debug_stats.cache_clean_invalidate_bytes,
                             netbuf,
                             len);
}

void uni_netbuf_note_memcpy(uint32_t len)
{
    uni_netbuf_note_copy_op(NULL, NULL, len);
}

void uni_netbuf_note_tx_fallback_copy(uint32_t len)
{
    uni_netbuf_note_copy_op(&g_debug_stats.tx_fallback_copy_ops,
                            &g_debug_stats.tx_fallback_copy_bytes,
                            len);
}

void uni_netbuf_note_rx_fallback_copy(uint32_t len)
{
    uni_netbuf_note_copy_op(&g_debug_stats.rx_fallback_copy_ops,
                            &g_debug_stats.rx_fallback_copy_bytes,
                            len);
}

uni_packet_info_t *uni_netbuf_packet_alloc(const uint8_t *payload, uint32_t length, uint32_t flags)
{
    return uni_netbuf_packet_alloc_ex(payload,
                                      length,
                                      flags,
                                      UNI_NETBUF_CLASS_NORMAL_DATA);
}

uni_packet_info_t *uni_netbuf_packet_alloc_ex(const uint8_t *payload,
                                              uint32_t length,
                                              uint32_t flags,
                                              uni_netbuf_class_t class_id)
{
    return uni_netbuf_packet_alloc_with_headroom_ex(payload,
                                                    length,
                                                    UNI_NETBUF_FRONT_PAD,
                                                    flags,
                                                    class_id);
}

uni_packet_info_t *uni_netbuf_packet_alloc_slow(const uint8_t *payload,
                                                uint32_t length,
                                                uint32_t flags)
{
    return uni_netbuf_packet_alloc_prefer_normal(payload,
                                               length,
                                               flags);
}

uni_packet_info_t *uni_netbuf_packet_alloc_slow_ex(const uint8_t *payload,
                                                   uint32_t length,
                                                   uint32_t flags,
                                                   uni_netbuf_class_t class_id)
{
    return uni_netbuf_packet_alloc_prefer_normal_ex(payload,
                                                  length,
                                                  flags,
                                                  class_id);
}

uni_packet_info_t *uni_netbuf_packet_alloc_prefer_normal(const uint8_t *payload,
                                                       uint32_t length,
                                                       uint32_t flags)
{
    return uni_netbuf_packet_alloc_prefer_normal_ex(payload,
                                                  length,
                                                  flags,
                                                  UNI_NETBUF_CLASS_NORMAL_DATA);
}

uni_packet_info_t *uni_netbuf_packet_alloc_prefer_normal_ex(const uint8_t *payload,
                                                          uint32_t length,
                                                          uint32_t flags,
                                                          uni_netbuf_class_t class_id)
{
    return uni_netbuf_packet_alloc_with_headroom_ex(payload,
                                                    length,
                                                    UNI_NETBUF_FRONT_PAD,
                                                    flags | UNI_NETBUF_F_PREFER_NORMAL,
                                                    class_id);
}

uni_packet_info_t *uni_netbuf_packet_alloc_normal_only(const uint8_t *payload,
                                                     uint32_t length,
                                                     uint32_t flags)
{
    return uni_netbuf_packet_alloc_normal_only_ex(payload,
                                                length,
                                                flags,
                                                UNI_NETBUF_CLASS_NORMAL_DATA);
}

uni_packet_info_t *uni_netbuf_packet_alloc_normal_only_ex(const uint8_t *payload,
                                                        uint32_t length,
                                                        uint32_t flags,
                                                        uni_netbuf_class_t class_id)
{
    uni_netbuf *netbuf;

    netbuf = uni_netbuf_alloc_normal_only_ex((uint32_t)UNI_NETBUF_FRONT_PAD + length,
                                           flags,
                                           class_id);
    if (netbuf == NULL)
    {
        return NULL;
    }

    uni_netbuf_reset(netbuf, UNI_NETBUF_FRONT_PAD, (uint16_t)length);
    if (payload != NULL)
    {
        uni_netbuf_note_memcpy(length);
        memcpy(netbuf->pkt_hdr.data_ptr, payload, length);
    }

    return &netbuf->pkt_hdr;
}

uni_packet_info_t *uni_netbuf_packet_alloc_main_only_with_headroom_ex(const uint8_t *payload,
                                                                      uint32_t length,
                                                                      uint16_t headroom,
                                                                      uint32_t flags,
                                                                      uni_netbuf_class_t class_id)
{
    uni_netbuf *netbuf;
    uint32_t min_len;

    if (length == 0U)
    {
        return NULL;
    }

    min_len = (uint32_t)headroom + length;
    if (min_len < length)
    {
        return NULL;
    }

    netbuf = uni_netbuf_alloc_main_only_ex(min_len, flags, class_id);
    if (netbuf == NULL)
    {
        return NULL;
    }

    if (headroom > (uint16_t)uni_netbuf_pad_size(netbuf))
    {
        uni_netbuf_release(netbuf);
        return NULL;
    }

    uni_netbuf_reset(netbuf, headroom, (uint16_t)length);
    if (payload != NULL)
    {
        uni_netbuf_note_memcpy(length);
        memcpy(netbuf->pkt_hdr.data_ptr, payload, length);
    }

    return &netbuf->pkt_hdr;
}

uni_packet_info_t *uni_netbuf_packet_alloc_with_headroom(const uint8_t *payload,
                                                         uint32_t length,
                                                         uint16_t headroom,
                                                         uint32_t flags)
{
    return uni_netbuf_packet_alloc_with_headroom_ex(payload,
                                                    length,
                                                    headroom,
                                                    flags,
                                                    UNI_NETBUF_CLASS_NORMAL_DATA);
}

uni_packet_info_t *uni_netbuf_packet_alloc_with_headroom_ex(const uint8_t *payload,
                                                            uint32_t length,
                                                            uint16_t headroom,
                                                            uint32_t flags,
                                                            uni_netbuf_class_t class_id)
{
    uni_netbuf *netbuf;

    netbuf = uni_netbuf_alloc_with_headroom_internal(length, headroom, flags, class_id);
    if (netbuf == NULL)
    {
        return NULL;
    }

    uni_netbuf_reset(netbuf, headroom, (uint16_t)length);
    if (payload != NULL)
    {
        uni_netbuf_note_memcpy(length);
        memcpy(netbuf->pkt_hdr.data_ptr, payload, length);
    }

    return &netbuf->pkt_hdr;
}

void uni_netbuf_packet_free(uni_packet_info_t *pkt)
{
    uni_netbuf_release(uni_netbuf_from_packet(pkt));
}

uint8_t *uni_netbuf_data_alloc(uint32_t length, uint32_t flags)
{
    return uni_netbuf_data_alloc_ex(length,
                                    flags,
                                    UNI_NETBUF_CLASS_NORMAL_DATA);
}

uint8_t *uni_netbuf_data_alloc_ex(uint32_t length,
                                  uint32_t flags,
                                  uni_netbuf_class_t class_id)
{
    return uni_netbuf_data_alloc_with_headroom_ex(length,
                                                  UNI_NETBUF_FRONT_PAD,
                                                  flags,
                                                  class_id);
}

uint8_t *uni_netbuf_data_alloc_slow(uint32_t length, uint32_t flags)
{
    return uni_netbuf_data_alloc_prefer_normal(length,
                                             flags);
}

uint8_t *uni_netbuf_data_alloc_slow_ex(uint32_t length,
                                       uint32_t flags,
                                       uni_netbuf_class_t class_id)
{
    return uni_netbuf_data_alloc_prefer_normal_ex(length,
                                                flags,
                                                class_id);
}

uint8_t *uni_netbuf_data_alloc_prefer_normal(uint32_t length, uint32_t flags)
{
    return uni_netbuf_data_alloc_prefer_normal_ex(length,
                                                flags,
                                                UNI_NETBUF_CLASS_NORMAL_DATA);
}

uint8_t *uni_netbuf_data_alloc_prefer_normal_ex(uint32_t length,
                                              uint32_t flags,
                                              uni_netbuf_class_t class_id)
{
    return uni_netbuf_data_alloc_with_headroom_ex(length,
                                                  UNI_NETBUF_FRONT_PAD,
                                                  flags | UNI_NETBUF_F_PREFER_NORMAL,
                                                  class_id);
}

uint8_t *uni_netbuf_data_alloc_normal_only(uint32_t length, uint32_t flags)
{
    return uni_netbuf_data_alloc_normal_only_ex(length,
                                              flags,
                                              UNI_NETBUF_CLASS_NORMAL_DATA);
}

uint8_t *uni_netbuf_data_alloc_normal_only_ex(uint32_t length,
                                            uint32_t flags,
                                            uni_netbuf_class_t class_id)
{
    uni_netbuf *netbuf;

    netbuf = uni_netbuf_alloc_normal_only_ex((uint32_t)UNI_NETBUF_FRONT_PAD + length,
                                           flags,
                                           class_id);
    if (netbuf == NULL)
    {
        return NULL;
    }

    uni_netbuf_reset(netbuf, UNI_NETBUF_FRONT_PAD, 0U);
    return netbuf->pkt_hdr.data_ptr;
}

uint8_t *uni_netbuf_data_alloc_with_headroom(uint32_t length,
                                             uint16_t headroom,
                                             uint32_t flags)
{
    return uni_netbuf_data_alloc_with_headroom_ex(length,
                                                  headroom,
                                                  flags,
                                                  UNI_NETBUF_CLASS_NORMAL_DATA);
}

uint8_t *uni_netbuf_data_alloc_with_headroom_ex(uint32_t length,
                                                uint16_t headroom,
                                                uint32_t flags,
                                                uni_netbuf_class_t class_id)
{
    uni_netbuf *netbuf;

    netbuf = uni_netbuf_alloc_with_headroom_internal(length, headroom, flags, class_id);
    if (netbuf == NULL)
    {
        return NULL;
    }

    uni_netbuf_reset(netbuf, headroom, 0U);
    return netbuf->pkt_hdr.data_ptr;
}

void *uni_netbuf_desc_from_data(uint8_t *buffer)
{
    uni_netbuf *netbuf = uni_netbuf_from_storage_ptr(buffer);
    return (netbuf != NULL) ? &netbuf->pkt_hdr : NULL;
}

void uni_netbuf_free_ref(void *ref)
{
    uni_netbuf_release(uni_netbuf_from_any_ref(ref));
}

void uni_netbuf_track_direction(uni_netbuf *nb, uint8_t direction)
{
    if (nb == NULL || direction == 0U || direction > UNI_NETBUF_DIR_DOWN) return;
    taskENTER_CRITICAL();
    if (nb->refs != 0U && nb->direction == UNI_NETBUF_DIR_NONE)
    {
        nb->direction = direction;
        g_direction_stats[direction].current++;
        if (g_direction_stats[direction].current > g_direction_stats[direction].peak)
            g_direction_stats[direction].peak = g_direction_stats[direction].current;
    }
    taskEXIT_CRITICAL();
}

void uni_netbuf_note_direction_drop(uint8_t direction)
{
    if (direction == 0U || direction > UNI_NETBUF_DIR_DOWN) return;
    taskENTER_CRITICAL();
    g_direction_stats[direction].drops++;
    taskEXIT_CRITICAL();
}

void uni_netbuf_get_direction_stats(uni_netbuf_direction_stats stats[3])
{
    taskENTER_CRITICAL();
    memcpy(stats, g_direction_stats, sizeof(g_direction_stats));
    taskEXIT_CRITICAL();
}

void uni_netbuf_note_direction_submit_error(uint8_t direction)
{
    if (direction == 0U || direction > UNI_NETBUF_DIR_DOWN) return;
    taskENTER_CRITICAL();
    g_direction_stats[direction].submit_errors++;
    taskEXIT_CRITICAL();
}
