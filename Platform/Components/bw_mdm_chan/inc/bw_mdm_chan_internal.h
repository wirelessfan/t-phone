/* AP 启动/平台集成专用；业务模块只包含 bw_mdm_chan.h。 */
#ifndef BW_MDM_CHAN_INTERNAL_H
#define BW_MDM_CHAN_INTERNAL_H
#include "bw_mdm_chan.h"
#include "mdm_chan_internal.h"
#include "mdm_voice_internal.h"
#ifdef __cplusplus
extern "C" {
#endif
/** AP 在释放 CP 前清零固定 TOPRAM 描述块；此时 CP 必须尚未启动。 */
void bw_mdm_chan_prepare_cp_boot(void);
/** 初始化共享池和语音环，注册到共用 cp_rx，再发布 AP 支持信息；本模块不创建任务。
 * 成功仅表示本端初始化完成，业务应通过 is_ready 等待双端静态确认。
 */
int bw_mdm_chan_init(void);

/* CLI/平台调试快照，不向业务头暴露共享描述块布局。 */
typedef struct
{
    uint16_t small_prod;
    uint16_t small_free;
    uint16_t k1_prod;
    uint16_t k1_free;
    uint32_t alloc_cnt;
    uint32_t free_cnt;
    uint32_t busy_cnt;
} bw_mdm_chan_pool_status_t;

typedef struct
{
    uint8_t initialized;
    uint8_t ready;
    uint8_t voice_ready;
    uint8_t rx_used_mask;
    uint8_t cli_rx_mask;
    mdm_chan_shm_desc_t shm;
    mdm_chan_diag_t diag;
    bw_mdm_chan_pool_status_t pool[2]; /* A2M、M2A；占用位 = prod XOR free。 */
} bw_mdm_chan_status_t;
void bw_mdm_chan_get_status(bw_mdm_chan_status_t *out);
/* 测试接收只占用空闲子通道；关闭时仅移除匹配的 cb/user，不覆盖产品绑定。 */
int bw_mdm_chan_cli_bind(uint8_t chan_id, mdm_chan_rx_cb_t cb, void *user, int enable);
#ifdef __cplusplus
}
#endif
#endif /* BW_MDM_CHAN_INTERNAL_H */
