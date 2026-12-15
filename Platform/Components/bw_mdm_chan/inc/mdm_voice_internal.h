/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : mdm_voice_internal.h
Description : Lock-free 64B cache-isolated SPSC ring for AMR-NB/AMR-WB voice frames.
History:
***************************************************************************/

/*
 * mdm_voice_internal.h — 语音实时流双向 SPSC 共享环（AP Cacheable / CP Non-Cacheable）
 *
 * 内存布局（总长 4352B = 2 × 2176B，严格 64B Cache Line 隔离，无伪共享）：
 *   mdm_voice_shm_t (4352B):
 *     ul_ring (2176B, AP->CP 上行 AMR-NB/AMR-WB 裸帧)
 *     dl_ring (2176B, CP->AP 下行 AMR-NB/AMR-WB 裸帧)
 *
 *   oneway_voice_ring_t (2176B):
 *     0x000..0x03F  prod (64B, 仅 Producer 写：wr_idx/push_cnt/drop_cnt)
 *     0x040..0x07F  cons (64B, 仅 Consumer 写：rd_idx/pop_cnt/peer_ready)
 *     0x080..0x87F  slots[16][128B]（每槽 16B 帧头 + 112B 净荷 = 2 条 Cache Line）
 */
#ifndef MDM_VOICE_INTERNAL_H
#define MDM_VOICE_INTERNAL_H

#include "mdm_voice.h"
#include "mdm_chan_pool_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 语音门铃 wire ABI：6..9 被 CP master 的 RTK/LAE 通道占用，VOICE 统一冻结为 10；evt_type=2 独立于各自枚举。 */
#define MDM_VOICE_AMP_CMD       10u
#define MDM_VOICE_AMP_EVT_MSG   2u

#define MDM_VOICE_MAGIC         0x564F4943u /* "VOIC" */
#define MDM_VOICE_VER           1u
#define MDM_VOICE_RING_DEPTH    16u
#define MDM_VOICE_SLOT_SIZE     128u
#define MDM_VOICE_ONEWAY_SIZE   2176u
#define MDM_VOICE_TOTAL_SIZE    4352u


/* ---- 语音环方向 ---- */
typedef enum
{
    MDM_VOICE_DIR_UL = 0,
    MDM_VOICE_DIR_DL = 1
} mdm_voice_dir_e;

/* ---- 128B 固定槽位（2 × 64B Cache Line） ---- */
typedef struct
{
    mdm_voice_hdr_t hdr;
    uint8_t         payload[MDM_VOICE_MAX_PAYLOAD];
} mdm_voice_slot_t;

/* ---- Producer 只写控制区（64B） ---- */
typedef struct
{
    uint32_t magic;
    uint16_t version;
    uint8_t  dir;
    uint8_t  ready;
    uint32_t wr_idx;
    uint32_t push_cnt;
    uint32_t drop_cnt;
    uint8_t  rsv[44];
} mdm_voice_prod_t;

/* ---- Consumer 只写控制区（64B） ---- */
typedef struct
{
    uint32_t rd_idx;
    uint32_t pop_cnt;
    uint8_t  peer_ready;
    uint8_t  rsv[55];
} mdm_voice_cons_t;

/* ---- 单向 2176B 语音环 ---- */
typedef struct
{
    mdm_voice_prod_t prod;
    mdm_voice_cons_t cons;
    mdm_voice_slot_t slots[MDM_VOICE_RING_DEPTH];
} oneway_voice_ring_t;

/* ---- 双向 4352B 语音共享区 ---- */
typedef struct
{
    oneway_voice_ring_t ul_ring;
    oneway_voice_ring_t dl_ring;
} mdm_voice_shm_t;

_Static_assert(sizeof(mdm_voice_hdr_t) == MDM_VOICE_HDR_SIZE, "mdm_voice_hdr_t must be 16 bytes");
_Static_assert(sizeof(mdm_voice_slot_t) == MDM_VOICE_SLOT_SIZE, "mdm_voice_slot_t must be 128 bytes");
_Static_assert(sizeof(mdm_voice_prod_t) == 64u, "mdm_voice_prod_t must be 64 bytes");
_Static_assert(sizeof(mdm_voice_cons_t) == 64u, "mdm_voice_cons_t must be 64 bytes");
_Static_assert(sizeof(oneway_voice_ring_t) == MDM_VOICE_ONEWAY_SIZE,
               "oneway_voice_ring_t must be 2176 bytes");
_Static_assert(sizeof(mdm_voice_shm_t) == MDM_VOICE_TOTAL_SIZE,
               "mdm_voice_shm_t must be 4352 bytes");
_Static_assert((offsetof(oneway_voice_ring_t, cons) % 64u) == 0u, "cons must be 64B aligned");
_Static_assert((offsetof(oneway_voice_ring_t, slots) % 64u) == 0u, "slots must be 64B aligned");

int      mdm_voice_shm_init(mdm_voice_shm_t *shm, const modem_ctl_chan_mem_ops_t *mem_ops);
int      mdm_voice_shm_attach(mdm_voice_shm_t *shm, const modem_ctl_chan_mem_ops_t *mem_ops);
int      mdm_voice_ring_push(oneway_voice_ring_t *ring, const mdm_voice_hdr_t *hdr,
                             const void *payload, const modem_ctl_chan_mem_ops_t *mem_ops);
int      mdm_voice_ring_pop(oneway_voice_ring_t *ring, mdm_voice_hdr_t *hdr_out,
                            void *payload_out, uint16_t max_len,
                            const modem_ctl_chan_mem_ops_t *mem_ops);
uint32_t mdm_voice_ring_pending(const oneway_voice_ring_t *ring,
                                const modem_ctl_chan_mem_ops_t *mem_ops);
int      mdm_voice_ring_flush(oneway_voice_ring_t *ring, const modem_ctl_chan_mem_ops_t *mem_ops);

#ifdef __cplusplus
}
#endif

#endif /* MDM_VOICE_INTERNAL_H */
