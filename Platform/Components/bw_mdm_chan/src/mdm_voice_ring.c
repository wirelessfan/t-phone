/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : mdm_voice_ring.c
Description : Lock-free 64B cache-isolated SPSC ring for AMR-NB/AMR-WB voice frames.
History:
***************************************************************************/

#include "mdm_voice_internal.h"
#include <string.h>

static void prvVoiceBarrier(const modem_ctl_chan_mem_ops_t *ops)
{
    if (ops != NULL && ops->memory_barrier != NULL)
    {
        ops->memory_barrier(ops->ctx);
    }
    else
    {
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
    }
}

static void prvVoiceClean(const modem_ctl_chan_mem_ops_t *ops, const void *addr, size_t len)
{
    if (len > 0u && ops != NULL && ops->dcache_clean != NULL)
    {
        ops->dcache_clean(addr, len, ops->ctx);
    }
    prvVoiceBarrier(ops);
}

static void prvVoiceInvalidate(const modem_ctl_chan_mem_ops_t *ops, const void *addr, size_t len)
{
    if (len > 0u && ops != NULL && ops->dcache_invalidate != NULL)
    {
        ops->dcache_invalidate(addr, len, ops->ctx);
    }
    prvVoiceBarrier(ops);
}

static uint32_t prvReadU32(const uint32_t *p)
{
    return *(const volatile uint32_t *)p;
}

static void prvWriteU32(uint32_t *p, uint32_t v)
{
    *(volatile uint32_t *)p = v;
}

static uint16_t prvReadU16(const uint16_t *p)
{
    return *(const volatile uint16_t *)p;
}

static uint8_t prvReadU8(const uint8_t *p)
{
    return *(const volatile uint8_t *)p;
}

static void prvInitRing(oneway_voice_ring_t *ring, mdm_voice_dir_e dir)
{
    ring->prod.magic   = MDM_VOICE_MAGIC;
    ring->prod.version = MDM_VOICE_VER;
    ring->prod.dir     = (uint8_t)dir;
    ring->prod.ready   = 1u;
    if (dir == MDM_VOICE_DIR_DL)
    {
        ring->cons.peer_ready = 1u;
    }
}

static int prvCheckRingHeader(const oneway_voice_ring_t *ring, uint8_t expected_dir)
{
    if (prvReadU32(&ring->prod.magic) != MDM_VOICE_MAGIC ||
        prvReadU16(&ring->prod.version) != MDM_VOICE_VER ||
        prvReadU8(&ring->prod.dir) != expected_dir ||
        prvReadU8(&ring->prod.ready) == 0u)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }
    return MODEM_CTL_CHAN_OK;
}

/**
 * @brief AP 侧初始化双向 4352B 语音共享环并刷回物理内存。
 * @param shm     64B 对齐的语音共享区指针。
 * @param mem_ops 平台 Cache 与屏障钩子。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdm_voice_shm_init(mdm_voice_shm_t *shm, const modem_ctl_chan_mem_ops_t *mem_ops)
{
    if (shm == NULL || (((uintptr_t)shm & 63u) != 0u))
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }

    memset(shm, 0, sizeof(*shm));
    prvInitRing(&shm->ul_ring, MDM_VOICE_DIR_UL);
    prvInitRing(&shm->dl_ring, MDM_VOICE_DIR_DL);
    prvVoiceClean(mem_ops, shm, sizeof(*shm));
    return MODEM_CTL_CHAN_OK;
}

/**
 * @brief CP 侧校验并挂载 AP 初始化的双向语音共享环。
 * @param shm     64B 对齐的语音共享区指针。
 * @param mem_ops 平台 Cache 与屏障钩子（CP Non-Cacheable 传 NULL 或仅屏障）。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdm_voice_shm_attach(mdm_voice_shm_t *shm, const modem_ctl_chan_mem_ops_t *mem_ops)
{
    if (shm == NULL || (((uintptr_t)shm & 63u) != 0u))
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }

    prvVoiceInvalidate(mem_ops, &shm->ul_ring.prod, 64u);
    prvVoiceInvalidate(mem_ops, &shm->dl_ring.prod, 64u);
    if (prvCheckRingHeader(&shm->ul_ring, MDM_VOICE_DIR_UL) != MODEM_CTL_CHAN_OK ||
        prvCheckRingHeader(&shm->dl_ring, MDM_VOICE_DIR_DL) != MODEM_CTL_CHAN_OK)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }

    *(volatile uint8_t *)&shm->ul_ring.cons.peer_ready = 1u;
    prvVoiceClean(mem_ops, &shm->ul_ring.cons, 64u);
    return MODEM_CTL_CHAN_OK;
}

/**
 * @brief Producer 向单向语音环推入一帧 AMR 语音数据。
 * @param ring    单向语音环指针。
 * @param hdr     16B 语音帧头。
 * @param payload AMR 裸帧净荷（payload_len == 0 时可为 NULL）。
 * @param mem_ops 平台 Cache 与屏障钩子。
 * @return MODEM_CTL_CHAN_OK 成功，满环返回 MODEM_CTL_CHAN_ERR_BUSY。
 */
int mdm_voice_ring_push(oneway_voice_ring_t *ring, const mdm_voice_hdr_t *hdr,
                        const void *payload, const modem_ctl_chan_mem_ops_t *mem_ops)
{
    uint32_t          wr;
    uint32_t          rd;
    mdm_voice_slot_t *slot;

    if (ring == NULL || hdr == NULL || (hdr->payload_len > 0u && payload == NULL))
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }
    if (hdr->payload_len > MDM_VOICE_MAX_PAYLOAD)
    {
        return MODEM_CTL_CHAN_ERR_TOO_LARGE;
    }
    if (prvReadU32(&ring->prod.magic) != MDM_VOICE_MAGIC || prvReadU8(&ring->prod.ready) == 0u)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }

    prvVoiceInvalidate(mem_ops, &ring->cons, 64u);
    wr = prvReadU32(&ring->prod.wr_idx);
    rd = prvReadU32(&ring->cons.rd_idx);
    if ((wr - rd) >= MDM_VOICE_RING_DEPTH)
    {
        prvWriteU32(&ring->prod.drop_cnt, prvReadU32(&ring->prod.drop_cnt) + 1u);
        return MODEM_CTL_CHAN_ERR_BUSY;
    }

    slot = &ring->slots[wr & (MDM_VOICE_RING_DEPTH - 1u)];
    slot->hdr = *hdr;
    if (hdr->payload_len > 0u)
    {
        memcpy(slot->payload, payload, hdr->payload_len);
    }
    prvVoiceClean(mem_ops, slot, sizeof(*slot));

    prvWriteU32(&ring->prod.wr_idx, wr + 1u);
    prvWriteU32(&ring->prod.push_cnt, prvReadU32(&ring->prod.push_cnt) + 1u);
    prvVoiceClean(mem_ops, &ring->prod, 64u);
    return MODEM_CTL_CHAN_OK;
}

/**
 * @brief Consumer 从单向语音环弹出一帧 AMR 语音数据并更新 rd_idx 本地释放。
 * @param ring        单向语音环指针。
 * @param hdr_out     输出 16B 语音帧头。
 * @param payload_out 输出净荷缓冲区（max_len == 0 时可为 NULL）。
 * @param max_len     输出缓冲区最大字节数。
 * @param mem_ops     平台 Cache 与屏障钩子。
 * @return MODEM_CTL_CHAN_OK 成功，空环返回 MODEM_CTL_CHAN_ERR_BUSY。
 */
int mdm_voice_ring_pop(oneway_voice_ring_t *ring, mdm_voice_hdr_t *hdr_out,
                       void *payload_out, uint16_t max_len,
                       const modem_ctl_chan_mem_ops_t *mem_ops)
{
    uint32_t          wr;
    uint32_t          rd;
    mdm_voice_slot_t *slot;
    uint16_t          plen;
    int               rc = MODEM_CTL_CHAN_OK;

    if (ring == NULL || hdr_out == NULL || (max_len > 0u && payload_out == NULL))
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }

    prvVoiceInvalidate(mem_ops, &ring->prod, 64u);
    if (prvReadU32(&ring->prod.magic) != MDM_VOICE_MAGIC || prvReadU8(&ring->prod.ready) == 0u)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }

    wr = prvReadU32(&ring->prod.wr_idx);
    rd = prvReadU32(&ring->cons.rd_idx);
    if (wr == rd)
    {
        return MODEM_CTL_CHAN_ERR_BUSY;
    }

    slot = &ring->slots[rd & (MDM_VOICE_RING_DEPTH - 1u)];
    prvVoiceInvalidate(mem_ops, slot, sizeof(*slot));

    *hdr_out = slot->hdr;
    plen = hdr_out->payload_len;
    if (plen > MDM_VOICE_MAX_PAYLOAD || plen > max_len)
    {
        rc = MODEM_CTL_CHAN_ERR_TOO_LARGE;
    }
    else if (plen > 0u)
    {
        memcpy(payload_out, slot->payload, plen);
    }

    prvWriteU32(&ring->cons.rd_idx, rd + 1u);
    prvWriteU32(&ring->cons.pop_cnt, prvReadU32(&ring->cons.pop_cnt) + 1u);
    prvVoiceClean(mem_ops, &ring->cons, 64u);
    return rc;
}

/**
 * @brief Consumer 查询单向语音环中待读取的帧数。
 * @param ring    单向语音环指针。
 * @param mem_ops 平台 Cache 与屏障钩子。
 * @return 待读帧数。
 */
uint32_t mdm_voice_ring_pending(const oneway_voice_ring_t *ring,
                                const modem_ctl_chan_mem_ops_t *mem_ops)
{
    uint32_t wr;
    uint32_t rd;

    if (ring == NULL)
    {
        return 0u;
    }
    prvVoiceInvalidate(mem_ops, &ring->prod, 64u);
    wr = prvReadU32(&ring->prod.wr_idx);
    rd = prvReadU32(&ring->cons.rd_idx);
    return wr - rd;
}

/**
 * @brief Consumer 清空滞留积压帧（同步 rd_idx 到 wr_idx，降低语音延迟）。
 * @param ring    单向语音环指针。
 * @param mem_ops 平台 Cache 与屏障钩子。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdm_voice_ring_flush(oneway_voice_ring_t *ring, const modem_ctl_chan_mem_ops_t *mem_ops)
{
    uint32_t wr;

    if (ring == NULL)
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }
    prvVoiceInvalidate(mem_ops, &ring->prod, 64u);
    if (prvReadU32(&ring->prod.magic) != MDM_VOICE_MAGIC || prvReadU8(&ring->prod.ready) == 0u)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }

    wr = prvReadU32(&ring->prod.wr_idx);
    prvWriteU32(&ring->cons.rd_idx, wr);
    prvVoiceClean(mem_ops, &ring->cons, 64u);
    return MODEM_CTL_CHAN_OK;
}
