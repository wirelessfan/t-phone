# AP 共用 CP 接收任务

`cp_rx` 原来是 `virtio_netif_input_task`，负责从 CP 的 virtio-net RX 队列取包、补充缓冲、识别 ACK 优先级，然后入队 `net_forward`。它不负责通用 IPI 业务分发；NAT、lwIP/RNDIS 转发在后续任务执行。

当前将该入口抽到 `u560_cp_rx.c`，控制通道与网卡各注册一个接收用户，共用唯一 `cp_rx`，优先级 `configMAX_PRIORITIES - 3`（当前 13）、栈 1024 个 StackType_t（4KB）。AP 的 mdm_chan 不再创建独立任务。

```mermaid
flowchart LR
    AUX[AUX IRQ] --> RX[cp_rx / priority 13]
    AMP[amp_ctrl / voice bell] --> RX
    NET[virtio-net IRQ] --> RX
    RX -->|control and voice first| BIZ[copy and enqueue to application tasks]
    RX -->|up to 8 network packets per batch| FWD[net_forward / priority 10]
    FWD --> STACK[lwIP / RNDIS]
```

控制/语音先于每批网络包处理；网络入队拥塞需要 1 tick 重试前也补处理控制/语音。保留现有网络批量、ACK 资源保留和重试次数，不把协议处理、编解码或播放放入 cp_rx。回调中的共享池和语音指针只在本次调用有效，异步业务必须复制并非阻塞投递。

AUX IRQ、AMP 回调、网络 IRQ 和语音 flush 均通知同一 cp_rx，任务通知使用置位合并事件。没有用户时无限期阻塞；有网卡时沿用 100ms 漏通知补扫，仅控制用户时沿用 200ms 补扫。启动握手另按 200ms 限频，避免网络流量放大握手门铃。

握手前保留旧 CP 的 cp_monitor AUX 监听；新协议就绪后才切换为 mdm_chan 解帧并向 cp_monitor 转交旧 Assert。网卡退出先停止网络用户，等待当前回调结束，再回收队列和上下文；共用任务仍可服务控制用户。仅启用控制面、关闭蜂窝网卡时，也由控制用户创建同一个 cp_rx。

原来 cp_rx、mdm_chan_rx、mdm_voice_rx 三条接收任务各占 4KB 栈，现共用一条 4KB 栈，节省 8KB 栈和两个 TCB；增加一个平台分发互斥锁以保障注销与回调的生命周期。amp_ctrl、net_forward、cp_monitor 和 AT broker 保留各自职责。

后续需实机验证网络压力下控制/语音时延、网卡关闭/重建及任务栈余量。
