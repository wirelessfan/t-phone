#ifndef U560_MPC_H
#define U560_MPC_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Modem Port Layer Component (MPC). AP-local views. The transport owns wire encoding and shared memory. */
typedef struct {
    uint16_t service;
    uint16_t message;
    const void *payload;
    size_t size;
} u560_mpc_request_t;
typedef int (*u560_mpc_exchange_t)(const u560_mpc_request_t *, void *reply,
                                  size_t *reply_size, uint32_t timeout_ms);
typedef void (*u560_mpc_event_t)(const u560_mpc_request_t *, void *context);
enum { U560_MPC_INVALID = -1, U560_MPC_NOT_READY = -2, U560_MPC_BUSY = -3 };
int u560_mpc_register_transport(u560_mpc_exchange_t exchange);
int u560_mpc_request(const u560_mpc_request_t *request, void *reply,
                     size_t *reply_size, uint32_t timeout_ms);
void u560_mpc_on_event(u560_mpc_event_t handler, void *context);
/* Delivered in task context. Event payload is borrowed until return. */
void u560_mpc_deliver_event(const u560_mpc_request_t *event);
#ifdef __cplusplus
}
#endif
#endif
