#ifndef LWIP_PING_H
#define LWIP_PING_H

#include <stdint.h>

#include "lwip/ip_addr.h"

struct netif;

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t count;
    uint32_t timeout_ms;
    uint32_t interval_ms;
    uint16_t payload_size;
    const struct netif *bind_netif;
} lwip_ping_options_t;

typedef struct {
    uint32_t transmitted;
    uint32_t received;
} lwip_ping_stats_t;

typedef void (*lwip_ping_emit_fn)(void *ctx, const char *text);

void lwip_ping_options_init(lwip_ping_options_t *options);
int lwip_ping_run(const ip_addr_t *target,
                  const lwip_ping_options_t *options,
                  lwip_ping_emit_fn emit,
                  void *emit_ctx,
                  lwip_ping_stats_t *stats);
int lwip_ping_run_ipv4_string(const char *target,
                              const lwip_ping_options_t *options,
                              lwip_ping_emit_fn emit,
                              void *emit_ctx,
                              lwip_ping_stats_t *stats);

#ifdef __cplusplus
}
#endif

#endif /* LWIP_PING_H */
