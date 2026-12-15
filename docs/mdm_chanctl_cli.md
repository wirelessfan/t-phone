# mdm_chanctl 调试命令

AP 控制面开启时注册到现有 CLI，不创建调试任务。串口 CLI 与 AP Diag CLI 使用相同命令。

```text
mdm_chanctl
mdm_chanctl status
mdm_chanctl pool
mdm_chanctl send 3 ping
mdm_chanctl send 3 hello CP
mdm_chanctl sendhex 3 01 02 A5 FF
mdm_chanctl rx
mdm_chanctl clear
```

- `status`：AP init/ready/voice、AP/CP magic、协议版本、能力位、cp_ready、共享区地址，以及通道核心的总发送/接收/错误/握手/重同步/Assert/门铃失败计数。
- `pool`：单独查看 AP→CP、CP→AP 两个方向的 small/k1 分配位图、释放位图、占用位图、占用槽位数，以及 alloc/free/busy 计数；`status` 同时显示这些信息。
- `send`：按 chan_id 发送文本，正文包含其后的空格；不自动追加 CRLF 或 CMI/IMS 业务头。
- `sendhex`：发送原始十六进制字节，可连续或空格分隔；非法字符或奇数位会整包拒绝。省略正文可发送零长消息。
- `listen`：`send` / `sendhex` 发往通道 3（`MDM_CHAN_ID_DIAG`）且该通道空闲时会自动绑定 CLI 捕包回调，常规测试 `ch3` `ping` 无需先执行 `listen 3 on`。`mdm_chanctl listen <0..3> on|off` 仍保留用于绑定其它空闲通道（`0..2`）或手动解绑，记录接收次数、总字节、最近长度/flags 和最多 32B 十六进制预览；产品已绑定的通道返回 busy，开启/关闭均不覆盖产品回调，且调试接收不会自动回显。
- `rx`：显示每个通道的绑定归属（free/app/cli）及 CLI 测试收发统计。`total` 是通道核心累计统计，`cli_*` 只统计 CLI 测试流量。
- `clear`：仅清零 CLI 测试统计，不清除核心累计统计、业务绑定或共享池。

通道 3 固定为 `MDM_CHAN_ID_DIAG`（mdm_chandiag），用于消息交互和诊断控制命令，后续可扩展共享池申请/释放测试。更新 CP 后，默认对精确 4B 文本 `ping` 回复 4B `pong`（均无 NUL/CRLF），其余载荷丢弃；执行 `mdm_chanctl send 3 ping` 后直接运行 `mdm_chanctl rx` 即可看到 `cli_rx` 递增、`last=4`、预览 `70 6F 6E 67`（无需先执行 `listen 3 on`）。CP 注册真实回调后由真实回调处理，不再自动应答；ch3 传 NULL 恢复默认诊断处理。AP 的 send 返回 submitted 仅表示本端已经提交。当前 CLI 输入上限沿用 96 个字符，长消息应由业务接口发送（最大 2048B）；CLI 不改变全局输入缓冲大小。

接收回调在共用 cp_rx 上只做有界复制，查询输出发生在 CLI 任务中。上层业务仍须复制 payload 后非阻塞投递其自己的任务。

共享池使用翻转位图，实际占用是 `used = prod XOR free`；释放后 prod/free 可以同时非零，不能直接把 prod 当成占用。每个方向有 10 个 192B small 槽和 6 个 1024B k1 槽：256B 优先占两个 small 槽（384B），没有连续 small 槽时回落到一个 k1 槽；1500B 占两个连续 k1 槽（2048B）。

`alloc` 统计成功分配的消息次数，`free` 统计对端消费释放的消息次数，均不是槽位数。未提交的申请由 `cancel` 恢复分配位图，不增加 free，因此 alloc-free 不能直接作为泄漏数量；应在停止收发后检查两个方向的 used 均为 0。查询只失效 CP 所写的 cache line，不修改池、不失效 AP 自己的分配/释放数据；运行中输出是瞬时快照。
