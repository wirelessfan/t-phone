/* AP 业务接口：控制消息与语音，不暴露共享池、解析器或平台钩子。 */
#ifndef BW_MDM_CHAN_H
#define BW_MDM_CHAN_H
#include "mdm_chan.h"
#include "mdm_voice.h"
#ifdef __cplusplus
extern "C" {
#endif

/* 控制/语音回调均在共用 cp_rx 分发任务中执行，只做复制和非阻塞上层投递。
 * 业务处理、编解码和播放留在业务任务；hdr/payload 只在本次回调期间有效。
 */
typedef void (*bw_mdm_voice_rx_cb_t)(const mdm_voice_hdr_t *hdr, const void *payload, void *user);

/** 查询静态握手是否完成；未就绪时 alloc/send 返回 ERR_STATE。 */
int bw_mdm_chan_is_ready(void);
/** 注册子通道回调，由统一分发任务调用；可重入发送，异步投递须复制 data，禁止阻塞。 */
int bw_mdm_chan_register_ch(uint8_t chan_id, mdm_chan_rx_cb_t cb, void *user);
/** 拷贝并发送控制消息，len 最大 2048B；返回 OK 表示已提交。 */
int bw_mdm_chan_send_ch(uint8_t chan_id, const void *data, uint16_t len, uint32_t flags);
/** 申请零拷贝缓冲区。填写后提交，不发送时必须 cancel；不得修改 desc 字段。 */
int bw_mdm_chan_alloc(uint16_t len, mdmctrl_pool_desc_t *desc, void **buf_out);
/** 提交到指定子通道。成功后不得访问 buf 或重用令牌；AUX 发送失败由通道回滚槽位。 */
int bw_mdm_chan_send_desc_ch(uint8_t chan_id, const mdmctrl_pool_desc_t *desc);
/** 归还尚未提交的缓冲区，成功后 buf/desc 失效。 */
int bw_mdm_chan_cancel(const mdmctrl_pool_desc_t *desc);

/* 默认 CMI 子通道的便捷接口，所有权规则与上述带 chan_id 接口一致。 */
int bw_mdm_chan_register_rx(mdm_chan_rx_cb_t cb, void *user);
int bw_mdm_chan_send(const void *data, uint16_t len, uint32_t flags);
int bw_mdm_chan_send_desc(const mdmctrl_pool_desc_t *desc);
/** 读取本端收发/握手诊断快照；out 需指向有效存储。 */
void bw_mdm_chan_get_diag(mdm_chan_diag_t *out);

int bw_mdm_voice_is_ready(void);
/** 仅限单生产者任务发送上行语音，payload 长度由 hdr 指定，最大 112B。
 * 帧入环后即返回 OK；门铃失败记入 voice_bell_err，待后续门铃或业务恢复处理，不能重传令牌。 */
int bw_mdm_voice_send_ul(const mdm_voice_hdr_t *hdr, const void *payload);
/** 注册下行语音回调，与控制消息共用 AP 分发任务；复制后非阻塞投递业务队列。 */
int bw_mdm_voice_register_dl(bw_mdm_voice_rx_cb_t cb, void *user);
/** 提交下行 flush 请求，由统一分发任务执行；返回 OK 表示请求已受理。 */
int bw_mdm_voice_flush_dl(void);
#ifdef __cplusplus
}
#endif
#endif /* BW_MDM_CHAN_H */
