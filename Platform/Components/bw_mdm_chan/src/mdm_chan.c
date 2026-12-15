/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : mdm_chan.c
Description : Symmetric AP/CP control-plane channel, chan_id mux, handshake, and AUX framing.
History:
***************************************************************************/

#include "mdm_chan_internal.h"
#include <string.h>

#define MDM_CHAN_FRAME_DATA_DESC      3u

/* 文件末尾集中选择 AP/CP 解析器，公共收发路径不穿插角色宏。 */
static int prvParseAux(mdm_chan_t *ch, const uint8_t *bytes, size_t len);

static const uint8_t k_chan_magic[4] = { 0x4Du, 0x43u, 0x48u, 0x4Eu }; /* "MCHN" LE */


static void prvLock(const mdm_chan_t *ch)
{
    if (ch->ops.lock != NULL)
    {
        ch->ops.lock(ch->ops.ctx);
    }
}

static void prvUnlock(const mdm_chan_t *ch)
{
    if (ch->ops.unlock != NULL)
    {
        ch->ops.unlock(ch->ops.ctx);
    }
}

/* AUX 线格式固定小端，逐字节编解码以避免未对齐访问。 */
static void prvPutU16Le(uint8_t *dst, uint16_t val)
{
    dst[0] = (uint8_t)(val & 0xFFu);
    dst[1] = (uint8_t)((val >> 8) & 0xFFu);
}

static void prvPutU32Le(uint8_t *dst, uint32_t val)
{
    dst[0] = (uint8_t)(val & 0xFFu);
    dst[1] = (uint8_t)((val >> 8) & 0xFFu);
    dst[2] = (uint8_t)((val >> 16) & 0xFFu);
    dst[3] = (uint8_t)((val >> 24) & 0xFFu);
}

static uint16_t prvGetU16Le(const uint8_t *src)
{
    return (uint16_t)((uint16_t)src[0] | ((uint16_t)src[1] << 8));
}

/* AUX 只传 DATA_DESC；共享区地址与就绪状态通过 TOPRAM 静态协商。 */
static void prvBuildHdr(uint8_t frame[MDM_CHAN_AUX_FRAME_SIZE], uint8_t chan_id)
{
    prvPutU32Le(frame + 0u, MDM_CHAN_MAGIC);
    frame[4] = MDM_CHAN_VER;
    frame[5] = MDM_CHAN_FRAME_DATA_DESC;
    frame[6] = chan_id;
    frame[7] = 0u;
}


/* 校验并消费对端描述符；上层回调返回后归还共享池槽位。 */
static int prvHandleDataDesc(mdm_chan_t *ch, const uint8_t frame[MDM_CHAN_AUX_FRAME_SIZE])
{
    mdmctrl_pool_desc_t desc;
    const void         *payload = NULL;
    uint8_t             chan_id = frame[6];
    mdm_chan_rx_cb_t    cb;
    void               *user;
    int                 rc;

    if (ch->state != MDM_CHAN_STATE_READY || ch->rx_pool == NULL)
    {
        ch->diag.rx_err++;
        return MODEM_CTL_CHAN_ERR_STATE;
    }
    if (chan_id >= MDM_CHAN_ID_MAX)
    {
        ch->diag.rx_err++;
        return MODEM_CTL_CHAN_ERR_BAD_DESC;
    }

    desc.dir      = frame[8];
    desc.pool_id  = frame[9];
    desc.blk_idx  = frame[10];
    desc.blk_cnt  = frame[11];
    desc.data_len = prvGetU16Le(frame + 12u);
    desc.rsv      = prvGetU16Le(frame + 14u);

    rc = mdmctrl_pool_consume(ch->rx_pool, &desc, &payload, &ch->ops.mem_ops);
    if (rc != MODEM_CTL_CHAN_OK)
    {
        ch->diag.rx_err++;
        return rc;
    }

    cb   = ch->rx_cbs[chan_id];
    user = ch->rx_users[chan_id];
    if (cb != NULL)
    {
        /* 回调在无锁状态下执行，允许上层在回调内直接重入 mdm_chan_send_ch() */
        prvUnlock(ch);
        cb(payload, desc.data_len, MDM_CHAN_FLAG_NORMAL, user);
        prvLock(ch);
    }

    rc = mdmctrl_pool_free(ch->rx_pool, &desc, &ch->ops.mem_ops);
    if (rc != MODEM_CTL_CHAN_OK)
    {
        ch->diag.rx_err++;
        return rc;
    }

    ch->diag.rx_ok++;
    return MODEM_CTL_CHAN_OK;
}

static int prvDispatchFrame(mdm_chan_t *ch, const uint8_t frame[MDM_CHAN_AUX_FRAME_SIZE])
{
    if (frame[4] != MDM_CHAN_VER || frame[7] != 0u)
    {
        ch->diag.rx_err++;
        return MODEM_CTL_CHAN_ERR_BAD_DESC;
    }
    /* 旧初始化报文及未知类型都拒绝，不能绕过静态版本和就绪检查。 */
    if (frame[5] != MDM_CHAN_FRAME_DATA_DESC)
    {
        ch->diag.rx_err++;
        return MODEM_CTL_CHAN_ERR_BAD_DESC;
    }
    return prvHandleDataDesc(ch, frame);
}

/* 两端共有的实例初始化；共享池的建立/挂载由下方角色区负责。 */
static int prvInitCommon(mdm_chan_t *ch, mdm_chan_role_e role, mdmctrl_pool_t *shm,
                          uint32_t shm_phys_addr, const mdm_chan_ops_t *ops)
{
    if (ch == NULL || ops == NULL || ops->tx_aux == NULL)
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }
    memset(ch, 0, sizeof(*ch));
    ch->role = role;
    ch->state = MDM_CHAN_STATE_INIT;
    ch->shm = shm;
    ch->shm_phys_addr = shm_phys_addr;
    ch->ops = *ops;
    return MODEM_CTL_CHAN_OK;
}


/**
 * @brief 查询通道是否已完成握手并就绪。
 * @param ch 通道实例指针。
 * @return 1 表示已就绪，0 表示未就绪。
 */
int mdm_chan_is_ready(const mdm_chan_t *ch)
{
    return (ch != NULL && ch->state == MDM_CHAN_STATE_READY) ? 1 : 0;
}

/* TOPRAM 无缓存，屏障仍用于保证跨核读写的发布顺序。 */
static void prvShmBarrier(const modem_ctl_chan_mem_ops_t *mem)
{
    if (mem != NULL && mem->memory_barrier != NULL)
    {
        mem->memory_barrier(mem->ctx);
    }
    else
    {
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
    }
}


/* 先观察双端 magic，插入屏障后再一次性拷贝到本地快照，避免多次读取 volatile 描述块。 */
static int prvShmReadSnapshot(mdm_chan_shm_desc_t *snap,
                              const volatile mdm_chan_shm_desc_t *desc,
                              const modem_ctl_chan_mem_ops_t *mem)
{
    if (desc->magic != MDM_CHAN_SHM_DESC_MAGIC ||
        desc->cp_magic != MDM_CHAN_CP_MAGIC)
    {
        return 0;
    }
    prvShmBarrier(mem);
    snap->magic      = desc->magic;
    snap->version    = desc->version;
    snap->flags      = desc->flags;
    snap->pool_addr  = desc->pool_addr;
    snap->pool_size  = desc->pool_size;
    snap->voice_addr = desc->voice_addr;
    snap->voice_size = desc->voice_size;
    snap->cp_magic   = desc->cp_magic;
    snap->cp_version = desc->cp_version;
    snap->cp_flags   = desc->cp_flags;
    snap->cp_ready   = desc->cp_ready;
    snap->cp_epoch   = desc->cp_epoch;
    snap->ap_epoch   = desc->ap_epoch;
    snap->rsv[0]     = desc->rsv[0];
    snap->rsv[1]     = desc->rsv[1];
    snap->rsv[2]     = desc->rsv[2];
    return 1;
}

/* ABI 精确匹配、必需能力齐全且保留字段为零才允许启用。 */
static int prvShmCompatible(const mdm_chan_shm_desc_t *snap)
{
    return snap->magic == MDM_CHAN_SHM_DESC_MAGIC &&
           snap->cp_magic == MDM_CHAN_CP_MAGIC &&
           snap->version == MDM_CHAN_SHM_DESC_VER &&
           snap->cp_version == MDM_CHAN_SHM_DESC_VER &&
           snap->cp_epoch == 0u && snap->ap_epoch == 0u &&
           (snap->flags & snap->cp_flags & MDM_CHAN_DESC_REQUIRED) == MDM_CHAN_DESC_REQUIRED &&
           snap->rsv[0] == 0u && snap->rsv[1] == 0u && snap->rsv[2] == 0u;
}


/**
 * @brief 按子通道编号注册常规路径接收回调（如 CMI=0, IMS=1）。
 * @param ch      通道实例指针。
 * @param chan_id 子通道编号（< MDM_CHAN_ID_MAX）。
 * @param cb      接收回调函数。
 * @param user    透传给回调的用户上下文。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdm_chan_register_ch(mdm_chan_t *ch, uint8_t chan_id, mdm_chan_rx_cb_t cb, void *user)
{
    if (ch == NULL || chan_id >= MDM_CHAN_ID_MAX)
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }
    prvLock(ch);
    ch->rx_cbs[chan_id]   = cb;
    ch->rx_users[chan_id] = user;
    prvUnlock(ch);
    return MODEM_CTL_CHAN_OK;
}

/**
 * @brief 注册默认 CMI 子通道（chan_id=0）常规路径接收回调。
 * @param ch   通道实例指针。
 * @param cb   接收回调函数。
 * @param user 透传给回调的用户上下文。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdm_chan_register_rx(mdm_chan_t *ch, mdm_chan_rx_cb_t cb, void *user)
{
    return mdm_chan_register_ch(ch, MDM_CHAN_ID_CMI, cb, user);
}

#if MDM_CHAN_ENABLE_FAST
/**
 * @brief 注册高优 fast 路径接收回调（未注册时自动回落到 CMI 接收回调）。
 * @param ch   通道实例指针。
 * @param cb   高优接收回调函数。
 * @param user 透传给回调的用户上下文。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdm_chan_register_fast_rx(mdm_chan_t *ch, mdm_chan_rx_cb_t cb, void *user)
{
    if (ch == NULL)
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }
    prvLock(ch);
    ch->fast_rx_cb   = cb;
    ch->fast_rx_user = user;
    prvUnlock(ch);
    return MODEM_CTL_CHAN_OK;
}
#endif

/**
 * @brief 零拷贝发送第 1 步：从本端发送池分配缓冲区。
 * @param ch      通道实例指针。
 * @param len     请求载荷长度（0..2048B）。
 * @param desc    输出块描述符。
 * @param buf_out 输出可写缓冲区地址。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdm_chan_alloc(mdm_chan_t *ch, uint16_t len, mdmctrl_pool_desc_t *desc, void **buf_out)
{
    int rc;

    if (ch == NULL || desc == NULL || buf_out == NULL)
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }

    prvLock(ch);
    if (ch->state != MDM_CHAN_STATE_READY || ch->tx_pool == NULL)
    {
        prvUnlock(ch);
        return MODEM_CTL_CHAN_ERR_STATE;
    }
    rc = mdmctrl_pool_alloc(ch->tx_pool, len, desc, buf_out, &ch->ops.mem_ops);
    prvUnlock(ch);
    return rc;
}

/**
 * @brief 零拷贝发送第 2 步：按子通道号刷写 payload 并经 AUX 发送 8B 描述符；失败自动回滚槽位。
 * @param ch      通道实例指针。
 * @param chan_id 子通道编号（< MDM_CHAN_ID_MAX）。
 * @param desc    由 mdm_chan_alloc 返回的块描述符。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdm_chan_send_desc_ch(mdm_chan_t *ch, uint8_t chan_id, const mdmctrl_pool_desc_t *desc)
{
    uint8_t frame[MDM_CHAN_AUX_FRAME_SIZE];
    int     rc;

    if (ch == NULL || desc == NULL || chan_id >= MDM_CHAN_ID_MAX)
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }

    prvLock(ch);
    if (ch->state != MDM_CHAN_STATE_READY || ch->tx_pool == NULL)
    {
        prvUnlock(ch);
        return MODEM_CTL_CHAN_ERR_STATE;
    }

    rc = mdmctrl_pool_commit(ch->tx_pool, desc, &ch->ops.mem_ops);
    if (rc != MODEM_CTL_CHAN_OK)
    {
        ch->diag.tx_err++;
        prvUnlock(ch);
        return rc;
    }

    prvBuildHdr(frame, chan_id);
    frame[8]  = desc->dir;
    frame[9]  = desc->pool_id;
    frame[10] = desc->blk_idx;
    frame[11] = desc->blk_cnt;
    prvPutU16Le(frame + 12u, desc->data_len);
    prvPutU16Le(frame + 14u, desc->rsv);

    rc = ch->ops.tx_aux(frame, sizeof(frame), ch->ops.ctx);
    if (rc < 0)
    {
        (void)mdmctrl_pool_cancel(ch->tx_pool, desc, &ch->ops.mem_ops);
        ch->diag.tx_err++;
    }
    else
    {
        ch->diag.tx_ok++;
        rc = MODEM_CTL_CHAN_OK;
    }
    prvUnlock(ch);
    return rc;
}

/**
 * @brief 默认 CMI 子通道（chan_id=0）零拷贝提交发送。
 * @param ch   通道实例指针。
 * @param desc 由 mdm_chan_alloc 返回的块描述符。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdm_chan_send_desc(mdm_chan_t *ch, const mdmctrl_pool_desc_t *desc)
{
    return mdm_chan_send_desc_ch(ch, MDM_CHAN_ID_CMI, desc);
}

/**
 * @brief 取消尚未发送的零拷贝缓冲区，归还发送池槽位。
 * @param ch   通道实例指针。
 * @param desc 由 mdm_chan_alloc 返回的块描述符。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdm_chan_cancel(mdm_chan_t *ch, const mdmctrl_pool_desc_t *desc)
{
    int rc;

    if (ch == NULL || desc == NULL)
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }

    prvLock(ch);
    if (ch->tx_pool == NULL)
    {
        prvUnlock(ch);
        return MODEM_CTL_CHAN_ERR_STATE;
    }
    rc = mdmctrl_pool_cancel(ch->tx_pool, desc, &ch->ops.mem_ops);
    prvUnlock(ch);
    return rc;
}

/**
 * @brief 按子通道号一步拷贝发送完整消息；CMI 带 FAST 标志且 <=28B 优先走 fast，失败或超长平滑回落 AUX。
 * @param ch      通道实例指针。
 * @param chan_id 子通道编号（< MDM_CHAN_ID_MAX）。
 * @param data    待发送字节数据（len 为 0 时可为 NULL）。
 * @param len     数据长度（0..2048B）。
 * @param flags   发送标志（MDM_CHAN_FLAG_NORMAL 或 MDM_CHAN_FLAG_FAST）。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdm_chan_send_ch(mdm_chan_t *ch, uint8_t chan_id, const void *data, uint16_t len, uint32_t flags)
{
    mdmctrl_pool_desc_t desc;
    void               *buf = NULL;
    int                 rc;

    if (ch == NULL || chan_id >= MDM_CHAN_ID_MAX || (len > 0u && data == NULL))
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }
    if (len > MODEM_CTL_POOL_MAX_LEN)
    {
        return MODEM_CTL_CHAN_ERR_TOO_LARGE;
    }

    prvLock(ch);
    if (ch->state != MDM_CHAN_STATE_READY || ch->tx_pool == NULL)
    {
        prvUnlock(ch);
        return MODEM_CTL_CHAN_ERR_STATE;
    }

    if (chan_id == MDM_CHAN_ID_CMI && (flags & MDM_CHAN_FLAG_FAST) != 0u)
    {
#if MDM_CHAN_ENABLE_FAST
        if (len <= MDM_CHAN_FAST_MAX && ch->ops.tx_fast != NULL)
        {
            rc = ch->ops.tx_fast(data, len, ch->ops.ctx);
            if (rc >= 0)
            {
                ch->diag.fast_tx_ok++;
                ch->diag.tx_ok++;
                prvUnlock(ch);
                return MODEM_CTL_CHAN_OK;
            }
        }
#endif
        ch->diag.fast_fallback++;
    }
    prvUnlock(ch);

    rc = mdm_chan_alloc(ch, len, &desc, &buf);
    if (rc != MODEM_CTL_CHAN_OK)
    {
        prvLock(ch);
        ch->diag.tx_err++;
        prvUnlock(ch);
        return rc;
    }
    if (len > 0u)
    {
        memcpy(buf, data, len);
    }
    return mdm_chan_send_desc_ch(ch, chan_id, &desc);
}

/**
 * @brief 默认 CMI 子通道（chan_id=0）一步拷贝发送完整消息。
 * @param ch    通道实例指针。
 * @param data  待发送字节数据（len 为 0 时可为 NULL）。
 * @param len   数据长度（0..2048B）。
 * @param flags 发送标志（MDM_CHAN_FLAG_NORMAL 或 MDM_CHAN_FLAG_FAST）。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdm_chan_send(mdm_chan_t *ch, const void *data, uint16_t len, uint32_t flags)
{
    return mdm_chan_send_ch(ch, MDM_CHAN_ID_CMI, data, len, flags);
}


/**
 * @brief 向 AUX 流式解帧器喂入接收字节，解出完整 16B "MCHN" 帧或 0x4950 旧帧并分发处理。
 * @param ch    通道实例指针。
 * @param bytes 接收到的 AUX 字节流。
 * @param len   字节长度。
 * @return MODEM_CTL_CHAN_OK 成功，或返回最近一次帧处理错误码。
 */
int mdm_chan_on_aux_bytes(mdm_chan_t *ch, const uint8_t *bytes, size_t len)
{
    int rc;
    if (ch == NULL || (len > 0u && bytes == NULL))
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }
    prvLock(ch);
    rc = prvParseAux(ch, bytes, len);
    prvUnlock(ch);
    return rc;
}

#if MDM_CHAN_ENABLE_FAST
/**
 * @brief 交付高优 fast 通道收到的短消息给上层回调（在无锁状态执行）。
 * @param ch   通道实例指针。
 * @param data 消息字节指针。
 * @param len  消息长度（0..28B）。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int mdm_chan_on_fast_rx(mdm_chan_t *ch, const void *data, uint16_t len)
{
    mdm_chan_rx_cb_t cb;
    void            *user;

    if (ch == NULL || len > MDM_CHAN_FAST_MAX || (len > 0u && data == NULL))
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }

    prvLock(ch);
    if (ch->state != MDM_CHAN_STATE_READY)
    {
        prvUnlock(ch);
        return MODEM_CTL_CHAN_ERR_STATE;
    }
    if (ch->fast_rx_cb != NULL)
    {
        cb   = ch->fast_rx_cb;
        user = ch->fast_rx_user;
    }
    else
    {
        cb   = ch->rx_cbs[MDM_CHAN_ID_CMI];
        user = ch->rx_users[MDM_CHAN_ID_CMI];
    }
    ch->diag.rx_ok++;
    prvUnlock(ch);

    if (cb != NULL)
    {
        cb(data, len, MDM_CHAN_FLAG_FAST, user);
    }
    return MODEM_CTL_CHAN_OK;
}
#endif

/**
 * @brief 读取通道诊断计数器快照。
 * @param ch  通道实例指针。
 * @param out 输出诊断结构体。
 */
void mdm_chan_get_diag(const mdm_chan_t *ch, mdm_chan_diag_t *out)
{
    if (ch == NULL || out == NULL)
    {
        return;
    }
    prvLock(ch);
    *out = ch->diag;
    prvUnlock(ch);
}

/* ========================= AP 专用实现 ========================= */
#ifdef ROLE_AP
#define MDM_RX_SYNC   0u
#define MDM_RX_MCHN   1u
#define MDM_RX_LEGACY 2u
static const uint8_t k_legacy_magic[2] = { 0x50u, 0x49u }; /* 0x4950 LE */

static int prvInitAp(mdm_chan_t *ch, mdm_chan_role_e role, mdmctrl_pool_t *shm,
                     uint32_t shm_phys_addr, const mdm_chan_ops_t *ops)
{
    int rc;
    if (role != MDM_CHAN_ROLE_AP || shm == NULL)
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }
    rc = prvInitCommon(ch, role, shm, shm_phys_addr, ops);
    if (rc != MODEM_CTL_CHAN_OK)
    {
        return rc;
    }
    rc = mdmctrl_pool_init(shm, &ch->ops.mem_ops);
    if (rc != MODEM_CTL_CHAN_OK)
    {
        return rc;
    }
    ch->tx_pool = &shm->a2m_pool;
    ch->rx_pool = &shm->m2a_pool;
    return MODEM_CTL_CHAN_OK;
}

/* TOPRAM 不缓存，但此处读取的 peer_ready 位于 AP 可缓存的消息池中。 */
static void prvInvalidatePeerReady(const mdm_chan_t *ch, const pool_cons_t *cons)
{
    if (ch->ops.mem_ops.dcache_invalidate != NULL)
    {
        ch->ops.mem_ops.dcache_invalidate(cons, MODEM_CTL_POOL_CACHE_LINE, ch->ops.mem_ops.ctx);
    }
    if (ch->ops.mem_ops.memory_barrier != NULL)
    {
        ch->ops.mem_ops.memory_barrier(ch->ops.mem_ops.ctx);
    }
}

/* AP 在释放 CP 前清除全部 64B，包括旧固件留下的支持标记和 ready。 */
void mdm_chan_shm_prepare(volatile mdm_chan_shm_desc_t *desc,
                          const modem_ctl_chan_mem_ops_t *mem)
{
    volatile uint32_t *words = (volatile uint32_t *)desc;
    for (size_t i = 0u; i < sizeof(*desc) / sizeof(uint32_t); i++)
    {
        words[i] = 0u;
    }
    prvShmBarrier(mem);
}

/* AP 初始化完消息池和语音环后发布地址；运行期仅写 AP 所有字段。 */
void mdm_chan_shm_publish(volatile mdm_chan_shm_desc_t *desc, uint32_t pool_addr,
                          uint32_t voice_addr, uint32_t voice_size,
                          const modem_ctl_chan_mem_ops_t *mem)
{
    /* CP 可能已启动并发布能力，AP 不能再次清除整个描述块。 */
    desc->magic = 0u;
    prvShmBarrier(mem);
    desc->version = MDM_CHAN_SHM_DESC_VER;
    desc->pool_addr = pool_addr;
    desc->pool_size = sizeof(mdmctrl_pool_t);
    desc->voice_addr = voice_addr;
    desc->voice_size = voice_size;
    desc->flags = MDM_CHAN_DESC_REQUIRED |
        ((voice_addr != 0u) ? MDM_CHAN_DESC_FLAG_VOICE_RING : 0u);
    prvShmBarrier(mem);
    desc->magic = MDM_CHAN_SHM_DESC_MAGIC;
    prvShmBarrier(mem);
}

/* AP 仅在 CP 挂载成功后进入 READY；消息池仍需执行原有缓存维护。 */
int mdm_chan_shm_ap_poll(mdm_chan_t *ch, volatile mdm_chan_shm_desc_t *desc)
{
    mdm_chan_shm_desc_t snap;
    int ready = 0;
    if (ch == NULL || desc == NULL || ch->role != MDM_CHAN_ROLE_AP || ch->shm == NULL)
    {
        return 0;
    }
    prvLock(ch);
    prvShmBarrier(&ch->ops.mem_ops);
    if (prvShmReadSnapshot(&snap, desc, &ch->ops.mem_ops) && prvShmCompatible(&snap) &&
        snap.pool_addr == ch->shm_phys_addr && snap.pool_size == sizeof(mdmctrl_pool_t))
    {
        if (snap.cp_ready == 1u)
        {
            prvInvalidatePeerReady(ch, &ch->shm->a2m_pool.header.cons);
            ready = ch->shm->a2m_pool.header.cons.peer_ready != 0u;
        }
    }
    if (ready && ch->state != MDM_CHAN_STATE_READY)
    {
        ch->diag.handshake_ok++;
    }
    ch->state = ready ? MDM_CHAN_STATE_READY : MDM_CHAN_STATE_INIT;
    prvUnlock(ch);
    return ready;
}

/* AP 接收 CP Assert，保留双 magic、校验和与错帧重同步。CP 不编译此分支。 */
static uint16_t prvCalcLegacyCsum16(const uint8_t *frame, uint16_t total_len)
{
    uint32_t sum = 0u;

    for (uint16_t i = 0u; i < 10u; i++)
    {
        sum += frame[i];
    }
    for (uint16_t i = MDM_CHAN_LEGACY_HDR_SIZE; i < total_len; i++)
    {
        sum += frame[i];
    }
    return (uint16_t)(sum & 0xFFFFu);
}

static void prvFeedApAuxByte(mdm_chan_t *ch, uint8_t b, int *last_rc, uint8_t allow_replay);

/* 错帧丢弃首字节后重找帧头；禁止递归重放，避免噪声造成无界递归。 */
static void prvReplayBytes(mdm_chan_t *ch, const uint8_t *bytes, uint16_t len, int *last_rc)
{
    for (uint16_t i = 0u; i < len; i++)
    {
        prvFeedApAuxByte(ch, bytes[i], last_rc, 0u);
    }
}

/* 假 Assert 帧头不能让解帧器一直等待超长载荷。 */
static void prvHandleLegacyOversize(mdm_chan_t *ch, int *last_rc, uint8_t allow_replay)
{
    uint8_t replay[MDM_CHAN_LEGACY_HDR_SIZE - 1u];

    memcpy(replay, ch->legacy_buf + 1u, sizeof(replay));
    ch->rx_mode         = MDM_RX_SYNC;
    ch->legacy_pos      = 0u;
    ch->legacy_expected = 0u;
    ch->diag.aux_resync++;
    if (allow_replay != 0u)
    {
        prvReplayBytes(ch, replay, (uint16_t)sizeof(replay), last_rc);
    }
}

/* 完整旧 Assert 帧校验后转交 CP monitor，保持旧故障上报通路。 */
static void prvHandleLegacyComplete(mdm_chan_t *ch, int *last_rc, uint8_t allow_replay)
{
    uint8_t  frame[MDM_CHAN_LEGACY_MAX_FRAME];
    uint16_t flen = ch->legacy_expected;
    uint16_t flags;
    uint16_t csum;

    memcpy(frame, ch->legacy_buf, flen);
    ch->rx_mode         = MDM_RX_SYNC;
    ch->legacy_pos      = 0u;
    ch->legacy_expected = 0u;

    flags = prvGetU16Le(frame + 4u);
    csum  = prvGetU16Le(frame + 10u);
    if ((flags & MDM_CHAN_LEGACY_FLAG_CSUM) != 0u && csum != 0u &&
        prvCalcLegacyCsum16(frame, flen) != csum)
    {
        ch->diag.aux_resync++;
        if (allow_replay != 0u && flen > 1u)
        {
            prvReplayBytes(ch, frame + 1u, (uint16_t)(flen - 1u), last_rc);
        }
        return;
    }

    ch->diag.legacy_rx_ok++;
    if (ch->ops.on_legacy_aux_frame != NULL)
    {
        void (*fn)(const uint8_t *, uint16_t, void *) = ch->ops.on_legacy_aux_frame;
        void *ctx = ch->ops.ctx;

        prvUnlock(ch);
        fn(frame, flen, ctx);
        prvLock(ch);
    }
}

/* AUX 可任意分包；按边界识别 MCHN 和旧 Assert，帧体中的 magic 不触发切换。 */
static void prvFeedApAuxByte(mdm_chan_t *ch, uint8_t b, int *last_rc, uint8_t allow_replay)
{
    if (ch->rx_mode == MDM_RX_MCHN)
    {
        if (ch->rx_pos < 4u)
        {
            if (b == k_chan_magic[ch->rx_pos])
            {
                ch->rx_buf[ch->rx_pos++] = b;
                return;
            }
            ch->diag.aux_resync += ch->rx_pos;
            ch->rx_mode = MDM_RX_SYNC;
            ch->rx_pos  = 0u;
            /* k_chan_magic[1..3] 均不为 0x4D/0x50，直接用 SYNC 逻辑重判当前字节 b */
        }
        else
        {
            ch->rx_buf[ch->rx_pos++] = b;
            if (ch->rx_pos == MDM_CHAN_AUX_FRAME_SIZE)
            {
                uint8_t frame[MDM_CHAN_AUX_FRAME_SIZE];
                int     rc;

                memcpy(frame, ch->rx_buf, sizeof(frame));
                ch->rx_mode = MDM_RX_SYNC;
                ch->rx_pos  = 0u;
                rc = prvDispatchFrame(ch, frame);
                if (rc != MODEM_CTL_CHAN_OK)
                {
                    *last_rc = rc;
                }
            }
            return;
        }
    }
    else if (ch->rx_mode == MDM_RX_LEGACY)
    {
        if (ch->legacy_pos == 1u)
        {
            if (b == k_legacy_magic[1])
            {
                ch->legacy_buf[ch->legacy_pos++] = b;
                return;
            }
            ch->diag.aux_resync++;
            ch->rx_mode         = MDM_RX_SYNC;
            ch->legacy_pos      = 0u;
            ch->legacy_expected = 0u;
        }
        else if (ch->legacy_pos == 2u)
        {
            if (b == MDM_CHAN_LEGACY_VER)
            {
                ch->legacy_buf[ch->legacy_pos++] = b;
                return;
            }
            ch->diag.aux_resync += 2u;
            ch->rx_mode         = MDM_RX_SYNC;
            ch->legacy_pos      = 0u;
            ch->legacy_expected = 0u;
        }
        else if (ch->legacy_pos < MDM_CHAN_LEGACY_HDR_SIZE)
        {
            ch->legacy_buf[ch->legacy_pos++] = b;
            if (ch->legacy_pos == MDM_CHAN_LEGACY_HDR_SIZE)
            {
                uint16_t payload_len = prvGetU16Le(ch->legacy_buf + 6u);
                if (payload_len > (MDM_CHAN_LEGACY_MAX_FRAME - MDM_CHAN_LEGACY_HDR_SIZE))
                {
                    prvHandleLegacyOversize(ch, last_rc, allow_replay);
                }
                else
                {
                    ch->legacy_expected = (uint16_t)(MDM_CHAN_LEGACY_HDR_SIZE + payload_len);
                    if (ch->legacy_expected == MDM_CHAN_LEGACY_HDR_SIZE)
                    {
                        prvHandleLegacyComplete(ch, last_rc, allow_replay);
                    }
                }
            }
            return;
        }
        else
        {
            ch->legacy_buf[ch->legacy_pos++] = b;
            if (ch->legacy_pos == ch->legacy_expected)
            {
                prvHandleLegacyComplete(ch, last_rc, allow_replay);
            }
            return;
        }
    }

    if (b == k_chan_magic[0])
    {
        ch->rx_mode   = MDM_RX_MCHN;
        ch->rx_buf[0] = b;
        ch->rx_pos    = 1u;
    }
    else if (b == k_legacy_magic[0])
    {
        ch->rx_mode         = MDM_RX_LEGACY;
        ch->legacy_buf[0]   = b;
        ch->legacy_pos      = 1u;
        ch->legacy_expected = 0u;
    }
    else
    {
        ch->diag.aux_resync++;
    }
}


static int prvParseApAux(mdm_chan_t *ch, const uint8_t *bytes, size_t len)
{
    int rc = MODEM_CTL_CHAN_OK;
    for (size_t i = 0u; i < len; i++)
    {
        prvFeedApAuxByte(ch, bytes[i], &rc, 1u);
    }
    return rc;
}
#endif /* ROLE_AP */

/* ========================= CP 专用实现 ========================= */
#ifdef ROLE_CP
static int prvInitCp(mdm_chan_t *ch, mdm_chan_role_e role, mdmctrl_pool_t *shm,
                     uint32_t shm_phys_addr, const mdm_chan_ops_t *ops)
{
    int rc;
    if (role != MDM_CHAN_ROLE_CP)
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }
    rc = prvInitCommon(ch, role, shm, shm_phys_addr, ops);
    if (rc != MODEM_CTL_CHAN_OK)
    {
        return rc;
    }
    if (shm != NULL)
    {
        ch->tx_pool = &shm->m2a_pool;
        ch->rx_pool = &shm->a2m_pool;
    }
    return MODEM_CTL_CHAN_OK;
}

/**
 * @brief CP 校验并挂载 TOPRAM 发布的共享池；语音环挂载成功后再统一置 READY。
 * @param ch            通道实例指针（须为 CP 角色）。
 * @param shm           映射后的 16KB 共享池指针。
 * @param shm_phys_addr AP 发布的 16KB 共享池物理地址。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
static int prvAttachShm(mdm_chan_t *ch, mdmctrl_pool_t *shm, uint32_t shm_phys_addr)
{
    int rc;

    if (ch == NULL || ch->role != MDM_CHAN_ROLE_CP || shm == NULL || shm_phys_addr == 0u)
    {
        return MODEM_CTL_CHAN_ERR_PARAM;
    }

    prvLock(ch);
    if (ch->shm != NULL)
    {
        rc = (ch->shm == shm && ch->shm_phys_addr == shm_phys_addr)
                 ? MODEM_CTL_CHAN_OK
                 : MODEM_CTL_CHAN_ERR_STATE;
        prvUnlock(ch);
        return rc;
    }

    rc = mdmctrl_pool_attach(shm, &ch->ops.mem_ops);
    if (rc == MODEM_CTL_CHAN_OK)
    {
        ch->shm           = shm;
        ch->shm_phys_addr = shm_phys_addr;
        ch->tx_pool       = &shm->m2a_pool;
        ch->rx_pool       = &shm->a2m_pool;
    }
    prvUnlock(ch);
    return rc;
}

/* CP 发布自身版本和能力；此时尚未挂载共享池，不能发送业务消息。 */
void mdm_chan_shm_cp_start(mdm_chan_t *ch, volatile mdm_chan_shm_desc_t *desc)
{
    const modem_ctl_chan_mem_ops_t *mem = &ch->ops.mem_ops;
    desc->cp_magic = 0u;
    desc->cp_ready = 0u;
    prvShmBarrier(mem);
    desc->cp_version = MDM_CHAN_SHM_DESC_VER;
    desc->cp_flags = MDM_CHAN_DESC_REQUIRED |
        (ch->ops.attach_voice != NULL ? MDM_CHAN_DESC_FLAG_VOICE_RING : 0u);
    prvShmBarrier(mem);
    desc->cp_magic = MDM_CHAN_CP_MAGIC;
    prvShmBarrier(mem);
}

static int prvAddrValid(uint32_t addr, uint32_t size, uint32_t expect_size)
{
    uint64_t end;
    if (addr == 0u || (addr & (MODEM_CTL_POOL_CACHE_LINE - 1u)) != 0u)
    {
        return 0;
    }
    if ((expect_size == 0u) ? (size == 0u) : (size != expect_size))
    {
        return 0;
    }
    end = (uint64_t)addr + (uint64_t)size;
    return (end <= 0x100000000ULL) ? 1 : 0;
}

static int prvRangesOverlap(uint32_t a, uint32_t alen, uint32_t b, uint32_t blen)
{
    return ((uint64_t)a < (uint64_t)b + blen) && ((uint64_t)b < (uint64_t)a + alen);
}

/* CP 校验 AP 发布的信息，挂载控制池和可选语音环，最后发布 cp_ready。 */
int mdm_chan_shm_cp_poll(mdm_chan_t *ch, volatile mdm_chan_shm_desc_t *desc)
{
    mdm_chan_shm_desc_t snap;
    uint32_t flags;
    mdmctrl_pool_t *mapped;
    uint8_t newly_attached;
    int rc;
    if (ch == NULL || desc == NULL || ch->role != MDM_CHAN_ROLE_CP)
    {
        return 0;
    }
    prvShmBarrier(&ch->ops.mem_ops);
    if (!prvShmReadSnapshot(&snap, desc, &ch->ops.mem_ops) || !prvShmCompatible(&snap))
    {
        prvLock(ch);
        ch->state = MDM_CHAN_STATE_INIT;
        desc->cp_ready = 0u;
        prvShmBarrier(&ch->ops.mem_ops);
        prvUnlock(ch);
        return 0;
    }
    if (snap.cp_ready == 1u && mdm_chan_is_ready(ch))
    {
        return 1;
    }
    flags = snap.flags & snap.cp_flags & MDM_CHAN_DESC_SUPPORTED;
    if (ch->ops.map_shm == NULL ||
        !prvAddrValid(snap.pool_addr, snap.pool_size, (uint32_t)sizeof(mdmctrl_pool_t)))
    {
        return 0;
    }
    if ((flags & MDM_CHAN_DESC_FLAG_VOICE_RING) != 0u)
    {
        if (ch->ops.attach_voice == NULL ||
            !prvAddrValid(snap.voice_addr, snap.voice_size, 0u) ||
            prvRangesOverlap(snap.voice_addr, snap.voice_size, snap.pool_addr, snap.pool_size))
        {
            return 0;
        }
    }
    mapped = ch->ops.map_shm(snap.pool_addr, snap.pool_size, ch->ops.ctx);
    if (mapped == NULL)
    {
        return 0;
    }
    newly_attached = (ch->shm == NULL) ? 1u : 0u;
    rc = prvAttachShm(ch, mapped, snap.pool_addr);
    if (rc != MODEM_CTL_CHAN_OK)
    {
        return 0;
    }
    if ((flags & MDM_CHAN_DESC_FLAG_VOICE_RING) != 0u)
    {
        /* 必须保证协商的所有共享区可用，才能统一发布 ready；失败时回滚新挂载的池。 */
        if (ch->ops.attach_voice(snap.voice_addr, snap.voice_size, ch->ops.ctx) != MODEM_CTL_CHAN_OK)
        {
            if (newly_attached != 0u)
            {
                prvLock(ch);
                ch->shm           = NULL;
                ch->shm_phys_addr = 0u;
                ch->tx_pool       = NULL;
                ch->rx_pool       = NULL;
                prvUnlock(ch);
            }
            return 0;
        }
    }
    prvLock(ch);
    if (ch->state != MDM_CHAN_STATE_READY)
    {
        ch->diag.handshake_ok++;
    }
    ch->state = MDM_CHAN_STATE_READY;
    desc->cp_flags = flags;
    prvShmBarrier(&ch->ops.mem_ops);
    desc->cp_ready = 1u;
    prvShmBarrier(&ch->ops.mem_ops);
    prvUnlock(ch);
    return 1;
}

/* CP 只接收固定 16B MCHN 描述符，不需要 Assert 缓冲、校验和或重放逻辑。 */
static void prvFeedCpAuxByte(mdm_chan_t *ch, uint8_t b, int *last_rc)
{
    if (ch->rx_pos < sizeof(k_chan_magic) && b != k_chan_magic[ch->rx_pos])
    {
        ch->diag.aux_resync += ch->rx_pos;
        ch->rx_pos = 0u;
        if (b != k_chan_magic[0])
        {
            ch->diag.aux_resync++;
            return;
        }
    }
    ch->rx_buf[ch->rx_pos++] = b;
    if (ch->rx_pos == MDM_CHAN_AUX_FRAME_SIZE)
    {
        uint8_t frame[MDM_CHAN_AUX_FRAME_SIZE];
        int rc;
        memcpy(frame, ch->rx_buf, sizeof(frame));
        ch->rx_pos = 0u;
        rc = prvDispatchFrame(ch, frame);
        if (rc != MODEM_CTL_CHAN_OK) *last_rc = rc;
    }
}

static int prvParseCpAux(mdm_chan_t *ch, const uint8_t *bytes, size_t len)
{
    int rc = MODEM_CTL_CHAN_OK;
    for (size_t i = 0u; i < len; i++)
    {
        prvFeedCpAuxByte(ch, bytes[i], &rc);
    }
    return rc;
}
#endif /* ROLE_CP */

/* ========================= 固件角色部署 =========================
 * 产品只保留一个分支；双端分派仅为显式 Host 回环测试服务。
 */
#if defined(MDM_CHAN_HOST_TEST) && defined(ROLE_AP) && defined(ROLE_CP)
int mdm_chan_init(mdm_chan_t *ch, mdm_chan_role_e role, mdmctrl_pool_t *shm,
                  uint32_t shm_phys_addr, const mdm_chan_ops_t *ops)
{
    return role == MDM_CHAN_ROLE_AP ? prvInitAp(ch, role, shm, shm_phys_addr, ops)
                                   : prvInitCp(ch, role, shm, shm_phys_addr, ops);
}
static int prvParseAux(mdm_chan_t *ch, const uint8_t *bytes, size_t len)
{
    return ch->role == MDM_CHAN_ROLE_AP ? prvParseApAux(ch, bytes, len)
                                       : prvParseCpAux(ch, bytes, len);
}
#elif defined(ROLE_AP)
int mdm_chan_init(mdm_chan_t *ch, mdm_chan_role_e role, mdmctrl_pool_t *shm,
                  uint32_t shm_phys_addr, const mdm_chan_ops_t *ops)
{
    return prvInitAp(ch, role, shm, shm_phys_addr, ops);
}
static int prvParseAux(mdm_chan_t *ch, const uint8_t *bytes, size_t len)
{
    return prvParseApAux(ch, bytes, len);
}
#elif defined(ROLE_CP)
int mdm_chan_init(mdm_chan_t *ch, mdm_chan_role_e role, mdmctrl_pool_t *shm,
                  uint32_t shm_phys_addr, const mdm_chan_ops_t *ops)
{
    return prvInitCp(ch, role, shm, shm_phys_addr, ops);
}
static int prvParseAux(mdm_chan_t *ch, const uint8_t *bytes, size_t len)
{
    return prvParseCpAux(ch, bytes, len);
}
#endif
