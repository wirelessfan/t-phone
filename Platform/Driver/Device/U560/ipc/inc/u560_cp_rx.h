/* AP 共用 CP 接收分发器。控制/语音优先，网络只做有限批量搬运。 */
#ifndef U560_CP_RX_H
#define U560_CP_RX_H
#include "FreeRTOS.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    U560_CP_RX_CONTROL = 0,
    U560_CP_RX_NETWORK,
    U560_CP_RX_CLIENT_COUNT
} u560_cp_rx_client_t;

#define U560_CP_RX_MORE  (1u << 0) /* 本轮尚有数据，继续下一轮。 */
#define U560_CP_RX_YIELD (1u << 1) /* 网络资源紧张，让缓冲所有者运行一 tick。 */
typedef unsigned (*u560_cp_rx_poll_t)(void *ctx);

/* 初始化/退出任务调用，不能在 poll 回调中注册或注销。
 * 首个用户创建唯一 cp_rx（4KB 栈，优先级 configMAX_PRIORITIES-3）。
 * 回调只做有界搬运和非阻塞投递；返回 MORE/YIELD 位或零。
 */
int u560_cp_rx_register(u560_cp_rx_client_t client, u560_cp_rx_poll_t poll, void *ctx);
/* 等待该用户当前的 poll 完成后注销，返回后调用方才可释放 ctx。 */
void u560_cp_rx_unregister(u560_cp_rx_client_t client, void *ctx);
void u560_cp_rx_wake(void);
/* ISR 只发布通知，返回是否需要调度；外围中断统一执行 yield。 */
BaseType_t u560_cp_rx_wake_from_isr(void);
/* 仅供 cp_rx 内网络重试路径调用，在让出 CPU 前补处理控制/语音。 */
unsigned u560_cp_rx_service_control(void);
#ifdef __cplusplus
}
#endif
#endif /* U560_CP_RX_H */
