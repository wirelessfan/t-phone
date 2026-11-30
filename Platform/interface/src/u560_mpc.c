#include "u560_mpc.h"
#include "FreeRTOS.h"
#include "task.h"

static u560_mpc_exchange_t pxTransport;
static u560_mpc_event_t pxEvent;
static void *pvContext;

int u560_mpc_register_transport(u560_mpc_exchange_t exchange)
{
    int result = 0;
    if (exchange == NULL) {
        return U560_MPC_INVALID;
    }
    taskENTER_CRITICAL();
    if (pxTransport && pxTransport != exchange) {
        result = U560_MPC_BUSY;
    } else {
        pxTransport = exchange;
    }
    taskEXIT_CRITICAL();
    return result;
}

int u560_mpc_request(const u560_mpc_request_t *request, void *reply,
                     size_t *reply_size, uint32_t timeout_ms)
{
    if (!request || (request->size && !request->payload) ||
        !reply_size || (*reply_size && !reply)) {
        return U560_MPC_INVALID;
    }
    taskENTER_CRITICAL();
    u560_mpc_exchange_t exchange = pxTransport;
    taskEXIT_CRITICAL();
    if (!exchange) {
        *reply_size = 0;
        return U560_MPC_NOT_READY;
    }
    return exchange(request, reply, reply_size, timeout_ms);
}

void u560_mpc_on_event(u560_mpc_event_t handler, void *context)
{
    taskENTER_CRITICAL();
    pxEvent = handler;
    pvContext = context;
    taskEXIT_CRITICAL();
}

void u560_mpc_deliver_event(const u560_mpc_request_t *event)
{
    taskENTER_CRITICAL();
    u560_mpc_event_t handler = pxEvent;
    void *context = pvContext;
    taskEXIT_CRITICAL();
    if (handler && event && (!event->size || event->payload)) {
        handler(event, context);
    }
}
