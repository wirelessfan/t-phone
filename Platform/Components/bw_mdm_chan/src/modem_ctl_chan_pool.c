/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : modem_ctl_chan_pool.c
Description : 16KB bidirectional shared memory pool with 64B cache-line isolation.
History:
***************************************************************************/

#include "mdm_chan_pool_internal.h"
#include <string.h>

#define POOL_ALIGN64_UP(v) (((size_t)(v) + 63u) & ~(size_t)63u)

static void prvMemBarrier(const modem_ctl_chan_mem_ops_t *ops)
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

static void prvDcacheClean(const modem_ctl_chan_mem_ops_t *ops, const void *addr, size_t len)
{
    if (len > 0u && ops != NULL && ops->dcache_clean != NULL)
    {
        ops->dcache_clean(addr, len, ops->ctx);
    }
    prvMemBarrier(ops);
}

static void prvDcacheInvalidate(const modem_ctl_chan_mem_ops_t *ops, const void *addr, size_t len)
{
    if (len > 0u && ops != NULL && ops->dcache_invalidate != NULL)
    {
        ops->dcache_invalidate(addr, len, ops->ctx);
    }
    prvMemBarrier(ops);
}

static uint16_t prvReadU16(const uint16_t *p)
{
    return *(const volatile uint16_t *)p;
}

static void prvWriteU16(uint16_t *p, uint16_t v)
{
    *(volatile uint16_t *)p = v;
}

static uint32_t prvReadU32(const uint32_t *p)
{
    return *(const volatile uint32_t *)p;
}

static void prvWriteU32(uint32_t *p, uint32_t v)
{
    *(volatile uint32_t *)p = v;
}

static uint8_t prvReadU8(const uint8_t *p)
{
    return *(const volatile uint8_t *)p;
}

static void prvWriteU8(uint8_t *p, uint8_t v)
{
    *(volatile uint8_t *)p = v;
}

static void prvInitOneway(oneway_pool_t *pool, modem_ctl_pool_dir_e dir)
{
    pool->header.prod.magic   = MODEM_CTL_POOL_MAGIC;
    pool->header.prod.version = MODEM_CTL_POOL_VER;
    pool->header.prod.dir     = (uint8_t)dir;
    pool->header.prod.ready   = 1u;
    if (dir == MODEM_CTL_POOL_DIR_M2A)
    {
        pool->header.cons.peer_ready = 1u;
    }
}

static int prvCheckProdHeader(const oneway_pool_t *pool, uint8_t expected_dir)
{
    if (prvReadU32(&pool->header.prod.magic) != MODEM_CTL_POOL_MAGIC ||
        prvReadU16(&pool->header.prod.version) != MODEM_CTL_POOL_VER ||
        prvReadU8(&pool->header.prod.dir) != expected_dir ||
        prvReadU8(&pool->header.prod.ready) == 0u)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }
    return MODEM_CTL_CHAN_OK;
}

static int prvFindFreeBits(uint16_t used, uint8_t count, uint8_t need)
{
    uint16_t mask = (need == 2u) ? 0x3u : 0x1u;
    for (uint8_t i = 0u; i + need <= count; i++)
    {
        if ((used & (uint16_t)(mask << i)) == 0u)
        {
            return (int)i;
        }
    }
    return -1;
}

static uint16_t prvMaskOf(uint8_t idx, uint8_t cnt)
{
    return (uint16_t)(((cnt == 2u) ? 0x3u : 0x1u) << idx);
}

static int prvIsSlotOccupied(const oneway_pool_t *pool, uint8_t pool_id, uint16_t mask)
{
    const uint16_t *prod_bm = (pool_id == MODEM_CTL_POOL_ID_SMALL)
                                  ? &pool->header.prod.small_bitmap
                                  : &pool->header.prod.k1_bitmap;
    const uint16_t *cons_bm = (pool_id == MODEM_CTL_POOL_ID_SMALL)
                                  ? &pool->header.cons.small_free_bitmap
                                  : &pool->header.cons.k1_free_bitmap;

    return (((prvReadU16(prod_bm) ^ prvReadU16(cons_bm)) & mask) == mask) ? 1 : 0;
}

static int prvDescValidAndPtr(oneway_pool_t *pool, const mdmctrl_pool_desc_t *desc, void **ptr)
{
    if (pool == NULL || desc == NULL || desc->rsv != 0u ||
        prvReadU32(&pool->header.prod.magic) != MODEM_CTL_POOL_MAGIC ||
        prvReadU16(&pool->header.prod.version) != MODEM_CTL_POOL_VER ||
        desc->dir != prvReadU8(&pool->header.prod.dir) ||
        (desc->blk_cnt != 1u && desc->blk_cnt != 2u))
    {
        return MODEM_CTL_CHAN_ERR_BAD_DESC;
    }

    if (desc->pool_id == MODEM_CTL_POOL_ID_SMALL)
    {
        if ((uint32_t)desc->blk_idx + desc->blk_cnt > MODEM_CTL_POOL_SMALL_CNT ||
            desc->data_len > (uint16_t)desc->blk_cnt * MODEM_CTL_POOL_SMALL_SIZE)
        {
            return MODEM_CTL_CHAN_ERR_BAD_DESC;
        }
        *ptr = pool->small_pool[desc->blk_idx];
        return MODEM_CTL_CHAN_OK;
    }

    if (desc->pool_id == MODEM_CTL_POOL_ID_K1)
    {
        if ((uint32_t)desc->blk_idx + desc->blk_cnt > MODEM_CTL_POOL_K1_CNT ||
            desc->data_len > (uint16_t)desc->blk_cnt * MODEM_CTL_POOL_K1_SIZE)
        {
            return MODEM_CTL_CHAN_ERR_BAD_DESC;
        }
        *ptr = pool->k1_pool[desc->blk_idx];
        return MODEM_CTL_CHAN_OK;
    }

    return MODEM_CTL_CHAN_ERR_BAD_DESC;
}

/**
 * @brief AP 侧初始化 16KB 双向共享内存池并刷回物理内存。
 * @param shm     64B 对齐的 mdmctrl_pool_t 共享池指针。
 * @param mem_ops 平台 D-Cache 与屏障操作集（全 Non-Cacheable 可传 NULL）。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdmctrl_pool_init(mdmctrl_pool_t *shm, const modem_ctl_chan_mem_ops_t *mem_ops)
{
    if (shm == NULL || (((uintptr_t)shm & (MODEM_CTL_POOL_CACHE_LINE - 1u)) != 0u))
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }

    memset(shm, 0, sizeof(*shm));
    prvInitOneway(&shm->a2m_pool, MODEM_CTL_POOL_DIR_A2M);
    prvInitOneway(&shm->m2a_pool, MODEM_CTL_POOL_DIR_M2A);
    prvDcacheClean(mem_ops, shm, sizeof(*shm));
    return MODEM_CTL_CHAN_OK;
}

/**
 * @brief CP 侧校验并挂载 AP 已初始化的 16KB 双向共享内存池。
 * @param shm     64B 对齐的 mdmctrl_pool_t 共享池指针。
 * @param mem_ops 平台 D-Cache 与屏障操作集（CP Non-Cacheable 传 NULL）。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdmctrl_pool_attach(mdmctrl_pool_t *shm, const modem_ctl_chan_mem_ops_t *mem_ops)
{
    if (shm == NULL || (((uintptr_t)shm & (MODEM_CTL_POOL_CACHE_LINE - 1u)) != 0u))
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }

    prvDcacheInvalidate(mem_ops, &shm->a2m_pool.header.prod, MODEM_CTL_POOL_CACHE_LINE);
    prvDcacheInvalidate(mem_ops, &shm->m2a_pool.header.prod, MODEM_CTL_POOL_CACHE_LINE);
    if (prvCheckProdHeader(&shm->a2m_pool, MODEM_CTL_POOL_DIR_A2M) != MODEM_CTL_CHAN_OK ||
        prvCheckProdHeader(&shm->m2a_pool, MODEM_CTL_POOL_DIR_M2A) != MODEM_CTL_CHAN_OK)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }

    prvWriteU8(&shm->a2m_pool.header.cons.peer_ready, 1u);
    prvDcacheClean(mem_ops, &shm->a2m_pool.header.cons, MODEM_CTL_POOL_CACHE_LINE);
    return MODEM_CTL_CHAN_OK;
}

/**
 * @brief Producer 从单向池按请求长度分配一块（或连续两块）共享缓冲。
 * @param pool    单向池指针（a2m_pool 或 m2a_pool）。
 * @param len     请求数据长度（0..2048B）。
 * @param desc    输出块描述符（供提交、发送和回收使用）。
 * @param buf_out 输出可写 payload 地址。
 * @param mem_ops 平台 D-Cache 与屏障操作集。
 * @return MODEM_CTL_CHAN_OK 成功，超长或池忙返回负值错误码。
 */
int mdmctrl_pool_alloc(oneway_pool_t *pool, uint16_t len, mdmctrl_pool_desc_t *desc,
                       void **buf_out, const modem_ctl_chan_mem_ops_t *mem_ops)
{
    uint16_t small_used;
    uint16_t k1_used;
    uint8_t  pool_id = MODEM_CTL_POOL_ID_SMALL;
    uint8_t  cnt = 1u;
    int      idx = -1;

    if (pool == NULL || desc == NULL || buf_out == NULL)
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }
    if (len > MODEM_CTL_POOL_MAX_LEN)
    {
        return MODEM_CTL_CHAN_ERR_TOO_LARGE;
    }
    if (prvReadU32(&pool->header.prod.magic) != MODEM_CTL_POOL_MAGIC ||
        prvReadU8(&pool->header.prod.ready) == 0u)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }

    prvDcacheInvalidate(mem_ops, &pool->header.cons, MODEM_CTL_POOL_CACHE_LINE);
    small_used = prvReadU16(&pool->header.prod.small_bitmap) ^
                 prvReadU16(&pool->header.cons.small_free_bitmap);
    k1_used    = prvReadU16(&pool->header.prod.k1_bitmap) ^
                 prvReadU16(&pool->header.cons.k1_free_bitmap);

    if (len <= MODEM_CTL_POOL_SMALL_SIZE)
    {
        idx = prvFindFreeBits(small_used, MODEM_CTL_POOL_SMALL_CNT, 1u);
    }
    else if (len <= MODEM_CTL_POOL_SMALL_SIZE * 2u)
    {
        idx = prvFindFreeBits(small_used, MODEM_CTL_POOL_SMALL_CNT, 2u);
        if (idx >= 0)
        {
            cnt = 2u;
        }
        else
        {
            pool_id = MODEM_CTL_POOL_ID_K1;
            idx = prvFindFreeBits(k1_used, MODEM_CTL_POOL_K1_CNT, 1u);
        }
    }
    else if (len <= MODEM_CTL_POOL_K1_SIZE)
    {
        pool_id = MODEM_CTL_POOL_ID_K1;
        idx = prvFindFreeBits(k1_used, MODEM_CTL_POOL_K1_CNT, 1u);
    }
    else
    {
        pool_id = MODEM_CTL_POOL_ID_K1;
        cnt = 2u;
        idx = prvFindFreeBits(k1_used, MODEM_CTL_POOL_K1_CNT, 2u);
    }

    if (idx < 0)
    {
        prvWriteU32(&pool->header.prod.busy_cnt, prvReadU32(&pool->header.prod.busy_cnt) + 1u);
        return MODEM_CTL_CHAN_ERR_BUSY;
    }

    if (pool_id == MODEM_CTL_POOL_ID_SMALL)
    {
        prvWriteU16(&pool->header.prod.small_bitmap,
                    prvReadU16(&pool->header.prod.small_bitmap) ^ prvMaskOf((uint8_t)idx, cnt));
        *buf_out = pool->small_pool[idx];
    }
    else
    {
        prvWriteU16(&pool->header.prod.k1_bitmap,
                    prvReadU16(&pool->header.prod.k1_bitmap) ^ prvMaskOf((uint8_t)idx, cnt));
        *buf_out = pool->k1_pool[idx];
    }
    prvWriteU32(&pool->header.prod.alloc_cnt, prvReadU32(&pool->header.prod.alloc_cnt) + 1u);

    desc->dir      = prvReadU8(&pool->header.prod.dir);
    desc->pool_id  = pool_id;
    desc->blk_idx  = (uint8_t)idx;
    desc->blk_cnt  = cnt;
    desc->data_len = len;
    desc->rsv      = 0u;
    return MODEM_CTL_CHAN_OK;
}

/**
 * @brief Producer 提交已写入的 payload，刷新 payload 与 prod 头到对端可见内存。
 * @param pool    单向池指针。
 * @param desc    由 alloc 返回的块描述符。
 * @param mem_ops 平台 D-Cache 与屏障操作集。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdmctrl_pool_commit(oneway_pool_t *pool, const mdmctrl_pool_desc_t *desc,
                        const modem_ctl_chan_mem_ops_t *mem_ops)
{
    void     *ptr = NULL;
    uint16_t  mask;
    int       rc = prvDescValidAndPtr(pool, desc, &ptr);
    if (rc != MODEM_CTL_CHAN_OK)
    {
        return rc;
    }

    prvDcacheInvalidate(mem_ops, &pool->header.cons, MODEM_CTL_POOL_CACHE_LINE);
    mask = prvMaskOf(desc->blk_idx, desc->blk_cnt);
    if (prvIsSlotOccupied(pool, desc->pool_id, mask) == 0)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }

    if (desc->data_len > 0u)
    {
        prvDcacheClean(mem_ops, ptr, POOL_ALIGN64_UP(desc->data_len));
    }
    prvDcacheClean(mem_ops, &pool->header.prod, MODEM_CTL_POOL_CACHE_LINE);
    return MODEM_CTL_CHAN_OK;
}

/**
 * @brief Producer 取消尚未发送的已分配块，归还本地位图。
 * @param pool    单向池指针。
 * @param desc    由 alloc 返回的块描述符。
 * @param mem_ops 平台 D-Cache 与屏障操作集。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdmctrl_pool_cancel(oneway_pool_t *pool, const mdmctrl_pool_desc_t *desc,
                        const modem_ctl_chan_mem_ops_t *mem_ops)
{
    void     *ptr = NULL;
    uint16_t  mask;
    uint16_t *prod_bm;
    int       rc = prvDescValidAndPtr(pool, desc, &ptr);
    if (rc != MODEM_CTL_CHAN_OK)
    {
        return rc;
    }

    prvDcacheInvalidate(mem_ops, &pool->header.cons, MODEM_CTL_POOL_CACHE_LINE);
    mask = prvMaskOf(desc->blk_idx, desc->blk_cnt);
    if (prvIsSlotOccupied(pool, desc->pool_id, mask) == 0)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }

    prod_bm = (desc->pool_id == MODEM_CTL_POOL_ID_SMALL)
                  ? &pool->header.prod.small_bitmap
                  : &pool->header.prod.k1_bitmap;
    prvWriteU16(prod_bm, prvReadU16(prod_bm) ^ mask);
    prvDcacheClean(mem_ops, &pool->header.prod, MODEM_CTL_POOL_CACHE_LINE);
    return MODEM_CTL_CHAN_OK;
}

/**
 * @brief Consumer 校验描述符并使对应 payload Cache 失效后读取数据。
 * @param pool    单向池指针。
 * @param desc    从对端收到的块描述符。
 * @param buf_out 输出只读 payload 地址。
 * @param mem_ops 平台 D-Cache 与屏障操作集。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdmctrl_pool_consume(oneway_pool_t *pool, const mdmctrl_pool_desc_t *desc,
                         const void **buf_out, const modem_ctl_chan_mem_ops_t *mem_ops)
{
    void     *ptr = NULL;
    uint16_t  mask;
    int       rc;

    if (pool == NULL || desc == NULL || buf_out == NULL)
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }

    prvDcacheInvalidate(mem_ops, &pool->header.prod, MODEM_CTL_POOL_CACHE_LINE);
    rc = prvDescValidAndPtr(pool, desc, &ptr);
    if (rc != MODEM_CTL_CHAN_OK)
    {
        return rc;
    }

    mask = prvMaskOf(desc->blk_idx, desc->blk_cnt);
    if (prvIsSlotOccupied(pool, desc->pool_id, mask) == 0)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }

    if (desc->data_len > 0u)
    {
        prvDcacheInvalidate(mem_ops, ptr, POOL_ALIGN64_UP(desc->data_len));
    }
    *buf_out = ptr;
    return MODEM_CTL_CHAN_OK;
}

/**
 * @brief Consumer 消费完成后翻转释放位图并写回 cons 控制区。
 * @param pool    单向池指针。
 * @param desc    从对端收到的块描述符。
 * @param mem_ops 平台 D-Cache 与屏障操作集。
 * @return MODEM_CTL_CHAN_OK 成功，重复释放或状态不匹配返回负值错误码。
 */
int mdmctrl_pool_free(oneway_pool_t *pool, const mdmctrl_pool_desc_t *desc,
                      const modem_ctl_chan_mem_ops_t *mem_ops)
{
    void     *ptr = NULL;
    uint16_t  mask;
    uint16_t *cons_bm;
    int       rc;

    if (pool == NULL || desc == NULL)
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }

    prvDcacheInvalidate(mem_ops, &pool->header.prod, MODEM_CTL_POOL_CACHE_LINE);
    rc = prvDescValidAndPtr(pool, desc, &ptr);
    if (rc != MODEM_CTL_CHAN_OK)
    {
        return rc;
    }

    mask = prvMaskOf(desc->blk_idx, desc->blk_cnt);
    if (prvIsSlotOccupied(pool, desc->pool_id, mask) == 0)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }

    cons_bm = (desc->pool_id == MODEM_CTL_POOL_ID_SMALL)
                  ? &pool->header.cons.small_free_bitmap
                  : &pool->header.cons.k1_free_bitmap;
    prvWriteU16(cons_bm, prvReadU16(cons_bm) ^ mask);
    prvWriteU32(&pool->header.cons.free_cnt, prvReadU32(&pool->header.cons.free_cnt) + 1u);
    prvDcacheClean(mem_ops, &pool->header.cons, MODEM_CTL_POOL_CACHE_LINE);
    return MODEM_CTL_CHAN_OK;
}
