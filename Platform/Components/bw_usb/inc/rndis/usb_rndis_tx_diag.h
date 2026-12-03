/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_rndis_tx_diag.h
Description : RNDIS transmit diagnostics.
History:
***************************************************************************/

#ifndef USB_RNDIS_TX_DIAG_H
#define USB_RNDIS_TX_DIAG_H

#include <stdint.h>

#ifndef U560_NET_PATH_DIAG_ENABLE
#define U560_NET_PATH_DIAG_ENABLE 0
#endif

typedef struct {
    uint32_t miss_queued, miss_filling, miss_empty, miss_blocked;
    uint32_t gap_count, dma_count, build_count;
    uint64_t gap_ticks, gap_max_ticks;
    uint64_t dma_ticks, dma_max_ticks;
    uint64_t build_ticks, build_max_ticks;
} usb_rndis_tx_diag_stats;

#if U560_NET_PATH_DIAG_ENABLE
/* All calls are under the existing pipeline IRQ-safe lock. Build duration is
 * elapsed wall time (including preemption), not exclusive memcpy CPU time. */
typedef struct {
    usb_rndis_tx_diag_stats stats;
    uint64_t completed_at, submitted_at;
    uint32_t epoch;
    uint8_t gap_open, dma_open;
} usb_rndis_tx_diag;

static inline void usb_rndis_tx_diag_cancel(usb_rndis_tx_diag *d)
{
    d->gap_open = d->dma_open = 0U;
}

static inline void usb_rndis_tx_diag_submit(usb_rndis_tx_diag *d, uint64_t now,
                                           uint32_t epoch)
{
    if (d->gap_open && d->epoch == epoch) {
        uint64_t elapsed = now - d->completed_at;
        d->stats.gap_count++;
        d->stats.gap_ticks += elapsed;
        if (elapsed > d->stats.gap_max_ticks) d->stats.gap_max_ticks = elapsed;
    }
    d->gap_open = 0U;
    d->dma_open = 1U;
    d->submitted_at = now;
    d->epoch = epoch;
}

static inline void usb_rndis_tx_diag_complete(usb_rndis_tx_diag *d, uint64_t now,
    uint32_t epoch, unsigned ready, int blocked, unsigned queued, unsigned filling)
{
    if (d->dma_open && d->epoch == epoch && !blocked) {
        uint64_t elapsed = now - d->submitted_at;
        d->stats.dma_count++;
        d->stats.dma_ticks += elapsed;
        if (elapsed > d->stats.dma_max_ticks) d->stats.dma_max_ticks = elapsed;
    }
    d->dma_open = 0U;
    if (!ready) {
        if (blocked) d->stats.miss_blocked++;
        else if (queued) d->stats.miss_queued++;
        else if (filling) d->stats.miss_filling++;
        else d->stats.miss_empty++;
    }
    d->gap_open = !blocked;
    d->completed_at = now;
    d->epoch = epoch;
}

static inline void usb_rndis_tx_diag_build(usb_rndis_tx_diag *d, uint64_t elapsed)
{
    d->stats.build_count++;
    d->stats.build_ticks += elapsed;
    if (elapsed > d->stats.build_max_ticks) d->stats.build_max_ticks = elapsed;
}
#endif
#endif
