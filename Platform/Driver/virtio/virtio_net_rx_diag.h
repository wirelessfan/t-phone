/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : virtio_net_rx_diag.h
Description : Virtio network receive diagnostics.
History:
***************************************************************************/

#ifndef VIRTIO_NET_RX_DIAG_H
#define VIRTIO_NET_RX_DIAG_H

#include <stdint.h>
#ifndef U560_NET_PATH_DIAG_ENABLE
#define U560_NET_PATH_DIAG_ENABLE 0
#endif

typedef struct {
    uint32_t counter_hz, take_calls, empty, pending_peak, pending_ge8;
    uint32_t posted_min, posted_zero;
    uint32_t irq_samples, irq_no_rx, irq_over_50us, irq_over_200us;
    uint64_t irq_ticks, irq_max_ticks;
} virtio_net_rx_diag_stats;

#if U560_NET_PATH_DIAG_ENABLE
typedef struct {
    virtio_net_rx_diag_stats stats;
    uint64_t first_irq_at;
    uint8_t irq_pending;
} virtio_net_rx_diag;

/* Caller holds the existing virtqueue IRQ lock; keep the first coalesced IRQ.
 * VRING IRQs also cover TX reclaim, so a poll with no RX is counted separately. */
static inline void virtio_net_rx_diag_irq(virtio_net_rx_diag *d, uint64_t now)
{
    if (!d->irq_pending) {
        d->irq_pending = 1U;
        d->first_irq_at = now;
    }
}

/* A VRING IRQ whose used ring holds no unconsumed RX is a TX-reclaim-only
 * event: it must not anchor the IRQ->take latency window, otherwise the
 * measurement would include the idle gap up to the next RX-carrying IRQ.
 * Called by the IRQ handler after the RX-pending check fails. */
static inline void virtio_net_rx_diag_irq_skip(virtio_net_rx_diag *d)
{
    d->irq_pending = 0U;
}

static inline void virtio_net_rx_diag_take(virtio_net_rx_diag *d, uint64_t now,
    unsigned pending, unsigned posted, int has_buffer)
{
    d->stats.take_calls++;
    if (posted < d->stats.posted_min) d->stats.posted_min = posted;
    if (!posted) d->stats.posted_zero++;
    if (!pending) d->stats.empty++;
    if (has_buffer) {
        if (pending > d->stats.pending_peak) d->stats.pending_peak = pending;
        if (pending >= 8U) d->stats.pending_ge8++;
    }
    if (d->irq_pending) {
        if (has_buffer) {
            uint64_t elapsed = now - d->first_irq_at;
            d->stats.irq_samples++;
            d->stats.irq_ticks += elapsed;
            if (elapsed > d->stats.irq_max_ticks) d->stats.irq_max_ticks = elapsed;
            if (elapsed > d->stats.counter_hz / 20000U) d->stats.irq_over_50us++;
            if (elapsed > d->stats.counter_hz / 5000U) d->stats.irq_over_200us++;
        } else d->stats.irq_no_rx++;
        d->irq_pending = 0U;
    }
}
#endif
#endif
