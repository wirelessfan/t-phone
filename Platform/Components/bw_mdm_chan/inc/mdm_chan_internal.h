/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : mdm_chan_internal.h
Description : Transport-private state, wire format and platform integration interfaces.
History:
***************************************************************************/

/*
 * mdm_chan_internal.h — AP/CP 对称控制面传输通道接口（支持多路 chan_id 复用）
 *
 * 16B 固定小端 AUX 控制帧布局（MDM_CHAN_AUX_FRAME_SIZE = 16）：
 *   0..3   u32 magic   = MDM_CHAN_MAGIC ("MCHN", 0x4E48434D)
 *   4      u8  ver     = MDM_CHAN_VER (1)
 *   5      u8  type    = DATA_DESC(3)，其余类型拒绝
 *   6      u8  chan_id = 0: BW_CMI, 1: IMS_CTRL, 2: 保留, 3: mdm_chandiag
 *   7      u8  rsv     = 0
 *   8..15  mdmctrl_pool_desc_t (8B)
 * 地址/版本/就绪信息统一由 TOPRAM 静态描述块发布，无初始化 req/ack 报文。
 */
#ifndef MDM_CHAN_INTERNAL_H
#define MDM_CHAN_INTERNAL_H

#include "mdm_chan.h"
#include "mdm_chan_pool_internal.h"
#include "mdm_chan_shm_internal.h"

_Static_assert(sizeof(mdm_chan_diag_t) == 40u, "public diagnostic ABI must be role-independent");

/* 产品只允许选择一个角色；双角色仅用于 Host 回环测试。 */
#if !defined(ROLE_AP) && !defined(ROLE_CP)
#error "mdm_chan requires ROLE_AP or ROLE_CP"
#endif
#if defined(ROLE_AP) && defined(ROLE_CP) && !defined(MDM_CHAN_HOST_TEST)
#error "Product firmware must select exactly one mdm_chan role"
#endif

#ifndef MDM_CHAN_ENABLE_FAST
#define MDM_CHAN_ENABLE_FAST 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define MDM_CHAN_MAGIC              0x4E48434Du /* "MCHN" */
#define MDM_CHAN_VER                1u
#define MDM_CHAN_AUX_FRAME_SIZE     16u

#ifdef ROLE_AP
#define MDM_CHAN_LEGACY_MAGIC       0x4950u /* 2B LE "IP": 0x50, 0x49 */
#define MDM_CHAN_LEGACY_VER         0x01u
#define MDM_CHAN_LEGACY_FLAG_CSUM   0x8000u
#define MDM_CHAN_LEGACY_HDR_SIZE    12u
#define MDM_CHAN_LEGACY_MAX_FRAME   256u

#endif /* ROLE_AP */

/* ---- 本端角色 ---- */
typedef enum
{
    MDM_CHAN_ROLE_AP = 0,
    MDM_CHAN_ROLE_CP = 1
} mdm_chan_role_e;

/* ---- 通道状态（启动单次握手二态） ---- */
typedef enum
{
    MDM_CHAN_STATE_INIT  = 0,
    MDM_CHAN_STATE_READY = 1
} mdm_chan_state_e;

/* ---- 平台传输与系统钩子 ---- */
typedef struct
{
    modem_ctl_chan_mem_ops_t mem_ops;
    int (*tx_aux)(const uint8_t *frame, uint16_t len, void *ctx);
#if MDM_CHAN_ENABLE_FAST
    int (*tx_fast)(const void *data, uint16_t len, void *ctx);
#endif
    void (*lock)(void *ctx);
    void (*unlock)(void *ctx);
    void *ctx;

#ifdef ROLE_CP
    mdmctrl_pool_t *(*map_shm)(uint32_t phys_addr, uint32_t size, void *ctx);
    int (*attach_voice)(uint32_t phys_addr, uint32_t size, void *ctx); /* CP 校验并挂载语音环 */
#endif /* ROLE_CP */
#ifdef ROLE_AP
    void (*on_legacy_aux_frame)(const uint8_t *frame, uint16_t len, void *ctx);
#endif /* ROLE_AP */
} mdm_chan_ops_t;

/* ---- 通道实例 ---- */
typedef struct
{
    mdm_chan_role_e  role;
    mdm_chan_state_e state;
    mdmctrl_pool_t  *shm;
    uint32_t         shm_phys_addr;
    oneway_pool_t   *tx_pool;
    oneway_pool_t   *rx_pool;
    mdm_chan_ops_t   ops;
    mdm_chan_rx_cb_t rx_cbs[MDM_CHAN_ID_MAX];
    void            *rx_users[MDM_CHAN_ID_MAX];
#if MDM_CHAN_ENABLE_FAST
    mdm_chan_rx_cb_t fast_rx_cb;
    void            *fast_rx_user;
#endif
    uint8_t          rx_buf[MDM_CHAN_AUX_FRAME_SIZE];
    uint8_t          rx_pos;
#ifdef ROLE_AP
    uint8_t          rx_mode;
    uint8_t          legacy_buf[MDM_CHAN_LEGACY_MAX_FRAME];
    uint16_t         legacy_pos;
    uint16_t         legacy_expected;
#endif /* ROLE_AP */
    mdm_chan_diag_t  diag;
} mdm_chan_t;

int  mdm_chan_init(mdm_chan_t *ch, mdm_chan_role_e role, mdmctrl_pool_t *shm,
                   uint32_t shm_phys_addr, const mdm_chan_ops_t *ops);
int  mdm_chan_is_ready(const mdm_chan_t *ch);
int  mdm_chan_register_ch(mdm_chan_t *ch, uint8_t chan_id, mdm_chan_rx_cb_t cb, void *user);
int  mdm_chan_register_rx(mdm_chan_t *ch, mdm_chan_rx_cb_t cb, void *user);
#if MDM_CHAN_ENABLE_FAST
int  mdm_chan_register_fast_rx(mdm_chan_t *ch, mdm_chan_rx_cb_t cb, void *user);
#endif
int  mdm_chan_alloc(mdm_chan_t *ch, uint16_t len, mdmctrl_pool_desc_t *desc, void **buf_out);
int  mdm_chan_send_desc_ch(mdm_chan_t *ch, uint8_t chan_id, const mdmctrl_pool_desc_t *desc);
int  mdm_chan_send_desc(mdm_chan_t *ch, const mdmctrl_pool_desc_t *desc);
int  mdm_chan_cancel(mdm_chan_t *ch, const mdmctrl_pool_desc_t *desc);
int  mdm_chan_send_ch(mdm_chan_t *ch, uint8_t chan_id, const void *data, uint16_t len, uint32_t flags);
int  mdm_chan_send(mdm_chan_t *ch, const void *data, uint16_t len, uint32_t flags);
int  mdm_chan_on_aux_bytes(mdm_chan_t *ch, const uint8_t *bytes, size_t len);
#if MDM_CHAN_ENABLE_FAST
int  mdm_chan_on_fast_rx(mdm_chan_t *ch, const void *data, uint16_t len);
#endif
void mdm_chan_get_diag(const mdm_chan_t *ch, mdm_chan_diag_t *out);

/* ---- 角色专用接口集中声明，公共收发 API 不穿插角色宏。 ---- */
#ifdef ROLE_AP
void mdm_chan_shm_prepare(volatile mdm_chan_shm_desc_t *desc,
                          const modem_ctl_chan_mem_ops_t *mem);
void mdm_chan_shm_publish(volatile mdm_chan_shm_desc_t *desc, uint32_t pool_addr,
                          uint32_t voice_addr, uint32_t voice_size,
                          const modem_ctl_chan_mem_ops_t *mem);
int mdm_chan_shm_ap_poll(mdm_chan_t *ch, volatile mdm_chan_shm_desc_t *desc);
#endif
#ifdef ROLE_CP
void mdm_chan_shm_cp_start(mdm_chan_t *ch, volatile mdm_chan_shm_desc_t *desc);
int mdm_chan_shm_cp_poll(mdm_chan_t *ch, volatile mdm_chan_shm_desc_t *desc);
#endif

#ifdef __cplusplus
}
#endif

#endif /* MDM_CHAN_INTERNAL_H */
