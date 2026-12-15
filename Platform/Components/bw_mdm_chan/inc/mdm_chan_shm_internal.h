/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : mdm_chan_shm_internal.h
Description : TOPRAM static AP/CP capability and readiness ABI.
History:
***************************************************************************/

/*
 * mdm_chan_shm_internal.h — TOPRAM 双核共享区首地址发布与协商描述块（64B）
 *
 * 位于 TOPRAM（AP/CP 均以 Non-Cacheable 访问）：
 *   0x602052C0..0x602052FF（紧随 vsleep_state @ 0x602052A0，位于 vserial_aux @ 0x60205400 之前）
 *
 * AP 先启动，在 boot CP 前清零整个块。运行期每个字段只有一个写方。
 * AP 发布 magic/地址；CP 发布 cp_magic/version，验证并挂载后置 cp_ready=1。
 * 双方轮询，无 INIT/VOICE_INIT 报文。产品约定 AP/CP 总是同步启动，AP 先执行清零。
 * cp_epoch/ap_epoch 仅为零值预留字段，不实现递增或启动轮次确认。
 * v2 使用新 magic，v1 单向描述块不兼容；未知版本保持关闭。可选功能取交集。
 * TOPRAM 不做 cache clean/invalidate；仍需屏障保证字段发布顺序。
 */
#ifndef MDM_CHAN_SHM_INTERNAL_H
#define MDM_CHAN_SHM_INTERNAL_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MDM_CHAN_SHM_DESC_BASE      0x602052C0u
#define MDM_CHAN_SHM_DESC_SIZE      64u
#define MDM_CHAN_SHM_DESC_MAGIC     0x4D434802u /* "MCH\x02"; AP writer */
#define MDM_CHAN_SHM_DESC_VER       2u
#define MDM_CHAN_CP_MAGIC           0x4D435002u /* CP writer */

#define MDM_CHAN_DESC_FLAG_DUAL_MAGIC (1u << 0)
#define MDM_CHAN_DESC_FLAG_VOICE_RING (1u << 1)
#define MDM_CHAN_DESC_FLAG_STATIC     (1u << 2)
#define MDM_CHAN_DESC_REQUIRED (MDM_CHAN_DESC_FLAG_DUAL_MAGIC | MDM_CHAN_DESC_FLAG_STATIC)
#define MDM_CHAN_DESC_SUPPORTED (MDM_CHAN_DESC_REQUIRED | MDM_CHAN_DESC_FLAG_VOICE_RING)

typedef struct
{
    uint32_t magic;      /* 最后写入：MDM_CHAN_SHM_DESC_MAGIC */
    uint32_t version;    /* AP: descriptor, pool and AUX ABI version */
    uint32_t pool_addr;  /* AP 16KB mdmctrl_pool_t 物理首地址（64B 对齐） */
    uint32_t pool_size;  /* sizeof(mdmctrl_pool_t) = 16384 */
    uint32_t voice_addr; /* AP 4.3KB mdm_voice_shm_t 物理首地址（0=未启用） */
    uint32_t voice_size; /* sizeof(mdm_voice_shm_t) = 4352 */
    uint32_t flags;      /* MDM_CHAN_DESC_FLAG_* */
    uint32_t cp_magic;   /* CP: support marker, published last at CP startup */
    uint32_t cp_version; /* CP: supported ABI; exact match required */
    uint32_t cp_epoch;   /* Reserved: zero; no epoch protocol in this product */
    uint32_t ap_epoch;   /* Reserved: zero; AP/CP always boot together */
    uint32_t cp_flags;   /* CP: supported flags, then negotiated flags when ready */
    uint32_t cp_ready;   /* CP: 1 only after compatible AP regions attached */
    uint32_t rsv[3];     /* AP clears before boot CP; zero in v2 */
} mdm_chan_shm_desc_t;

_Static_assert(sizeof(mdm_chan_shm_desc_t) == MDM_CHAN_SHM_DESC_SIZE,
               "mdm_chan_shm_desc_t must be 64 bytes");
_Static_assert(offsetof(mdm_chan_shm_desc_t, cp_magic) == 28u &&
               offsetof(mdm_chan_shm_desc_t, ap_epoch) == 40u &&
               offsetof(mdm_chan_shm_desc_t, cp_ready) == 48u,
               "static handshake field offsets are part of the ABI");

#ifdef __cplusplus
}
#endif

#endif /* MDM_CHAN_SHM_INTERNAL_H */
