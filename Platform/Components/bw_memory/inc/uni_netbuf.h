/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : uni_netbuf.h
Description : Shared network packet buffer management.
History:
***************************************************************************/

#ifndef UNI_NETBUF_H
#define UNI_NETBUF_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UNI_NETBUF_COOKIE_SIZE      32U
/*
 * Unified lower-layer headroom budget reserved ahead of the L2 frame.
 * Different transports consume different portions of this same budget:
 * virtio uses a small packet header, while WiFi/RNDIS may consume a larger
 * share. The data pointer may start anywhere inside this budget.
 */
#define UNI_NETBUF_FRONT_PAD        128U
#define UNI_NETBUF_F_DEVICE_VISIBLE 0x00000001U
#define UNI_NETBUF_F_UNCACHED       0x00000002U
#define UNI_NETBUF_F_PREFER_NORMAL  0x00000004U
/* Runtime-only claim of transport headroom; cleared before USB retires owner.
 * Do not pass this bit to allocation APIs. Does not consume the RX cookie. */
#define UNI_NETBUF_F_TX_HEADROOM_HELD 0x00000008U
/* Legacy aliases kept for source compatibility. */
#define UNI_NETBUF_F_PREFER_SLOW    UNI_NETBUF_F_PREFER_NORMAL
#define UNI_NETBUF_F_PREFER_FAST    UNI_NETBUF_F_PREFER_NORMAL

typedef enum
{
    UNI_PKTTYPE_NULL = 0,
    UNI_PKTTYPE_IP = 1,
    UNI_PKTTYPE_ETHER = 2,
    UNI_PKTTYPE_IP6 = 4,
} uni_packet_type_t;

typedef enum
{
    UNI_NETBUF_POOL_NONE = 0,
    UNI_NETBUF_POOL_MAIN = 1,
    UNI_NETBUF_POOL_NORMAL = 2,
    UNI_NETBUF_POOL_ACK = 3,
    /* Legacy aliases kept for source compatibility. */
    UNI_NETBUF_POOL_SLOW = UNI_NETBUF_POOL_NORMAL,
    UNI_NETBUF_POOL_FAST = UNI_NETBUF_POOL_NORMAL,
} uni_netbuf_pool_type_t;

typedef enum
{
    UNI_NETBUF_CLASS_RX_POSTED = 0,
    UNI_NETBUF_CLASS_FAST_FORWARD = 1,
    UNI_NETBUF_CLASS_NORMAL_DATA = 2,
    UNI_NETBUF_CLASS_CONTROL_CRITICAL = 3,
    UNI_NETBUF_CLASS_COUNT
} uni_netbuf_class_t;

typedef enum
{
    UNI_NETBUF_OWNER_NONE = 0,
    UNI_NETBUF_OWNER_USB = 1,
    UNI_NETBUF_OWNER_WIFI = 2,
    UNI_NETBUF_OWNER_VIRTIO = 3,
    UNI_NETBUF_OWNER_LWIP = 4,
    UNI_NETBUF_OWNER_APP = 5,
    UNI_NETBUF_OWNER_CONTROL = 6,
    UNI_NETBUF_OWNER_COUNT
} uni_netbuf_owner_t;

typedef struct uni_packet_info_tag
{
#ifdef CONFIG_SDIO_ADMA
    uint8_t *data_oprt;
#endif
    uint8_t *data_ptr;
    uint32_t data_len;
    uint32_t pkt_type;
    uint32_t net_id;
    struct uni_packet_info_tag *frag_next;
} uni_packet_info_t;

typedef union
{
    uintptr_t align;
    uint8_t bytes[UNI_NETBUF_COOKIE_SIZE];
} uni_netbuf_cookie;

typedef struct uni_netbuf
{
    struct uni_netbuf *next;
    uint8_t *storage;
    uint16_t storage_len;
    uint16_t data_offset;
    uint16_t data_len;
    uint16_t refs;
    uint16_t flags;
    uint8_t pool_id;
    uint8_t class_id;
    uint8_t owner_id;
    uint8_t direction;
    /* 0: arbitrary CPU access; low 15 bits: aligned CPU header prefix.
     * Bit 15: RX prepared, no CPU-valid bytes until completion. Persist this
     * across free/reallocation for safe DMA recycling and drop recovery. */
    uint16_t cache_head_end;
    /* Read-valid prefix (cache matches RAM), always >= the head prefix.
     * Read-only syncs extend only this field; RX/TX cleans still drain
     * only the possibly-dirty cache_head_end prefix. 0 = whole slot. */
    uint16_t cache_valid_end;
    uni_packet_info_t pkt_hdr;
    uni_netbuf_cookie cookie;
} uni_netbuf;

typedef struct
{
    uint32_t total;
    uint32_t free_count;
    uint32_t low_watermark;
    uint32_t alloc_count;
    uint32_t free_ops;
    uint32_t alloc_fail_count;
} uni_netbuf_pool_stats_snapshot;

typedef struct
{
    uint32_t in_use_total;
    uint32_t peak_in_use_total;
    uint32_t main_in_use;
    uint32_t peak_main_in_use;
    union
    {
        uint32_t normal_in_use;
        uint32_t fast_in_use;
        uint32_t slow_in_use;
    };
    union
    {
        uint32_t peak_normal_in_use;
        uint32_t peak_fast_in_use;
        uint32_t peak_slow_in_use;
    };
    uint32_t alloc_count;
    uint32_t free_ops;
    uint32_t alloc_fail_count;
} uni_netbuf_class_stats_snapshot;

typedef struct
{
    uint32_t in_use_total;
    uint32_t peak_in_use_total;
    uint32_t main_in_use;
    uint32_t peak_main_in_use;
    union
    {
        uint32_t normal_in_use;
        uint32_t fast_in_use;
        uint32_t slow_in_use;
    };
    union
    {
        uint32_t peak_normal_in_use;
        uint32_t peak_fast_in_use;
        uint32_t peak_slow_in_use;
    };
} uni_netbuf_owner_stats_snapshot;

typedef struct
{
    uint32_t main_in_use;
    uint32_t peak_main_in_use;
    union
    {
        uint32_t normal_in_use;
        uint32_t fast_in_use;
        uint32_t slow_in_use;
    };
    union
    {
        uint32_t peak_normal_in_use;
        uint32_t peak_fast_in_use;
        uint32_t peak_slow_in_use;
    };
} uni_netbuf_class_owner_stats_snapshot;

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
} uni_netbuf_debug_stats_snapshot;

int uni_netbuf_init(void);
uni_netbuf *uni_netbuf_alloc(uint32_t min_len, uint32_t flags);
uni_netbuf *uni_netbuf_alloc_ex(uint32_t min_len, uint32_t flags, uni_netbuf_class_t class_id);
/* Legacy alias: prefer the cached normal-path pool first, then fall back to the transit pool. */
uni_netbuf *uni_netbuf_alloc_slow(uint32_t min_len, uint32_t flags);
uni_netbuf *uni_netbuf_alloc_slow_ex(uint32_t min_len, uint32_t flags, uni_netbuf_class_t class_id);
uni_netbuf *uni_netbuf_alloc_prefer_normal(uint32_t min_len, uint32_t flags);
uni_netbuf *uni_netbuf_alloc_prefer_normal_ex(uint32_t min_len,
                                              uint32_t flags,
                                              uni_netbuf_class_t class_id);
/* Strict normal-pool allocation. Fails if the request does not fit the normal pool or the normal pool is empty. */
uni_netbuf *uni_netbuf_alloc_normal_only(uint32_t min_len, uint32_t flags);
uni_netbuf *uni_netbuf_alloc_normal_only_ex(uint32_t min_len,
                                            uint32_t flags,
                                            uni_netbuf_class_t class_id);
/* Strict main-pool allocation. Fails if the request does not fit the main pool or the main pool is empty. */
uni_netbuf *uni_netbuf_alloc_main_only(uint32_t min_len, uint32_t flags);
uni_netbuf *uni_netbuf_alloc_main_only_ex(uint32_t min_len,
                                          uint32_t flags,
                                          uni_netbuf_class_t class_id);
/* Private rescue pool: no MAIN/normal fallback and no CP visibility claim.
 * frame_len includes the full L2 frame; retain the transport headroom. */
uni_netbuf *uni_netbuf_alloc_ack(uint32_t frame_len);
void uni_netbuf_get_ack_pool_stats(uni_netbuf_pool_stats_snapshot *stats);
enum { UNI_NETBUF_DIR_NONE, UNI_NETBUF_DIR_UP, UNI_NETBUF_DIR_DOWN };
typedef struct
{
    uint32_t current, peak, drops, submit_errors;
} uni_netbuf_direction_stats;
void uni_netbuf_track_direction(uni_netbuf *nb, uint8_t direction);
void uni_netbuf_note_direction_drop(uint8_t direction);
void uni_netbuf_note_direction_submit_error(uint8_t direction);
void uni_netbuf_get_direction_stats(uni_netbuf_direction_stats stats[3]);
void uni_netbuf_retain(uni_netbuf *netbuf);
void uni_netbuf_retain_from_isr(uni_netbuf *netbuf);
void uni_netbuf_release(uni_netbuf *netbuf);
void uni_netbuf_release_from_isr(uni_netbuf *netbuf);
void uni_netbuf_reset(uni_netbuf *netbuf, uint16_t data_offset, uint16_t data_len);
uint8_t *uni_netbuf_storage(uni_netbuf *netbuf);
uint32_t uni_netbuf_storage_size(const uni_netbuf *netbuf);
uint32_t uni_netbuf_pad_size(const uni_netbuf *netbuf);
uint8_t *uni_netbuf_phys_data(uni_netbuf *netbuf);
uint32_t uni_netbuf_phys_capacity(const uni_netbuf *netbuf);
uint8_t *uni_netbuf_data(uni_netbuf *netbuf);
uint32_t uni_netbuf_data_capacity(const uni_netbuf *netbuf);
uint32_t uni_netbuf_data_len(const uni_netbuf *netbuf);
uint32_t uni_netbuf_headroom(const uni_netbuf *netbuf);
uint32_t uni_netbuf_tailroom(const uni_netbuf *netbuf);
uint32_t uni_netbuf_flags(const uni_netbuf *netbuf);
uni_netbuf_pool_type_t uni_netbuf_pool_type(const uni_netbuf *netbuf);
uni_netbuf_class_t uni_netbuf_class_type(const uni_netbuf *netbuf);
const char *uni_netbuf_class_name(uni_netbuf_class_t class_id);
uni_netbuf_owner_t uni_netbuf_live_owner(const uni_netbuf *netbuf);
const char *uni_netbuf_owner_name(uni_netbuf_owner_t owner_id);
void uni_netbuf_set_live_owner(uni_netbuf *netbuf, uni_netbuf_owner_t owner_id);
void uni_netbuf_set_live_owner_from_isr(uni_netbuf *netbuf, uni_netbuf_owner_t owner_id);
int uni_netbuf_is_uncached(const uni_netbuf *netbuf);
/* These APIs require exclusive ownership (or immutable shared TX storage).
 * Call cpu_read_all BEFORE a CPU body read/write, including copy/checksum.
 * Header-only DMA forwarding must not modify the body or tail padding. */
void uni_netbuf_dma_rx_prepare(uni_netbuf *netbuf);
void uni_netbuf_dma_rx_complete(uni_netbuf *netbuf, uint32_t frame_offset, uint32_t frame_len);
void uni_netbuf_cpu_read_all(uni_netbuf *netbuf);
/* Read-only copy fast path: syncs only the bytes [addr, addr+len) that the
 * caller actually reads, lazily extending the read-valid prefix. Prefer
 * this over cpu_read_all for pure copies; it leaves the DMA tail and the
 * dirty prefix untouched. */
void uni_netbuf_cpu_read_range_len(const void *addr, uint32_t len);
/* Bounded CPU write path: makes [addr, addr+len) writable (invalidating
 * newly covered lines so partial-line stores read current RAM) and grows
 * the dirty prefix to exactly the written extent. */
void uni_netbuf_cpu_write_range_len(const void *addr, uint32_t len);
/* Unknown-extent fallback: syncs the whole remaining slot. */
void uni_netbuf_cpu_read_range(const void *addr);
/* Returns 1 for a live pool range handled here, 0 for ordinary memory. */
int uni_netbuf_dma_clean_range(const void *addr, uint32_t len);
int uni_netbuf_reserve(uni_netbuf *netbuf, uint16_t headroom);
uint8_t *uni_netbuf_push(uni_netbuf *netbuf, uint16_t len);
uint8_t *uni_netbuf_pull(uni_netbuf *netbuf, uint16_t len);
uint8_t *uni_netbuf_put(uni_netbuf *netbuf, uint16_t len);
int uni_netbuf_trim(uni_netbuf *netbuf, uint16_t len);
uni_packet_info_t *uni_netbuf_packet(uni_netbuf *netbuf);
uni_netbuf *uni_netbuf_from_packet(uni_packet_info_t *pkt);
void *uni_netbuf_cookie_ptr(uni_netbuf *netbuf);
void uni_netbuf_get_pool_stats(uni_netbuf_pool_stats_snapshot *main_stats,
                               uni_netbuf_pool_stats_snapshot *normal_stats);
void uni_netbuf_get_window_low(uint32_t *main_free, uint32_t *normal_free);
void uni_netbuf_get_class_stats(uni_netbuf_class_stats_snapshot *stats_array,
                                uint32_t stats_count);
void uni_netbuf_get_owner_stats(uni_netbuf_owner_stats_snapshot *stats_array,
                                uint32_t stats_count);
void uni_netbuf_get_class_owner_stats(uni_netbuf_class_owner_stats_snapshot *stats_matrix,
                                      uint32_t class_count,
                                      uint32_t owner_count);
void uni_netbuf_get_debug_stats(uni_netbuf_debug_stats_snapshot *stats);
void uni_netbuf_note_cache_clean(const uni_netbuf *netbuf, uint32_t len);
void uni_netbuf_note_cache_invalidate(const uni_netbuf *netbuf, uint32_t len);
void uni_netbuf_note_cache_clean_invalidate(const uni_netbuf *netbuf, uint32_t len);
void uni_netbuf_note_memcpy(uint32_t len);
void uni_netbuf_note_tx_fallback_copy(uint32_t len);
void uni_netbuf_note_rx_fallback_copy(uint32_t len);

uni_packet_info_t *uni_netbuf_packet_alloc(const uint8_t *payload, uint32_t length, uint32_t flags);
uni_packet_info_t *uni_netbuf_packet_alloc_ex(const uint8_t *payload,
                                              uint32_t length,
                                              uint32_t flags,
                                              uni_netbuf_class_t class_id);
/* Legacy alias: prefer the cached normal-path pool first, then fall back to the transit pool. */
uni_packet_info_t *uni_netbuf_packet_alloc_slow(const uint8_t *payload,
                                                uint32_t length,
                                                uint32_t flags);
uni_packet_info_t *uni_netbuf_packet_alloc_slow_ex(const uint8_t *payload,
                                                   uint32_t length,
                                                   uint32_t flags,
                                                   uni_netbuf_class_t class_id);
uni_packet_info_t *uni_netbuf_packet_alloc_prefer_normal(const uint8_t *payload,
                                                         uint32_t length,
                                                         uint32_t flags);
uni_packet_info_t *uni_netbuf_packet_alloc_prefer_normal_ex(const uint8_t *payload,
                                                            uint32_t length,
                                                            uint32_t flags,
                                                            uni_netbuf_class_t class_id);
uni_packet_info_t *uni_netbuf_packet_alloc_normal_only(const uint8_t *payload,
                                                       uint32_t length,
                                                       uint32_t flags);
uni_packet_info_t *uni_netbuf_packet_alloc_normal_only_ex(const uint8_t *payload,
                                                          uint32_t length,
                                                          uint32_t flags,
                                                          uni_netbuf_class_t class_id);
uni_packet_info_t *uni_netbuf_packet_alloc_main_only_with_headroom_ex(const uint8_t *payload,
                                                                      uint32_t length,
                                                                      uint16_t headroom,
                                                                      uint32_t flags,
                                                                      uni_netbuf_class_t class_id);
uni_packet_info_t *uni_netbuf_packet_alloc_with_headroom(const uint8_t *payload,
                                                         uint32_t length,
                                                         uint16_t headroom,
                                                         uint32_t flags);
uni_packet_info_t *uni_netbuf_packet_alloc_with_headroom_ex(const uint8_t *payload,
                                                            uint32_t length,
                                                            uint16_t headroom,
                                                            uint32_t flags,
                                                            uni_netbuf_class_t class_id);
void uni_netbuf_packet_free(uni_packet_info_t *pkt);
uint8_t *uni_netbuf_data_alloc(uint32_t length, uint32_t flags);
uint8_t *uni_netbuf_data_alloc_ex(uint32_t length,
                                  uint32_t flags,
                                  uni_netbuf_class_t class_id);
/* Legacy alias: prefer the cached normal-path pool first, then fall back to the transit pool. */
uint8_t *uni_netbuf_data_alloc_slow(uint32_t length, uint32_t flags);
uint8_t *uni_netbuf_data_alloc_slow_ex(uint32_t length,
                                       uint32_t flags,
                                       uni_netbuf_class_t class_id);
uint8_t *uni_netbuf_data_alloc_prefer_normal(uint32_t length, uint32_t flags);
uint8_t *uni_netbuf_data_alloc_prefer_normal_ex(uint32_t length,
                                                uint32_t flags,
                                                uni_netbuf_class_t class_id);
uint8_t *uni_netbuf_data_alloc_normal_only(uint32_t length, uint32_t flags);
uint8_t *uni_netbuf_data_alloc_normal_only_ex(uint32_t length,
                                              uint32_t flags,
                                              uni_netbuf_class_t class_id);
uint8_t *uni_netbuf_data_alloc_with_headroom(uint32_t length,
                                             uint16_t headroom,
                                             uint32_t flags);
uint8_t *uni_netbuf_data_alloc_with_headroom_ex(uint32_t length,
                                                uint16_t headroom,
                                                uint32_t flags,
                                                uni_netbuf_class_t class_id);
void *uni_netbuf_desc_from_data(uint8_t *buffer);
void uni_netbuf_free_ref(void *ref);

#ifdef __cplusplus
}
#endif

#endif /* UNI_NETBUF_H */
