/***************************************************************************
File name   : u560_cp_rx.c
Description : Shared AP CP ingress worker for modem control, voice and network RX.
***************************************************************************/
#include "u560_cp_rx.h"
#include "task.h"
#include "semphr.h"
#include <stdint.h>

#define U560_CP_RX_STACK_WORDS 1024u
#define U560_CP_RX_PRIORITY    (configMAX_PRIORITIES - 3u)
_Static_assert(configMAX_PRIORITIES > 3u, "CP RX priority must fit the scheduler");

typedef struct
{
    u560_cp_rx_poll_t poll;
    void *ctx;
} u560_cp_rx_slot_t;

static u560_cp_rx_slot_t s_clients[U560_CP_RX_CLIENT_COUNT];
static SemaphoreHandle_t s_dispatch_lock;
static TaskHandle_t s_cp_rx_task;

static void prvCpRxTask(void *arg)
{
    (void)arg;
    for (;;)
    {
        unsigned work = 0u;
        TickType_t wait_ticks = portMAX_DELAY;
        uint32_t events;
        (void)xSemaphoreTake(s_dispatch_lock, portMAX_DELAY);
        /* 固定顺序：控制/语音先于每批网络包。持锁使注销可等待回调退出。 */
        if (s_clients[U560_CP_RX_CONTROL].poll != NULL)
        {
            work |= s_clients[U560_CP_RX_CONTROL].poll(s_clients[U560_CP_RX_CONTROL].ctx);
            wait_ticks = pdMS_TO_TICKS(200u);
        }
        if (s_clients[U560_CP_RX_NETWORK].poll != NULL)
        {
            work |= s_clients[U560_CP_RX_NETWORK].poll(s_clients[U560_CP_RX_NETWORK].ctx);
            wait_ticks = pdMS_TO_TICKS(100u); /* 沿用网络漏通知补扫周期。 */
        }
        (void)xSemaphoreGive(s_dispatch_lock);
        if ((work & U560_CP_RX_YIELD) != 0u)
        {
            vTaskDelay(1u);
        }
        else if ((work & U560_CP_RX_MORE) == 0u)
        {
            (void)xTaskNotifyWait(0u, UINT32_MAX, &events, wait_ticks);
        }
    }
}

void u560_cp_rx_wake(void)
{
    if (s_cp_rx_task != NULL) (void)xTaskNotify(s_cp_rx_task, 1u, eSetBits);
}

BaseType_t u560_cp_rx_wake_from_isr(void)
{
    BaseType_t woken = pdFALSE;
    if (s_cp_rx_task != NULL) (void)xTaskNotifyFromISR(s_cp_rx_task, 1u, eSetBits, &woken);
    return woken;
}

unsigned u560_cp_rx_service_control(void)
{
    /* 网络回调已经持有分发锁；这里不能再次取锁。 */
    if (xTaskGetCurrentTaskHandle() == s_cp_rx_task &&
        s_clients[U560_CP_RX_CONTROL].poll != NULL)
    {
        return s_clients[U560_CP_RX_CONTROL].poll(s_clients[U560_CP_RX_CONTROL].ctx);
    }
    return 0u;
}

int u560_cp_rx_register(u560_cp_rx_client_t client, u560_cp_rx_poll_t poll, void *ctx)
{
    if ((unsigned)client >= U560_CP_RX_CLIENT_COUNT || poll == NULL) return -1;
    if (s_dispatch_lock == NULL)
    {
        SemaphoreHandle_t created = xSemaphoreCreateMutex();
        if (created == NULL) return -1;
        taskENTER_CRITICAL();
        if (s_dispatch_lock == NULL) { s_dispatch_lock = created; created = NULL; }
        taskEXIT_CRITICAL();
        if (created != NULL) vSemaphoreDelete(created);
    }
    (void)xSemaphoreTake(s_dispatch_lock, portMAX_DELAY);
    if (s_clients[client].poll != NULL &&
        (s_clients[client].poll != poll || s_clients[client].ctx != ctx))
    {
        (void)xSemaphoreGive(s_dispatch_lock);
        return -1;
    }
    s_clients[client].poll = poll;
    s_clients[client].ctx = ctx;
    if (s_cp_rx_task == NULL &&
        xTaskCreate(prvCpRxTask, "cp_rx", U560_CP_RX_STACK_WORDS, NULL,
                    U560_CP_RX_PRIORITY, &s_cp_rx_task) != pdPASS)
    {
        s_clients[client].poll = NULL;
        s_clients[client].ctx = NULL;
        (void)xSemaphoreGive(s_dispatch_lock);
        return -1;
    }
    (void)xSemaphoreGive(s_dispatch_lock);
    u560_cp_rx_wake();
    return 0;
}

void u560_cp_rx_unregister(u560_cp_rx_client_t client, void *ctx)
{
    if ((unsigned)client >= U560_CP_RX_CLIENT_COUNT || s_dispatch_lock == NULL) return;
    (void)xSemaphoreTake(s_dispatch_lock, portMAX_DELAY);
    if (s_clients[client].ctx == ctx)
    {
        s_clients[client].poll = NULL;
        s_clients[client].ctx = NULL;
    }
    (void)xSemaphoreGive(s_dispatch_lock);
    /* 共用任务独立于网卡生命周期；没有用户时无限期阻塞。 */
    u560_cp_rx_wake();
}
