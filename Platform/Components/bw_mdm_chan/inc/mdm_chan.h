/* 通道业务公共类型；不包含共享区布局、平台钩子或通道实例。 */
#ifndef MDM_CHAN_H
#define MDM_CHAN_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MODEM_CTL_POOL_MAX_LEN 2048u
#define MDM_CHAN_FAST_MAX 28u

#define MDM_CHAN_ID_CMI             0u
#define MDM_CHAN_ID_IMS             1u
#define MDM_CHAN_ID_DIAG            3u /* mdm_chandiag：消息交互、控制命令及共享池诊断。 */
#define MDM_CHAN_ID_MAX             4u

#define MDM_CHAN_FLAG_NORMAL        0u
#define MDM_CHAN_FLAG_FAST          (1u << 0) /* 当前产品未接 tx_fast，自动回落普通共享池。 */

/* ---- 返回码 ---- */
typedef enum
{
    MODEM_CTL_CHAN_OK            =  0,
    MODEM_CTL_CHAN_ERR_PARAM     = -1,
    MODEM_CTL_CHAN_ERR_BUSY      = -2,
    MODEM_CTL_CHAN_ERR_TOO_LARGE = -3,
    MODEM_CTL_CHAN_ERR_BAD_DESC  = -4,
    MODEM_CTL_CHAN_ERR_STATE     = -5
} modem_ctl_chan_rc_e;

/* 零拷贝令牌：只能由 alloc 填写，不得自行构造、修改或在提交后重用。 */
/* ---- 跨核传递的 8B 块描述符（不含虚地址） ---- */
typedef struct
{
    uint8_t  dir;
    uint8_t  pool_id;
    uint8_t  blk_idx;
    uint8_t  blk_cnt;
    uint16_t data_len;
    uint16_t rsv;
} mdmctrl_pool_desc_t;

/* ---- 接收回调（运行在接收任务上下文，不可跨调用保留 data 指针） ---- */
typedef void (*mdm_chan_rx_cb_t)(const void *data, uint16_t len, uint32_t flags, void *user);

/* ---- 通道诊断计数 ---- */
typedef struct
{
    uint32_t tx_ok;
    uint32_t tx_err;
    uint32_t rx_ok;
    uint32_t rx_err;
    uint32_t fast_tx_ok;
    uint32_t fast_fallback;
    uint32_t aux_resync;
    uint32_t handshake_ok;
    uint32_t legacy_rx_ok; /* CP 保持 0；公共结构 ABI 不受角色宏影响。 */
    uint32_t voice_bell_err; /* 帧已提交但语音门铃入队失败的次数。 */
} mdm_chan_diag_t;


#ifdef __cplusplus
}
#endif
#endif /* MDM_CHAN_H */
