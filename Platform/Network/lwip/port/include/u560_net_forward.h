#ifndef U560_NET_FORWARD_H
#define U560_NET_FORWARD_H

#include <stdint.h>
#include <string.h>
#include "uni_netbuf.h"

#ifndef U560_NET_FORWARD_QUEUE_LEN
    #define U560_NET_FORWARD_QUEUE_LEN 448U
#endif
#ifndef U560_NET_FORWARD_ACK_RESERVE
    #define U560_NET_FORWARD_ACK_RESERVE 32U
#endif
/* RX producer batch limit. */
#ifndef U560_NET_FORWARD_BATCH_MAX
    #define U560_NET_FORWARD_BATCH_MAX 8U
#endif
/* Retries after the initial enqueue attempt; each retry waits one tick. */
#ifndef U560_NET_FORWARD_RETRY_MAX
    #define U560_NET_FORWARD_RETRY_MAX 4U
#endif
/* Per-packet admission needs only the ACK reserve. */
#ifndef U560_NET_FORWARD_HIGH_WATERMARK
    #define U560_NET_FORWARD_HIGH_WATERMARK \
        (U560_NET_FORWARD_QUEUE_LEN - U560_NET_FORWARD_ACK_RESERVE)
#endif
#ifndef U560_NET_FORWARD_HIGH_BATCH_MAX
    #define U560_NET_FORWARD_HIGH_BATCH_MAX 32U
#endif
#define U560_FORWARD_NONE UINT16_MAX

#if (U560_NET_FORWARD_QUEUE_LEN >= UINT16_MAX) || \
    (U560_NET_FORWARD_ACK_RESERVE == 0) || \
    (U560_NET_FORWARD_ACK_RESERVE >= U560_NET_FORWARD_QUEUE_LEN) || \
    (U560_NET_FORWARD_BATCH_MAX == 0) || (U560_NET_FORWARD_BATCH_MAX > U560_NET_FORWARD_QUEUE_LEN) || \
    (U560_NET_FORWARD_HIGH_WATERMARK == 0) || \
    (U560_NET_FORWARD_HIGH_WATERMARK > U560_NET_FORWARD_QUEUE_LEN - U560_NET_FORWARD_ACK_RESERVE) || \
    (U560_NET_FORWARD_HIGH_BATCH_MAX == 0) || \
    (U560_NET_FORWARD_HIGH_BATCH_MAX > U560_NET_FORWARD_QUEUE_LEN)
    #error "Invalid forward queue configuration"
#endif

typedef struct
{
    uni_netbuf *buffer;
    uint32_t queued_ms;
    uint16_t next;
} u560_forward_node;

typedef struct
{
    u560_forward_node nodes[U560_NET_FORWARD_QUEUE_LEN];
    uint16_t head[2], tail[2], free_head, count, peak;
    uint16_t count_by_class[2], window_peak[2];
    uint32_t rejected[2], pool_drop[2], max_wait_ms;
} u560_forward_queue;

/* Call queue operations under the same short critical section. */
static inline void u560_forward_init(u560_forward_queue *q)
{
    uint16_t i;
    memset(q, 0, sizeof(*q));
    q->head[0] = q->head[1] = U560_FORWARD_NONE;
    q->tail[0] = q->tail[1] = U560_FORWARD_NONE;
    for (i = 0; i < U560_NET_FORWARD_QUEUE_LEN; i++)
    {
        q->nodes[i].next = i + 1U;
    }
    q->nodes[U560_NET_FORWARD_QUEUE_LEN - 1U].next = U560_FORWARD_NONE;
}

static inline int u560_forward_allow(const u560_forward_queue *q, unsigned ack, uint32_t now)
{
    (void)now;
    if (q->count >= U560_NET_FORWARD_QUEUE_LEN) return 0;
    if (ack) return 1;
    if (q->count >= U560_NET_FORWARD_HIGH_WATERMARK) return 0;
    return 1;
}

static inline int u560_forward_push(u560_forward_queue *q, uni_netbuf *nb, unsigned ack, uint32_t now)
{
    uint16_t n = q->free_head;
    if (n == U560_FORWARD_NONE) return 0;
    q->free_head = q->nodes[n].next;
    q->nodes[n].buffer = nb;
    q->nodes[n].queued_ms = now;
    q->nodes[n].next = U560_FORWARD_NONE;
    if (q->tail[ack] == U560_FORWARD_NONE) q->head[ack] = n;
    else q->nodes[q->tail[ack]].next = n;
    q->tail[ack] = n;
    q->count++;
    q->count_by_class[ack]++;
    if (q->count > q->peak) q->peak = q->count;
    if (q->count_by_class[ack] > q->window_peak[ack])
        q->window_peak[ack] = q->count_by_class[ack];
    return 1;
}

static inline uni_netbuf *u560_forward_pop(u560_forward_queue *q, uint32_t now)
{
    /* Drain queued ACKs before data; preserve FIFO within each class. */
    unsigned ack = (q->head[1] != U560_FORWARD_NONE);
    uint16_t n = q->head[ack];
    uint32_t age;
    uni_netbuf *nb;
    if (n == U560_FORWARD_NONE) return NULL;
    nb = q->nodes[n].buffer;
    age = now - q->nodes[n].queued_ms;
    if (age > q->max_wait_ms) q->max_wait_ms = age;
    q->head[ack] = q->nodes[n].next;
    if (q->head[ack] == U560_FORWARD_NONE) q->tail[ack] = U560_FORWARD_NONE;
    q->nodes[n].next = q->free_head;
    q->free_head = n;
    q->count--;
    q->count_by_class[ack]--;
    return nb;
}

static inline uint16_t u560_forward_be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

/* Malformed, fragmented and unsupported packets never gain priority. */
static inline unsigned u560_forward_is_ack(const uint8_t *f, uint32_t len)
{
    uint32_t off = 14U, end, hlen, steps = 0;
    uint16_t type;
    uint8_t proto;
    if (len < 14U) return 0;
    uni_netbuf_cpu_read_range_len(f, 14U);
    type = u560_forward_be16(f + 12);
    if (type == 0x0800U)
    {
        if (len < 34U) return 0;
        uni_netbuf_cpu_read_range_len(f, 34U);
        hlen = (f[14] & 15U) * 4U;
        end = 14U + u560_forward_be16(f + 16);
        if ((f[14] >> 4) != 4U || hlen < 20U || end > len || end < 14U + hlen ||
            (u560_forward_be16(f + 20) & 0x3fffU)) return 0;
        proto = f[23];
        off += hlen;
    }
    else if (type == 0x86ddU)
    {
        if (len < 54U) return 0;
        uni_netbuf_cpu_read_range_len(f, 54U);
        if ((f[14] >> 4) != 6U) return 0;
        end = 54U + u560_forward_be16(f + 18);
        if (end > len) return 0;
        proto = f[20];
        off = 54U;
        while (proto == 0U || proto == 43U || proto == 60U)
        {
            if (++steps > 4U || off + 2U > end) return 0;
            uni_netbuf_cpu_read_range_len(f, off + 2U);
            hlen = ((uint32_t)f[off + 1] + 1U) * 8U;
            proto = f[off];
            if (off + hlen > end) return 0;
            off += hlen;
        }
    }
    else return 0;
    if (proto != 6U || off + 20U > end) return 0;
    uni_netbuf_cpu_read_range_len(f, off + 20U);
    hlen = (f[off + 12] >> 4) * 4U;
    return hlen >= 20U && off + hlen == end &&
           (f[off + 13] & 0x10U) && !(f[off + 13] & 0x2fU);
}

#endif
