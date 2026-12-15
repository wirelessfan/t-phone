/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : mdm_chan_pool_internal.h
Description : 16KB bidirectional shared memory pool with 64B cache-line isolation.
History:
***************************************************************************/

/*
 * mdm_chan_pool_internal.h — 16KB 双向共享内存池（AP Cacheable / CP Non-Cacheable）
 *
 * 内存布局（总长 16384B = 2 × 8192B，64B Cache Line 严格对齐，无伪共享）：
 *   mdmctrl_pool_t (16384B):
 *     0x0000..0x1FFF  a2m_pool (8192B, AP 生产 / CP 消费)
 *     0x2000..0x3FFF  m2a_pool (8192B, CP 生产 / AP 消费)
 *
 *   oneway_pool_t (8192B):
 *     0x0000..0x007F  header (128B):
 *       0x0000..0x003F  prod (64B, 仅 Producer 写)
 *       0x0040..0x007F  cons (64B, 仅 Consumer 写)
 *     0x0080..0x07FF  small_pool[10][192] (1920B, 连续 2 块 = 384B)
 *     0x0800..0x1FFF  k1_pool[6][1024]    (6144B, 连续 2 块 = 2048B)
 *
 * 跨核同步与极简前提契约：
 *   1. 跨核同步：无锁单写者翻转位图（Toggle Bitmap），不使用跨核 LDREX/STREX；
 *      slot i 占用判定：((prod_bitmap ^ cons_free_bitmap) & (1u << i)) != 0u；
 *      基于 AUX vserial FIFO 严格保序不重传、AP/PS/PHY 同步冷复位及“归还即弃用旧 desc”的单向所有权契约，无需复杂代次。
 *   2. 同核并发：mdmctrl_pool_* 原语假定同核调用方已通过本地锁或单通道任务串行化（如 mdm_chan 的 lock/unlock 互斥锁）。
 */
#ifndef MDM_CHAN_POOL_INTERNAL_H
#define MDM_CHAN_POOL_INTERNAL_H

#include "mdm_chan.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MODEM_CTL_POOL_MAGIC        0x4D43504Cu /* "MCPL" */
#define MODEM_CTL_POOL_VER          1u
#define MODEM_CTL_POOL_CACHE_LINE   64u

#define MODEM_CTL_POOL_SMALL_CNT    10u
#define MODEM_CTL_POOL_SMALL_SIZE   192u
#define MODEM_CTL_POOL_K1_CNT       6u
#define MODEM_CTL_POOL_K1_SIZE      1024u
#define MODEM_CTL_POOL_ONEWAY_SIZE  8192u
#define MODEM_CTL_POOL_TOTAL_SIZE   16384u

/* ---- 通道方向 ---- */
typedef enum
{
    MODEM_CTL_POOL_DIR_A2M = 0,
    MODEM_CTL_POOL_DIR_M2A = 1
} modem_ctl_pool_dir_e;

/* ---- 子池类型 ---- */
typedef enum
{
    MODEM_CTL_POOL_ID_SMALL = 0,
    MODEM_CTL_POOL_ID_K1    = 1
} modem_ctl_pool_id_e;

/* ---- Producer 只写控制区（独占第 0 条 64B Cache Line） ---- */
typedef struct
{
    uint32_t magic;
    uint16_t version;
    uint8_t  dir;
    uint8_t  ready;
    uint16_t small_bitmap;
    uint16_t k1_bitmap;
    uint32_t alloc_cnt;
    uint32_t busy_cnt;
    uint8_t  rsv[44];
} pool_prod_t;

/* ---- Consumer 只写控制区（独占第 1 条 64B Cache Line） ---- */
typedef struct
{
    uint16_t small_free_bitmap;
    uint16_t k1_free_bitmap;
    uint32_t free_cnt;
    uint8_t  peer_ready;
    uint8_t  rsv[55];
} pool_cons_t;

/* ---- 单向池管理头（128B） ---- */
typedef struct
{
    pool_prod_t prod;
    pool_cons_t cons;
} pool_man_t;

/* ---- 单向 8KB 数据池 ---- */
typedef struct
{
    pool_man_t header;
    uint8_t    small_pool[MODEM_CTL_POOL_SMALL_CNT][MODEM_CTL_POOL_SMALL_SIZE];
    uint8_t    k1_pool[MODEM_CTL_POOL_K1_CNT][MODEM_CTL_POOL_K1_SIZE];
} oneway_pool_t;

/* ---- 双向 16KB 控制面共享内存池 ---- */
typedef struct
{
    oneway_pool_t a2m_pool;
    oneway_pool_t m2a_pool;
} mdmctrl_pool_t;

/* ---- 平台 Cache 与屏障钩子（CP Non-Cacheable 侧可传 NULL） ---- */
typedef struct
{
    void (*dcache_clean)(const void *addr, size_t len, void *ctx);
    void (*dcache_invalidate)(const void *addr, size_t len, void *ctx);
    void (*memory_barrier)(void *ctx);
    void  *ctx;
} modem_ctl_chan_mem_ops_t;

_Static_assert(sizeof(pool_prod_t) == 64u, "pool_prod_t must be 64 bytes");
_Static_assert(sizeof(pool_cons_t) == 64u, "pool_cons_t must be 64 bytes");
_Static_assert(sizeof(pool_man_t) == 128u, "pool_man_t must be 128 bytes");
_Static_assert((MODEM_CTL_POOL_SMALL_SIZE % MODEM_CTL_POOL_CACHE_LINE) == 0u,
               "small_pool slot size must be 64B aligned");
_Static_assert((MODEM_CTL_POOL_K1_SIZE % MODEM_CTL_POOL_CACHE_LINE) == 0u,
               "k1_pool slot size must be 64B aligned");
_Static_assert(sizeof(oneway_pool_t) == MODEM_CTL_POOL_ONEWAY_SIZE,
               "oneway_pool_t must be 8192 bytes");
_Static_assert(sizeof(mdmctrl_pool_t) == MODEM_CTL_POOL_TOTAL_SIZE,
               "mdmctrl_pool_t must be 16384 bytes");
_Static_assert(sizeof(mdmctrl_pool_desc_t) == 8u, "mdmctrl_pool_desc_t must be 8 bytes");
_Static_assert((offsetof(pool_man_t, cons) % MODEM_CTL_POOL_CACHE_LINE) == 0u,
               "cons header must be 64B aligned");
_Static_assert((offsetof(oneway_pool_t, small_pool) % MODEM_CTL_POOL_CACHE_LINE) == 0u,
               "small_pool must be 64B aligned");
_Static_assert((offsetof(oneway_pool_t, k1_pool) % MODEM_CTL_POOL_CACHE_LINE) == 0u,
               "k1_pool must be 64B aligned");

int mdmctrl_pool_init(mdmctrl_pool_t *shm, const modem_ctl_chan_mem_ops_t *mem_ops);
int mdmctrl_pool_attach(mdmctrl_pool_t *shm, const modem_ctl_chan_mem_ops_t *mem_ops);
int mdmctrl_pool_alloc(oneway_pool_t *pool, uint16_t len, mdmctrl_pool_desc_t *desc,
                       void **buf_out, const modem_ctl_chan_mem_ops_t *mem_ops);
int mdmctrl_pool_commit(oneway_pool_t *pool, const mdmctrl_pool_desc_t *desc,
                        const modem_ctl_chan_mem_ops_t *mem_ops);
int mdmctrl_pool_cancel(oneway_pool_t *pool, const mdmctrl_pool_desc_t *desc,
                        const modem_ctl_chan_mem_ops_t *mem_ops);
int mdmctrl_pool_consume(oneway_pool_t *pool, const mdmctrl_pool_desc_t *desc,
                         const void **buf_out, const modem_ctl_chan_mem_ops_t *mem_ops);
int mdmctrl_pool_free(oneway_pool_t *pool, const mdmctrl_pool_desc_t *desc,
                      const modem_ctl_chan_mem_ops_t *mem_ops);

#ifdef __cplusplus
}
#endif

#endif /* MDM_CHAN_POOL_INTERNAL_H */
