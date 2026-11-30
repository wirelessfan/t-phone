#ifndef U560_CLIENT_TRAFFIC_H
#define U560_CLIENT_TRAFFIC_H

#include <stdint.h>

#define U560_CLIENT_TRAFFIC_MAX       34U
#define U560_CLIENT_LIMIT_MAX         17U
#define U560_CLIENT_RATE_MAX_KBPS     24414U /* 200 Mbps maximum */
#define U560_CLIENT_RATE_UNLIMITED    UINT32_MAX
#define U560_CLIENT_UP               0U
#define U560_CLIENT_DOWN             1U

/* Rule count and the short-lived WebUI statistics flag. */
extern volatile uint32_t u560_client_traffic_active;
void u560_client_traffic_watch(void);

typedef struct
{
    uint8_t mac[6];
    uint32_t limit_kbps[2];
    uint64_t bytes[2];
} u560_client_traffic_snapshot_t;

typedef struct
{
    uint32_t generation;
    uint32_t length;
    uint8_t slot;
    uint8_t direction;
    uint8_t collect;
    uint8_t refund;
} u560_client_traffic_ticket_t;

int u560_client_traffic_configure(const uint8_t mac[6], const uint32_t rates[2],
                                  u560_client_traffic_snapshot_t *previous);
/* Reserve tokens before forwarding; finish once, including on TX failure. */
int u560_client_traffic_begin(const uint8_t mac[6], uint8_t direction, uint32_t length,
                              u560_client_traffic_ticket_t *ticket);
void u560_client_traffic_complete(u560_client_traffic_ticket_t *ticket, int sent);
static inline void u560_client_traffic_finish(u560_client_traffic_ticket_t *ticket, int sent)
{
    if ((ticket != 0) && (ticket->generation != 0U))
    {
        if (sent ? ticket->collect : ticket->refund) u560_client_traffic_complete(ticket, sent);
        else ticket->generation = 0U;
    }
}

struct netif;
int u560_client_traffic_ip_begin(struct netif *input, struct netif *output,
                                 const void *source, const void *destination,
                                 uint32_t length, int ipv6, u560_client_traffic_ticket_t *ticket);
/* Evaluate output first, even when accounting is bypassed. */
#define u560_client_traffic_output_done(ticket, p, output) do { \
    int traffic_result = (output); \
    if ((ticket)->generation != 0U) \
        u560_client_traffic_finish((ticket), traffic_result == ERR_OK && \
            ((ticket)->direction != U560_CLIENT_UP || ((p)->flags & PBUF_FLAG_VI_TX_SENT))); \
} while (0)
#endif
