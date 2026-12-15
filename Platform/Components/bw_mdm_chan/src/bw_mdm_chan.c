/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_mdm_chan.c
Description : U560 AP (Cortex-A7) FreeRTOS hardware binding for mdm_chan and voice ring.
History:
***************************************************************************/

#include "bw_mdm_chan_internal.h"
#include "mdm_chan_shm_internal.h"

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "u560_vserial.h"
#include "u560_cp_rx.h"
#include "bsp_cache.h"
#include "u560_addr.h"
#include "cmsis_gcc.h"

#if defined(ENABLE_U560_AMP) && (ENABLE_U560_AMP == 1)
#include "virtio_amp_ctrl.h"
#endif

#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
#include "u560_cp_monitor.h"
#endif

#include <string.h>

_Static_assert(U560_MDM_CHAN_DESC_BASE == MDM_CHAN_SHM_DESC_BASE &&
               U560_MDM_CHAN_DESC_SIZE == MDM_CHAN_SHM_DESC_SIZE,
               "platform TOPRAM reservation must match the channel ABI");
#if defined(ENABLE_U560_AMP) && (ENABLE_U560_AMP == 1)
_Static_assert(AMP_CTRL_CMD_VOICE == MDM_VOICE_AMP_CMD && EVT_MSG == MDM_VOICE_AMP_EVT_MSG,
               "AP voice doorbell wire ABI mismatch");
#endif

#define BW_MDM_CHAN_RX_POLL_MS  200u
#define BW_MDM_CHAN_RX_BUF_SIZE 128u

_Alignas(64) static mdmctrl_pool_t  s_ap_shm;
_Alignas(64) static mdm_voice_shm_t s_ap_voice_shm;
static mdm_chan_t           s_ap_chan;
static SemaphoreHandle_t    s_ap_lock;
static mdm_chan_rx_cb_t     s_ap_cli_rx_cb;
static bw_mdm_voice_rx_cb_t s_ap_voice_dl_cb;
static void                *s_ap_voice_dl_user;
static volatile uint8_t     s_ap_inited;
static uint8_t              s_ap_handshake_polled;
static TickType_t           s_ap_handshake_last_tick;
static volatile uint8_t     s_ap_voice_ready;
static volatile uint8_t     s_ap_voice_flush_pending;

static void prvApDcacheClean(const void *addr, size_t len, void *ctx)
{
    (void)ctx;
    if (addr != NULL && len > 0u)
    {
        bsp_dcache_clean_range((uintptr_t)addr, len);
    }
}

static void prvApDcacheInvalidate(const void *addr, size_t len, void *ctx)
{
    (void)ctx;
    if (addr != NULL && len > 0u)
    {
        bsp_dcache_invalidate_range((uintptr_t)addr, len);
    }
}

static void prvApDsb(void *ctx)
{
    (void)ctx;
    __DSB();
}

/* Called while CP is held in reset. No RTOS objects or cached payloads needed. */
void bw_mdm_chan_prepare_cp_boot(void)
{
    modem_ctl_chan_mem_ops_t mem = {0};
    mem.memory_barrier = prvApDsb;
    mdm_chan_shm_prepare((volatile mdm_chan_shm_desc_t *)(uintptr_t)
                         MDM_CHAN_SHM_DESC_BASE, &mem);
}

static void prvApLock(void *ctx)
{
    (void)ctx;
    if (s_ap_lock != (SemaphoreHandle_t)0)
    {
        (void)xSemaphoreTake(s_ap_lock, portMAX_DELAY);
    }
}

static void prvApUnlock(void *ctx)
{
    (void)ctx;
    if (s_ap_lock != (SemaphoreHandle_t)0)
    {
        (void)xSemaphoreGive(s_ap_lock);
    }
}

static int prvApTxAux(const uint8_t *frame, uint16_t len, void *ctx)
{
    (void)ctx;
    return (u560_vserial_write_frame(U560_VSERIAL_LINE_AUX, frame, len) == 0) ? 0 : -1;
}

#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
static void prvApOnLegacyAuxFrame(const uint8_t *frame, uint16_t len, void *ctx)
{
    (void)ctx;
    (void)u560_cp_monitor_feed_bytes(frame, (size_t)len);
}
#endif

/* AMP 回调和 flush 来自任务上下文；AUX IRQ 使用下方独立的 FromISR 通知。 */
static void prvApWakeRxTask(void)
{
    u560_cp_rx_wake();
}

static BaseType_t prvApAuxRxNotify(int line_id, void *arg)
{
    (void)line_id;
    (void)arg;
    return u560_cp_rx_wake_from_isr(); /* vserial IRQ 统一执行必要的调度切换。 */
}

#if defined(ENABLE_U560_AMP) && (ENABLE_U560_AMP == 1)
static void prvApVoiceBellCb(const struct amp_ctrl_msg *msg, void *ctx)
{
    (void)msg;
    (void)ctx;
    prvApWakeRxTask();
}
#endif

/* 下行语音环和 flush 的唯一消费者；业务回调只复制并非阻塞投递。 */
static void prvApDrainVoice(void)
{
    mdm_voice_hdr_t hdr;
    uint8_t payload[MDM_VOICE_MAX_PAYLOAD];
    if (s_ap_voice_ready == 0u)
    {
        return;
    }
    for (;;)
    {
        uint8_t flush;
        bw_mdm_voice_rx_cb_t cb;
        void *user;
        taskENTER_CRITICAL();
        flush = s_ap_voice_flush_pending;
        s_ap_voice_flush_pending = 0u;
        taskEXIT_CRITICAL();
        if (flush != 0u)
        {
            (void)mdm_voice_ring_flush(&s_ap_voice_shm.dl_ring, &s_ap_chan.ops.mem_ops);
        }
        if (mdm_voice_ring_pop(&s_ap_voice_shm.dl_ring, &hdr, payload,
                sizeof(payload), &s_ap_chan.ops.mem_ops) != MODEM_CTL_CHAN_OK)
        {
            break;
        }
        prvApLock(NULL);
        cb = s_ap_voice_dl_cb;
        user = s_ap_voice_dl_user;
        prvApUnlock(NULL);
        if (cb != NULL)
        {
            cb(&hdr, payload, user);
        }
    }
}

static void prvKickCpHandshakeIfNeeded(const volatile mdm_chan_shm_desc_t *desc)
{
    __DSB();
    if (desc->magic != MDM_CHAN_SHM_DESC_MAGIC ||
        desc->cp_magic != MDM_CHAN_CP_MAGIC)
    {
        return;
    }
    __DSB();
    /* 与 prvShmCompatible() 对齐：仅当版本/能力/保留字均合法且 cp_ready==0 时才发 0B 门铃，避免打扰不兼容 CP。 */
    if (desc->version == MDM_CHAN_SHM_DESC_VER &&
        desc->cp_version == MDM_CHAN_SHM_DESC_VER &&
        desc->cp_epoch == 0u && desc->ap_epoch == 0u &&
        (desc->flags & desc->cp_flags & MDM_CHAN_DESC_REQUIRED) == MDM_CHAN_DESC_REQUIRED &&
        desc->rsv[0] == 0u && desc->rsv[1] == 0u && desc->rsv[2] == 0u &&
        desc->cp_ready == 0u)
    {
        u560_vserial_kick_tx(U560_VSERIAL_LINE_AUX);
    }
}

/* 由共用 cp_rx 调用：控制/语音先于网络批次，不创建额外的 mdm_chan 任务。 */
static unsigned prvApPollRx(void *arg)
{
    uint8_t rx_buf[BW_MDM_CHAN_RX_BUF_SIZE];
    volatile mdm_chan_shm_desc_t *desc =
        (volatile mdm_chan_shm_desc_t *)(uintptr_t)MDM_CHAN_SHM_DESC_BASE;
    int n;
    (void)arg;
    if (s_ap_inited == 0u) return 0u;
    if (mdm_chan_is_ready(&s_ap_chan) == 0)
    {
        TickType_t now = xTaskGetTickCount();
        /* 网络繁忙不能把启动握手重试放大成每包门铃；仍按 200ms 推进。 */
        if (s_ap_handshake_polled != 0u &&
            (TickType_t)(now - s_ap_handshake_last_tick) < pdMS_TO_TICKS(BW_MDM_CHAN_RX_POLL_MS))
        {
            return 0u;
        }
        s_ap_handshake_polled = 1u;
        s_ap_handshake_last_tick = now;
        if (mdm_chan_shm_ap_poll(&s_ap_chan, desc) == 0)
        {
            prvKickCpHandshakeIfNeeded(desc);
            return 0u;
        }
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
        /* 握手前保留旧 CP monitor；切换时不 flush，保留紧随 ready 的首包。 */
        (void)u560_cp_monitor_set_external_feed(1);
#endif
        (void)u560_vserial_register_rx_notify(U560_VSERIAL_LINE_AUX, prvApAuxRxNotify, NULL);
        s_ap_voice_ready = ((desc->cp_flags & MDM_CHAN_DESC_FLAG_VOICE_RING) != 0u);
    }
    n = u560_vserial_read(U560_VSERIAL_LINE_AUX, rx_buf, sizeof(rx_buf), 0u);
    if (n > 0) (void)mdm_chan_on_aux_bytes(&s_ap_chan, rx_buf, (size_t)n);
    prvApDrainVoice();
    return n > 0 ? U560_CP_RX_MORE : 0u;
}

/**
 * @brief 初始化 AP 侧控制池和语音环，接入共用 cp_rx，再发布握手信息。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int bw_mdm_chan_init(void)
{
    u560_vserial_diag_t vs_diag;
    mdm_chan_ops_t      ops;
    int                 rc = MODEM_CTL_CHAN_ERR_STATE;

    if (s_ap_inited != 0u)
    {
        return MODEM_CTL_CHAN_OK;
    }

    memset(&vs_diag, 0, sizeof(vs_diag));
    if (u560_vserial_get_diag(U560_VSERIAL_LINE_AUX, &vs_diag) != 0 || vs_diag.initialized == 0)
    {
        if (u560_vserial_init_default() != 0) return MODEM_CTL_CHAN_ERR_STATE;
    }

    s_ap_lock = xSemaphoreCreateMutex();
    if (s_ap_lock == (SemaphoreHandle_t)0)
    {
        goto fail;
    }

    memset(&ops, 0, sizeof(ops));
    ops.mem_ops.dcache_clean      = prvApDcacheClean;
    ops.mem_ops.dcache_invalidate = prvApDcacheInvalidate;
    ops.mem_ops.memory_barrier    = prvApDsb;
    ops.tx_aux                    = prvApTxAux;
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
    ops.on_legacy_aux_frame       = prvApOnLegacyAuxFrame;
#endif
    ops.lock                      = prvApLock;
    ops.unlock                    = prvApUnlock;

    /* U560 AP 采用 VA=PA 恒等映射，直接传递池虚地址作为物理地址 */
    rc = mdm_chan_init(&s_ap_chan,
                       MDM_CHAN_ROLE_AP,
                       &s_ap_shm,
                       (uint32_t)(uintptr_t)&s_ap_shm,
                       &ops);
    if (rc != MODEM_CTL_CHAN_OK)
    {
        goto fail;
    }

    rc = mdm_voice_shm_init(&s_ap_voice_shm, &ops.mem_ops);
    if (rc != MODEM_CTL_CHAN_OK)
    {
        goto fail;
    }


    s_ap_handshake_polled = 0u;
    if (u560_cp_rx_register(U560_CP_RX_CONTROL, prvApPollRx, NULL) != 0)
    {
        rc = MODEM_CTL_CHAN_ERR_STATE;
        goto fail;
    }

#if defined(ENABLE_U560_AMP) && (ENABLE_U560_AMP == 1)
    amp_ctrl_register_voice_callback(prvApVoiceBellCb, NULL);
#endif
    mdm_chan_shm_publish((volatile mdm_chan_shm_desc_t *)(uintptr_t)MDM_CHAN_SHM_DESC_BASE,
        (uint32_t)(uintptr_t)&s_ap_shm, (uint32_t)(uintptr_t)&s_ap_voice_shm,
        sizeof(s_ap_voice_shm), &s_ap_chan.ops.mem_ops);
    s_ap_inited = 1u;
    prvKickCpHandshakeIfNeeded((const volatile mdm_chan_shm_desc_t *)(uintptr_t)MDM_CHAN_SHM_DESC_BASE);
    prvApWakeRxTask(); /* 地址发布后立即推进首轮握手，不必等待补扫超时。 */
    return MODEM_CTL_CHAN_OK;
fail:
#if defined(ENABLE_U560_AMP) && (ENABLE_U560_AMP == 1)
    amp_ctrl_register_voice_callback(NULL, NULL);
#endif
    if (s_ap_lock != NULL) { vSemaphoreDelete(s_ap_lock); s_ap_lock = NULL; }
    s_ap_voice_ready = 0u;
    return rc != MODEM_CTL_CHAN_OK ? rc : MODEM_CTL_CHAN_ERR_STATE;
}

/**
 * @brief 查询 AP 控制通道是否已握手就绪。
 * @return 1 表示就绪，0 表示未就绪。
 */
int bw_mdm_chan_is_ready(void)
{
    return (s_ap_inited != 0u) ? mdm_chan_is_ready(&s_ap_chan) : 0;
}

/**
 * @brief 从 AP 发送池分配零拷贝发送缓冲区。
 * @param len     请求载荷长度。
 * @param desc    输出块描述符。
 * @param buf_out 输出可写缓冲区地址。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int bw_mdm_chan_alloc(uint16_t len, mdmctrl_pool_desc_t *desc, void **buf_out)
{
    if (s_ap_inited == 0u)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }
    return mdm_chan_alloc(&s_ap_chan, len, desc, buf_out);
}

/**
 * @brief 按子通道号提交并经 AUX 发送零拷贝描述符。
 * @param chan_id 子通道编号（如 CMI=0, IMS=1）。
 * @param desc    由 bw_mdm_chan_alloc 返回的块描述符。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int bw_mdm_chan_send_desc_ch(uint8_t chan_id, const mdmctrl_pool_desc_t *desc)
{
    if (s_ap_inited == 0u)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }
    return mdm_chan_send_desc_ch(&s_ap_chan, chan_id, desc);
}

/**
 * @brief 默认 CMI 子通道提交并经 AUX 发送零拷贝描述符。
 * @param desc 由 bw_mdm_chan_alloc 返回的块描述符。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int bw_mdm_chan_send_desc(const mdmctrl_pool_desc_t *desc)
{
    return bw_mdm_chan_send_desc_ch(MDM_CHAN_ID_CMI, desc);
}

/**
 * @brief 取消尚未发送的零拷贝缓冲区。
 * @param desc 由 bw_mdm_chan_alloc 返回的块描述符。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int bw_mdm_chan_cancel(const mdmctrl_pool_desc_t *desc)
{
    if (s_ap_inited == 0u)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }
    return mdm_chan_cancel(&s_ap_chan, desc);
}

/**
 * @brief 按子通道号一步拷贝发送控制消息到 CP。
 * @param chan_id 子通道编号（如 CMI=0, IMS=1）。
 * @param data    待发送字节数据。
 * @param len     数据长度。
 * @param flags   发送标志。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int bw_mdm_chan_send_ch(uint8_t chan_id, const void *data, uint16_t len, uint32_t flags)
{
    if (s_ap_inited == 0u)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }
    return mdm_chan_send_ch(&s_ap_chan, chan_id, data, len, flags);
}

/**
 * @brief 默认 CMI 子通道一步拷贝发送控制消息到 CP。
 * @param data  待发送字节数据。
 * @param len   数据长度。
 * @param flags 发送标志。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int bw_mdm_chan_send(const void *data, uint16_t len, uint32_t flags)
{
    return bw_mdm_chan_send_ch(MDM_CHAN_ID_CMI, data, len, flags);
}

/**
 * @brief 按子通道号注册 AP 侧控制消息接收回调。
 * @param chan_id 子通道编号（如 CMI=0, IMS=1）。
 * @param cb      接收回调。
 * @param user    用户上下文。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int bw_mdm_chan_register_ch(uint8_t chan_id, mdm_chan_rx_cb_t cb, void *user)
{
    if (s_ap_inited == 0u)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }
    return mdm_chan_register_ch(&s_ap_chan, chan_id, cb, user);
}

/**
 * @brief 注册默认 CMI 子通道 AP 侧控制消息接收回调。
 * @param cb   接收回调。
 * @param user 用户上下文。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int bw_mdm_chan_register_rx(mdm_chan_rx_cb_t cb, void *user)
{
    return bw_mdm_chan_register_ch(MDM_CHAN_ID_CMI, cb, user);
}

/**
 * @brief 读取 AP 通道诊断计数器快照。
 * @param out 输出诊断结构体。
 */
void bw_mdm_chan_get_diag(mdm_chan_diag_t *out)
{
    if (s_ap_inited != 0u)
    {
        mdm_chan_get_diag(&s_ap_chan, out);
    }
}

/* 调用方持有本核通道锁；对端仍可能继续收发，这是诊断瞬时快照。 */
static void prvApPoolStatus(const oneway_pool_t *pool, bw_mdm_chan_pool_status_t *out)
{
    const volatile pool_man_t *h = &pool->header;
    out->small_prod = h->prod.small_bitmap;
    out->small_free = h->cons.small_free_bitmap;
    out->k1_prod = h->prod.k1_bitmap;
    out->k1_free = h->cons.k1_free_bitmap;
    out->alloc_cnt = h->prod.alloc_cnt;
    out->free_cnt = h->cons.free_cnt;
    out->busy_cnt = h->prod.busy_cnt;
}

/* TOPRAM 无缓存；消息池只失效 CP 所写的 cache line，不能丢弃 AP 自己的脏数据。 */
void bw_mdm_chan_get_status(bw_mdm_chan_status_t *out)
{
    const volatile uint32_t *src = (const volatile uint32_t *)(uintptr_t)MDM_CHAN_SHM_DESC_BASE;
    uint32_t *dst;
    if (out == NULL) return;
    memset(out, 0, sizeof(*out));
    if (s_ap_inited == 0u) return;
    prvApLock(NULL);
    out->initialized = 1u;
    out->ready = (uint8_t)mdm_chan_is_ready(&s_ap_chan);
    out->voice_ready = s_ap_voice_ready;
    out->diag = s_ap_chan.diag;
    for (uint8_t i = 0u; i < MDM_CHAN_ID_MAX; i++)
    {
        if (s_ap_chan.rx_cbs[i] != NULL)
        {
            out->rx_used_mask |= (uint8_t)(1u << i);
            if (s_ap_chan.rx_cbs[i] == s_ap_cli_rx_cb) out->cli_rx_mask |= (uint8_t)(1u << i);
        }
    }
    __DSB();
    dst = (uint32_t *)&out->shm;
    for (size_t i = 0u; i < sizeof(out->shm) / sizeof(uint32_t); i++) dst[i] = src[i];
    __DSB();
    prvApDcacheInvalidate(&s_ap_shm.a2m_pool.header.cons, MODEM_CTL_POOL_CACHE_LINE, NULL);
    prvApDcacheInvalidate(&s_ap_shm.m2a_pool.header.prod, MODEM_CTL_POOL_CACHE_LINE, NULL);
    prvApPoolStatus(&s_ap_shm.a2m_pool, &out->pool[0]);
    prvApPoolStatus(&s_ap_shm.m2a_pool, &out->pool[1]);
    prvApUnlock(NULL);
}

int bw_mdm_chan_cli_bind(uint8_t chan_id, mdm_chan_rx_cb_t cb, void *user, int enable)
{
    int rc = MODEM_CTL_CHAN_OK;
    if (chan_id >= MDM_CHAN_ID_MAX || cb == NULL) return MODEM_CTL_CHAN_ERR_PARAM;
    if (s_ap_inited == 0u) return MODEM_CTL_CHAN_ERR_STATE;
    prvApLock(NULL);
    if (s_ap_chan.rx_cbs[chan_id] != NULL &&
        (s_ap_chan.rx_cbs[chan_id] != cb || s_ap_chan.rx_users[chan_id] != user))
    {
        rc = MODEM_CTL_CHAN_ERR_BUSY;
    }
    else
    {
        s_ap_cli_rx_cb = cb;
        s_ap_chan.rx_cbs[chan_id] = enable != 0 ? cb : NULL;
        s_ap_chan.rx_users[chan_id] = enable != 0 ? user : NULL;
    }
    prvApUnlock(NULL);
    return rc;
}

/**
 * @brief 查询 AP 语音共享环是否已握手就绪。
 * @return 1 表示就绪，0 表示未就绪。
 */
int bw_mdm_voice_is_ready(void)
{
    return (s_ap_inited != 0u && s_ap_voice_ready != 0u && mdm_chan_is_ready(&s_ap_chan)) ? 1 : 0;
}

/**
 * @brief AP 发送一帧上行 AMR-NB/AMR-WB 裸帧到 CP，并通过 amp_ctrl 敲响语音门铃。
 * @param hdr     16B 语音帧头。
 * @param payload AMR 裸帧净荷。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int bw_mdm_voice_send_ul(const mdm_voice_hdr_t *hdr, const void *payload)
{
    int rc;

    if (s_ap_inited == 0u || s_ap_voice_ready == 0u || mdm_chan_is_ready(&s_ap_chan) == 0)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }

    rc = mdm_voice_ring_push(&s_ap_voice_shm.ul_ring, hdr, payload, &s_ap_chan.ops.mem_ops);
    if (rc != MODEM_CTL_CHAN_OK)
    {
        return rc;
    }

#if defined(ENABLE_U560_AMP) && (ENABLE_U560_AMP == 1)
    {
        struct amp_ctrl_msg bell;
        memset(&bell, 0, sizeof(bell));
        bell.cmd      = MDM_VOICE_AMP_CMD;
        bell.core_id  = CORE_PS;
        bell.evt_type = MDM_VOICE_AMP_EVT_MSG;
        if (amp_ctrl_send_a7_async_msg(&bell) != 0)
        {
            prvApLock(NULL);
            s_ap_chan.diag.voice_bell_err++;
            prvApUnlock(NULL);
        }
    }
#endif
    return MODEM_CTL_CHAN_OK;
}

/**
 * @brief 注册 AP 侧下行 AMR 语音帧接收回调（运行在共用 cp_rx 分发任务上下文）。
 * @param cb   接收回调。
 * @param user 用户上下文。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int bw_mdm_voice_register_dl(bw_mdm_voice_rx_cb_t cb, void *user)
{
    if (s_ap_inited == 0u)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }
    prvApLock(NULL);
    s_ap_voice_dl_cb   = cb;
    s_ap_voice_dl_user = user;
    prvApUnlock(NULL);
    return MODEM_CTL_CHAN_OK;
}

/**
 * @brief 清空 AP 下行语音环滞留帧。
 * @return MODEM_CTL_CHAN_OK 成功，否则返回负值错误码。
 */
int bw_mdm_voice_flush_dl(void)
{
    if (s_ap_inited == 0u || s_ap_voice_ready == 0u || mdm_chan_is_ready(&s_ap_chan) == 0)
    {
        return MODEM_CTL_CHAN_ERR_STATE;
    }
    taskENTER_CRITICAL();
    s_ap_voice_flush_pending = 1u;
    taskEXIT_CRITICAL();
    prvApWakeRxTask();
    return MODEM_CTL_CHAN_OK;
}
