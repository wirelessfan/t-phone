# 上层TAF参考绑定

底层启动仅调用 `bw_mdm_chan_init`。`U560_MDM_CHAN_TAF_REFERENCE` 默认OFF；仅ON时启动 `bwCmiInit()`，注册现有CMI回调，配合CP可选参考适配联调。应用也可自行注册所需子通道并替换这份参考。

本提交的CMI修改只收紧12B头/实际载荷长度匹配，拒绝超出CP USHORT事件号的msg_id；不改变通道核心、不自动启用TAF。

CP方案位于 `u380-usblog/examples/mdm_chan_taf/`，有独立的 `CONFIG_MDM_CHAN_TAF_REFERENCE=OFF` 默认开关。示例响应函数与原Cmi_SendMsgToAp分开，由业务同事确定真正替换位置、并发关联、所有权、失败恢复及主动上报策略。
