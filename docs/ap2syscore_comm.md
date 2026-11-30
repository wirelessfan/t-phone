# U560 AP/SYS Core 消息处理机制

## 目标

`ap2syscore_comm` 是 U560 上 A7(AP) 与 SYS core(CM3) 的公共消息层。它
独占 SYS vserial 通道，向业务模块提供逻辑消息接口。

业务模块不应直接访问 SYS vserial 的控制块、共享 ring buffer、中断
doorbell 或接收 stash。这样可以避免多个业务模块同时读取同一字节流，造成
拆帧边界丢失、消息被错误消费或物理通道细节扩散。

## 分层与接收路径

```mermaid
flowchart LR
    B["业务模块"] -->|"write_msg"| C["ap2syscore_comm"]
    C --> V["SYS vserial"]
    V --> S["SYS core / CM3"]
    S --> V
    V --> I["CPCOMM ISR"]
    I -->|"仅任务通知"| R["ap2syscore_rx_task"]
    R -->|"拆帧和 bitmap 路由"| H["模块回调"]
    H --> Q["模块私有队列或短状态更新"]
```

发送方向由业务模块调用 `ap2syscore_comm_write_msg*()` 完成。公共层负责封装
`bw_m3a7_msg_hdr_t`、原子写入 SYS vserial frame，并唤醒 CM3。

接收方向遵循以下规则：

1. CPCOMM ISR 只使用 `vTaskNotifyGiveFromISR()` 唤醒
   `ap2syscore_rx_task`。
2. ISR 不读取字节流、不维护 stash、不拆帧，也不直接调用业务回调。
3. `ap2syscore_rx_task` 独占读取 SYS vserial RX ring，将分段字节累积到
   公共 stash，校验帧头后得到完整的 `msg_id` 和 payload。
4. RX task 按消息路由表分发到订阅该消息的 client 回调。

这种方式将 ISR 时间限制在常数级，且保证业务模块收到的是完整帧。

## Client ID 与 bitmap 多播

每个使用 AP/SYS 消息层的模块分配一个
`ap2syscore_comm_client_id_t`。当前已定义：

| Client ID | 使用模块 | 关心的消息 |
| --- | --- | --- |
| `AP2SYSCORE_COMM_CLIENT_SLEEP` | 预留 | 无订阅 |
| `AP2SYSCORE_COMM_CLIENT_POWER` | poweroff/runtime power | 充电器、电池、NTC，以及关机充电 ACK |

公共层维护的路由关系为：

```text
route[msg_id] = client_bitmap
```

client 先注册一个短回调，再自行订阅需要的 `msg_id`。当同一个消息被多个
模块订阅时，route bitmap 中会同时置多个 bit，RX task 会依 client ID 的升序
调用相应回调。这是显式多播，不是对所有模块的广播；未订阅模块不会收到该
消息。

分发时会先快照 bitmap 与回调信息，再退出临界区调用业务回调。因此注册或
注销动作不会改变已经开始的一次分发。

`PING/PONG` 由公共层内部处理。`ACK` 可被多个 client 订阅，但每个 client
必须继续检查 `req_type` 和 `seq`，只处理自身发起请求对应的完成消息。

当前实现预留最多 32 个 client ID 和 16 个活动消息路由。新增模块时，应在
`AP2SYSCORE_COMM_CLIENT_MAX` 之前增加一个 client ID。

## 公共接口

```c
int ap2syscore_comm_register_client(ap2syscore_comm_client_id_t client_id,
                                    ap2syscore_comm_rx_handler_t handler,
                                    void *ctx);
int ap2syscore_comm_subscribe(ap2syscore_comm_client_id_t client_id,
                               uint16_t msg_id);
int ap2syscore_comm_unsubscribe(ap2syscore_comm_client_id_t client_id,
                                 uint16_t msg_id);
int ap2syscore_comm_unregister_client(ap2syscore_comm_client_id_t client_id);

int ap2syscore_comm_write_msg(uint16_t msg_id,
                               const void *payload,
                               uint16_t len);
int ap2syscore_comm_write_msg_wait(uint16_t msg_id,
                                    const void *payload,
                                    uint16_t len,
                                    uint32_t timeout_ms);
```

回调固定运行在 `ap2syscore_rx_task` 上。payload 仅在回调执行期间有效；回调
不可阻塞、不可执行耗时业务，也不可调用 `write_msg_wait()`。需要后续处理时，
应复制 payload 或投递到模块自己的队列。

### 暂态通信错误

`s_ready` 表示 SYS vserial 已完成初始化，不表示上一笔 I/O 一定成功。warm wake
等时序下，底层 vserial 可能短暂返回 `-1`；公共层会将本次发送或读取失败返回给
调用方，并丢弃不完整的接收 stash，但不会永久关闭通道。`write_msg_wait()` 会在
超时范围内继续重试，后续非阻塞发送也可自然恢复。`ap2syscore_comm_reinit()`
仍用于 warm wake 后重新检查底层初始化状态并唤醒 RX task。

## poweroff_charge 调用示例

`poweroff_charge` 与 `runtime_power` 业务模式不同，但共用
`pwr_common` 消息处理和状态机，因此使用同一个
`AP2SYSCORE_COMM_CLIENT_POWER`。

### 注册和订阅

在 `pwr_common_register_sys_comm()` 中，power 模块先创建自己的 RX queue，
再注册 client 和订阅所需消息：

```c
rc = ap2syscore_comm_register_client(AP2SYSCORE_COMM_CLIENT_POWER,
                                     prvPwrCommonSysMsgHandler,
                                     state);
if (rc != 0) {
    return rc;
}

ap2syscore_comm_subscribe(AP2SYSCORE_COMM_CLIENT_POWER,
                           BW_M3A7_MSG_CHARGER_STATE);
ap2syscore_comm_subscribe(AP2SYSCORE_COMM_CLIENT_POWER,
                           BW_M3A7_MSG_BATTERY_STATE);
ap2syscore_comm_subscribe(AP2SYSCORE_COMM_CLIENT_POWER,
                           BW_M3A7_MSG_BATTERY_NTC_STATE);
```

在关机充电模式下，模块还订阅 `BW_M3A7_MSG_ACK`；正常启动的 runtime power
不订阅该消息。`SLEEP_CTRL` 是单向请求，CM3 不发送 sleep ACK，避免 ACK
返回路径干扰 AP 进入睡眠。

`prvPwrCommonSysMsgHandler()` 本身只把完整消息复制进
`pwr_common_state_t::rx_queue`。随后 `poweroff_charge_task` 或
`runtime_power_task` 从该队列取消息，再调用 `pwr_common_handle_frame()` 更新
电池、NTC、充电器和充电状态。这样 power 状态始终由 power task 串行拥有，RX
task 不与业务 task 并发读写同一份状态。

### 发送消息

power 模块通过本地 helper 发送逻辑消息：

```c
static int poweroff_charge_send_frame(uint16_t type,
                                      const void *payload,
                                      uint16_t len,
                                      uint32_t timeout_ms)
{
    return ap2syscore_comm_write_msg_wait(type, payload, len, timeout_ms);
}
```

例如 `pwr_common_request_battery()` 发送 `BW_M3A7_MSG_BATTERY_STATE` 请求，
CM3 返回同 ID 的电池状态后，公共 RX task 再按订阅关系将其投递给 power 模块。

## 新增业务模块的步骤

1. 在 `ap2syscore_comm_client_id_t` 中为新模块增加 client ID。
2. 使用 `ap2syscore_comm_register_client()` 注册一个短回调。
3. 仅对实际需要的消息调用 `ap2syscore_comm_subscribe()`。
4. 回调内复制或入队 payload，耗时处理放在模块任务中。
5. 启动失败回滚或模块卸载时调用
   `ap2syscore_comm_unregister_client()`，清除该 client 的所有订阅 bit。

禁止在业务模块中新增第二个 SYS vserial reader。多个 reader 会竞争同一字节流，
使公共 stash 与帧重组失去正确性。
