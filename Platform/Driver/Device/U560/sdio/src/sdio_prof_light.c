/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : sdio_prof_light.c
Description : Lightweight SDIO transfer profiling.
History:
***************************************************************************/

/**
 * @file sdio_prof_light.c
 * @brief LightEvent v0.3: state machine, irq_save pending publish, stop-settle.
 */
#include "sdio_prof_light.h"

#include "FreeRTOS.h"
#include "core_ca.h"
#include "lwip/memp.h"
#include "lwip/stats.h"
#include "uni_netbuf.h"

#include <string.h>

typedef char sdio_prof_evt_size_chk[(sizeof(sdio_prof_light_evt_t) == 16) ? 1 : -1];
typedef char sdio_prof_depth_pow2_chk[
    ((SDIO_PROF_RING_DEPTH & (SDIO_PROF_RING_DEPTH - 1U)) == 0U) ? 1 : -1];

#define SDIO_PROF_STOP_SPIN_MAX 1000000U
#define SDIO_PROF_RING_ALIGN    64U

#ifndef SDIO_PROF_MEM_SAMPLE_PERIOD_MS
#define SDIO_PROF_MEM_SAMPLE_PERIOD_MS 200U
#endif

#if (SDIO_PROF_MEM_SAMPLE_PERIOD_MS <= 100U)
#error "SDIO_PROF_MEM_SAMPLE_PERIOD_MS must stay above 100 ms"
#endif

static sdio_prof_light_stats_t s_stats;
static sdio_prof_light_evt_t *s_ring;
static void *s_ring_raw;

typedef struct {
    uint32_t t0;
    uint32_t payload_bytes;
    uint32_t bus_bytes;
    uint32_t blkcnt_real;
    uint8_t  flags;
    uint8_t  fn;
    uint32_t valid;
    uint32_t token;
} sdio_prof_pending_t;

static sdio_prof_pending_t s_pending;
static uint32_t s_token_gen;
static volatile uint32_t s_outer_depth;
static uint32_t s_mem_last_sample_t0;
static uint32_t s_heap_peak_used_kb;

static inline uint32_t sdio_prof_cnt_lo(void)
{
    return (uint32_t)__get_CNTPCT();
}

static inline void sdio_prof_cnt_pair(uint32_t *lo, uint32_t *hi)
{
    uint64_t v = __get_CNTPCT();
    *lo = (uint32_t)v;
    *hi = (uint32_t)(v >> 32);
}

uint32_t sdio_prof_light_cntfrq(void)
{
    uint32_t f = __get_CNTFRQ();
    if (f == 0U) {
        f = 26000000U;
    }
    return f;
}

/* Save/restore CPSR.I only (nested-safe, no mode bit thrash). */
static inline uint32_t sdio_prof_irq_save(void)
{
    uint32_t cpsr;
    __asm volatile("mrs %0, CPSR" : "=r"(cpsr) :: "memory");
    __asm volatile("cpsid i" ::: "memory");
    return cpsr;
}

static inline void sdio_prof_irq_restore(uint32_t cpsr)
{
    if ((cpsr & (1U << 7)) == 0U) {
        __asm volatile("cpsie i" ::: "memory");
    } else {
        __asm volatile("cpsid i" ::: "memory");
    }
}

static inline void sdio_prof_add_u64(uint32_t *lo, uint32_t *hi, uint32_t delta)
{
    uint32_t nlo = *lo + delta;
    if (nlo < *lo) {
        (*hi)++;
    }
    *lo = nlo;
}

static void *sdio_prof_aligned_alloc(uint32_t size, uint32_t align, void **raw_out)
{
    uintptr_t raw_addr;
    uintptr_t aligned_addr;
    void *raw;

    if ((raw_out == NULL) || (size == 0U) || (align == 0U) ||
        ((align & (align - 1U)) != 0U)) {
        return NULL;
    }

    raw = pvPortMalloc((size_t)(size + align - 1U));
    if (raw == NULL) {
        *raw_out = NULL;
        return NULL;
    }

    raw_addr = (uintptr_t)raw;
    aligned_addr = (raw_addr + ((uintptr_t)align - 1U)) &
                   ~((uintptr_t)align - 1U);
    *raw_out = raw;
    return (void *)aligned_addr;
}

static int sdio_prof_ring_ensure(void)
{
    void *raw = NULL;
    sdio_prof_light_evt_t *ring;

    if (s_ring != NULL) {
        return 0;
    }

    ring = (sdio_prof_light_evt_t *)sdio_prof_aligned_alloc(
        (uint32_t)(SDIO_PROF_RING_DEPTH * sizeof(sdio_prof_light_evt_t)),
        SDIO_PROF_RING_ALIGN,
        &raw);
    if (ring == NULL) {
        return -1;
    }

    s_ring = ring;
    s_ring_raw = raw;
    return 0;
}

static void sdio_prof_ring_free(void)
{
    void *raw = s_ring_raw;

    s_ring = NULL;
    s_ring_raw = NULL;
    if (raw != NULL) {
        vPortFree(raw);
    }
}

static uint16_t sdio_prof_sat16(uint32_t value)
{
    return (value > 0xFFFFU) ? 0xFFFFU : (uint16_t)value;
}

static uint32_t sdio_prof_bytes_to_kb(uint32_t bytes)
{
    return (bytes + 1023U) / 1024U;
}

static uint32_t sdio_prof_heap_used_kb(void)
{
    size_t free_heap = xPortGetFreeHeapSize();
    size_t used = (free_heap < (size_t)configTOTAL_HEAP_SIZE) ?
                  ((size_t)configTOTAL_HEAP_SIZE - free_heap) : 0U;

    return sdio_prof_bytes_to_kb((uint32_t)used);
}

static void sdio_prof_lwip_pool_used_kb(uint32_t *curr_kb, uint32_t *max_kb)
{
    uint32_t curr = 0U;
    uint32_t max = 0U;

#if LWIP_STATS && MEMP_STATS
    const struct stats_mem *stats = lwip_stats.memp[MEMP_PBUF_POOL];
    const struct memp_desc *pool = memp_pools[MEMP_PBUF_POOL];

    if ((stats != NULL) && (pool != NULL)) {
        uint32_t slot_bytes = (uint32_t)MEMP_SIZE + (uint32_t)pool->size;
        curr = sdio_prof_bytes_to_kb((uint32_t)stats->used * slot_bytes);
        max = sdio_prof_bytes_to_kb((uint32_t)stats->max * slot_bytes);
    }
#endif

    if (curr_kb != NULL) {
        *curr_kb = curr;
    }
    if (max_kb != NULL) {
        *max_kb = max;
    }
}

static uint32_t sdio_prof_netbuf_used_count(const uni_netbuf_pool_stats_snapshot *stats)
{
    if ((stats == NULL) || (stats->total < stats->free_count)) {
        return 0U;
    }
    return stats->total - stats->free_count;
}

static uint32_t sdio_prof_netbuf_peak_count(const uni_netbuf_pool_stats_snapshot *stats)
{
    if ((stats == NULL) || (stats->total < stats->low_watermark)) {
        return sdio_prof_netbuf_used_count(stats);
    }
    return stats->total - stats->low_watermark;
}

static void sdio_prof_netbuf_used_slots(uint32_t *curr_slots, uint32_t *max_slots)
{
    uni_netbuf_pool_stats_snapshot main_stats;
    uni_netbuf_pool_stats_snapshot normal_stats;
    uint32_t main_curr;
    uint32_t main_peak;
    uint32_t normal_curr;
    uint32_t normal_peak;

    memset(&main_stats, 0, sizeof(main_stats));
    memset(&normal_stats, 0, sizeof(normal_stats));
    uni_netbuf_get_pool_stats(&main_stats, &normal_stats);

    main_curr = sdio_prof_netbuf_used_count(&main_stats);
    main_peak = sdio_prof_netbuf_peak_count(&main_stats);
    normal_curr = sdio_prof_netbuf_used_count(&normal_stats);
    normal_peak = sdio_prof_netbuf_peak_count(&normal_stats);

    if (curr_slots != NULL) {
        *curr_slots = main_curr + normal_curr;
    }
    if (max_slots != NULL) {
        *max_slots = main_peak + normal_peak;
    }
}

static void sdio_prof_push_evt_locked(const sdio_prof_light_evt_t *ev)
{
    uint32_t next = s_stats.head + 1U;

    if (s_ring == NULL) {
        return;
    }

    if ((uint32_t)(next - s_stats.tail) > SDIO_PROF_RING_DEPTH) {
        /* True circular buffer: keep recording and evict the oldest event. */
        s_stats.tail = next - SDIO_PROF_RING_DEPTH;
        s_stats.ring_drop++;
    }
    s_ring[s_stats.head & (SDIO_PROF_RING_DEPTH - 1U)] = *ev;
    s_stats.head = next;
}

static uint32_t sdio_prof_mem_period_ticks(void)
{
    uint32_t freq = (s_stats.cntfrq != 0U) ? s_stats.cntfrq : 26000000U;

    return (freq / 1000U) * SDIO_PROF_MEM_SAMPLE_PERIOD_MS;
}

static void sdio_prof_push_mem_evt_locked(uint32_t t0,
                                          uint8_t op,
                                          uint32_t curr_used_kb,
                                          uint32_t max_used_kb)
{
    sdio_prof_light_evt_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.t0 = t0;
    ev.dur = max_used_kb;
    ev.payload_div16 = sdio_prof_sat16(curr_used_kb);
    ev.op = op;
    ev.seq = (uint16_t)s_stats.seq;
    s_stats.seq++;
    sdio_prof_push_evt_locked(&ev);
}

static int sdio_prof_reserve_mem_sample_locked(uint32_t t0, uint32_t force)
{
    if ((s_ring == NULL) || (s_stats.state != SDIO_PL_ST_RUNNING)) {
        return 0;
    }

    if ((force == 0U) &&
        (s_mem_last_sample_t0 != 0U) &&
        ((uint32_t)(t0 - s_mem_last_sample_t0) < sdio_prof_mem_period_ticks())) {
        return 0;
    }

    s_mem_last_sample_t0 = t0;
    return 1;
}

static void sdio_prof_mem_sample_common(uint32_t force)
{
    uint32_t t0;
    uint32_t irq;
    uint32_t heap_curr_kb;
    uint32_t lwip_curr_kb;
    uint32_t lwip_max_kb;
    uint32_t netbuf_curr_slots;
    uint32_t netbuf_max_slots;

    if (s_stats.state != SDIO_PL_ST_RUNNING) {
        return;
    }

    t0 = sdio_prof_cnt_lo();

    irq = sdio_prof_irq_save();
    if (sdio_prof_reserve_mem_sample_locked(t0, force) == 0) {
        sdio_prof_irq_restore(irq);
        return;
    }
    sdio_prof_irq_restore(irq);

    heap_curr_kb = sdio_prof_heap_used_kb();
    sdio_prof_lwip_pool_used_kb(&lwip_curr_kb, &lwip_max_kb);
    sdio_prof_netbuf_used_slots(&netbuf_curr_slots, &netbuf_max_slots);

    irq = sdio_prof_irq_save();
    if ((s_ring == NULL) || (s_stats.state != SDIO_PL_ST_RUNNING)) {
        sdio_prof_irq_restore(irq);
        return;
    }

    if (heap_curr_kb > s_heap_peak_used_kb) {
        s_heap_peak_used_kb = heap_curr_kb;
    }
    sdio_prof_push_mem_evt_locked(t0, SDIO_PL_OP_HEAP, heap_curr_kb, s_heap_peak_used_kb);
    sdio_prof_push_mem_evt_locked(t0, SDIO_PL_OP_LWIP_POOL, lwip_curr_kb, lwip_max_kb);
    sdio_prof_push_mem_evt_locked(t0, SDIO_PL_OP_NETBUF, netbuf_curr_slots, netbuf_max_slots);
    sdio_prof_irq_restore(irq);
}

void sdio_prof_light_mem_sample(void)
{
    sdio_prof_mem_sample_common(0U);
}

void sdio_prof_light_outer_enter(void)
{
    s_outer_depth++;
}

void sdio_prof_light_outer_leave(void)
{
    if (s_outer_depth > 0U) {
        s_outer_depth--;
    }
}

uint32_t sdio_prof_light_outer_active(void)
{
    return (s_outer_depth != 0U) ? 1U : 0U;
}

uint32_t sdio_prof_light_cmd53_begin(uint8_t wr,
                                     uint8_t fn,
                                     uint16_t blkcnt,
                                     uint32_t payload_bytes,
                                     uint32_t bus_bytes,
                                     uint8_t flags)
{
    uint32_t t0;
    uint32_t irq;
    uint32_t token;
    uint8_t f;

    /* Cheap reject without lock when idle/stopped. */
    if (s_stats.state != SDIO_PL_ST_RUNNING) {
        return 0U;
    }

    t0 = sdio_prof_cnt_lo();

    if (bus_bytes == 0U) {
        bus_bytes = (uint32_t)blkcnt * 512U;
    }
    if (payload_bytes == 0U || payload_bytes > bus_bytes) {
        payload_bytes = bus_bytes;
    }
    f = (uint8_t)(flags | (wr ? SDIO_PL_F_WR : SDIO_PL_F_RD));
    if (payload_bytes < bus_bytes) {
        f = (uint8_t)(f | SDIO_PL_F_PAD);
    }

    irq = sdio_prof_irq_save();
    if (s_stats.state != SDIO_PL_ST_RUNNING) {
        sdio_prof_irq_restore(irq);
        return 0U;
    }

    /* Publish pending: fill fields first, valid last. */
    s_pending.t0 = t0;
    s_pending.payload_bytes = payload_bytes;
    s_pending.bus_bytes = bus_bytes;
    s_pending.blkcnt_real = blkcnt;
    s_pending.flags = f;
    s_pending.fn = fn;
    s_token_gen++;
    if (s_token_gen == 0U) {
        s_token_gen = 1U;
    }
    token = s_token_gen;
    s_pending.token = token;
    __asm volatile("dmb" ::: "memory");
    s_pending.valid = 1U;
    sdio_prof_irq_restore(irq);
    return token;
}

void sdio_prof_light_cmd53_end(uint32_t token, uint32_t status)
{
    sdio_prof_pending_t snap;
    sdio_prof_light_evt_t ev;
    uint32_t now;
    uint32_t irq;
    uint32_t pad;
    uint8_t wr;

    if (token == 0U) {
        return;
    }

    now = sdio_prof_cnt_lo();

    irq = sdio_prof_irq_save();
    if ((s_pending.valid == 0U) || (token != s_pending.token)) {
        s_stats.orphan_end++;
        sdio_prof_irq_restore(irq);
        return;
    }
    snap = s_pending;
    s_pending.valid = 0U;

    /* If we were STOPPING and no more pending, mark ready for win_t1 in stop(). */
    memset(&ev, 0, sizeof(ev));
    ev.t0 = snap.t0;
    ev.dur = now - snap.t0;
    {
        uint32_t pdiv = snap.payload_bytes >> 4;
        if (pdiv > 0xFFFFU) {
            pdiv = 0xFFFFU;
        }
        ev.payload_div16 = (uint16_t)pdiv;
    }
    if (snap.blkcnt_real > 255U) {
        ev.blkcnt = 255U;
        snap.flags = (uint8_t)(snap.flags | SDIO_PL_F_BLK_HI);
    } else {
        ev.blkcnt = (uint8_t)snap.blkcnt_real;
    }
    ev.flags = snap.flags;
    if (status != 0U) {
        ev.flags = (uint8_t)(ev.flags | SDIO_PL_F_ERR);
        ev.op = SDIO_PL_OP_CMD53_FAIL;
    } else {
        ev.op = SDIO_PL_OP_CMD53;
    }
    ev.fn = snap.fn;
    ev.seq = (uint16_t)s_stats.seq;
    s_stats.seq++;

    wr = (uint8_t)((snap.flags & SDIO_PL_F_WR) != 0U);
    pad = snap.bus_bytes - snap.payload_bytes;

    if (status == 0U) {
        s_stats.cmd53_ok++;
    } else {
        s_stats.cmd53_fail++;
    }
    s_stats.cmd53_blk_sum += snap.blkcnt_real;
    if ((snap.flags & SDIO_PL_F_SG) != 0U) {
        s_stats.adma_sg++;
    }
    sdio_prof_add_u64(&s_stats.busy_ticks_lo, &s_stats.busy_ticks_hi, ev.dur);

    if (wr != 0U) {
        sdio_prof_add_u64(&s_stats.payload_tx_lo, &s_stats.payload_tx_hi, snap.payload_bytes);
        sdio_prof_add_u64(&s_stats.bus_tx_lo, &s_stats.bus_tx_hi, snap.bus_bytes);
        if (pad != 0U) {
            sdio_prof_add_u64(&s_stats.pad_tx_lo, &s_stats.pad_tx_hi, pad);
        }
    } else {
        sdio_prof_add_u64(&s_stats.payload_rx_lo, &s_stats.payload_rx_hi, snap.payload_bytes);
        sdio_prof_add_u64(&s_stats.bus_rx_lo, &s_stats.bus_rx_hi, snap.bus_bytes);
        if (pad != 0U) {
            sdio_prof_add_u64(&s_stats.pad_rx_lo, &s_stats.pad_rx_hi, pad);
        }
    }

    sdio_prof_push_evt_locked(&ev);
    sdio_prof_irq_restore(irq);
}

void sdio_prof_light_cmd53_fail_early(uint8_t wr,
                                      uint8_t fn,
                                      uint16_t blkcnt,
                                      uint32_t bus_bytes,
                                      uint32_t status)
{
    uint32_t irq;

    (void)wr;
    (void)fn;
    (void)blkcnt;
    (void)bus_bytes;
    (void)status;

    /* Only meaningful while accepting samples / stopping. */
    if ((s_stats.state != SDIO_PL_ST_RUNNING) &&
        (s_stats.state != SDIO_PL_ST_STOPPING)) {
        return;
    }

    irq = sdio_prof_irq_save();
    s_stats.early_fail++;
    s_stats.cmd53_fail++;
    sdio_prof_irq_restore(irq);
}

uint32_t sdio_prof_light_cmd52_begin(void)
{
    uint32_t t0;

    if (s_stats.state != SDIO_PL_ST_RUNNING) {
        return 0U;
    }

    t0 = sdio_prof_cnt_lo();
    return (t0 != 0U) ? t0 : 1U;
}

void sdio_prof_light_cmd52_end(uint32_t token,
                               uint8_t wr,
                               uint8_t fn,
                               uint32_t addr,
                               uint8_t value,
                               uint32_t status,
                               uint8_t flags)
{
    sdio_prof_light_evt_t ev;
    uint32_t now;
    uint32_t irq;

    if (token == 0U) {
        return;
    }

    now = sdio_prof_cnt_lo();

    irq = sdio_prof_irq_save();
    if ((s_stats.state != SDIO_PL_ST_RUNNING) &&
        (s_stats.state != SDIO_PL_ST_STOPPING)) {
        sdio_prof_irq_restore(irq);
        return;
    }

    memset(&ev, 0, sizeof(ev));
    ev.t0 = token;
    ev.dur = now - token;
    ev.payload_div16 = (uint16_t)(addr & 0xFFFFU);
    ev.blkcnt = value;
    ev.flags = (uint8_t)(flags | (wr ? SDIO_PL_F_WR : SDIO_PL_F_RD));
    if (status != 0U) {
        ev.flags = (uint8_t)(ev.flags | SDIO_PL_F_ERR);
        ev.op = SDIO_PL_OP_CMD52_FAIL;
        s_stats.cmd52_fail++;
    } else {
        ev.op = SDIO_PL_OP_CMD52;
    }
    ev.fn = fn;
    ev.seq = (uint16_t)s_stats.seq;
    s_stats.seq++;

    s_stats.cmd52_cnt++;
    sdio_prof_add_u64(&s_stats.busy_ticks_lo, &s_stats.busy_ticks_hi, ev.dur);
    sdio_prof_push_evt_locked(&ev);
    sdio_prof_irq_restore(irq);
}

int sdio_prof_light_start(void)
{
    uint32_t irq;
    uint32_t lo, hi;

    if (sdio_prof_ring_ensure() != 0) {
        return -1;
    }

    irq = sdio_prof_irq_save();
    memset(&s_stats, 0, sizeof(s_stats));
    memset(&s_pending, 0, sizeof(s_pending));
    s_token_gen = 0U;
    s_mem_last_sample_t0 = 0U;
    s_heap_peak_used_kb = 0U;
    s_stats.cntfrq = sdio_prof_light_cntfrq();
    sdio_prof_cnt_pair(&lo, &hi);
    s_stats.win_t0_lo = lo;
    s_stats.win_t0_hi = hi;
    s_stats.state = SDIO_PL_ST_RUNNING;
    sdio_prof_irq_restore(irq);
    sdio_prof_mem_sample_common(1U);
    return 0;
}

void sdio_prof_light_stop(void)
{
    uint32_t irq;
    uint32_t spin;
    uint32_t pending;
    uint32_t lo, hi;

    irq = sdio_prof_irq_save();
    if (s_stats.state == SDIO_PL_ST_IDLE) {
        sdio_prof_irq_restore(irq);
        return;
    }
    if (s_stats.state == SDIO_PL_ST_STOPPED) {
        sdio_prof_irq_restore(irq);
        return;
    }

    /* Stop accepting new BEGINs. */
    if (s_pending.valid != 0U) {
        s_stats.state = SDIO_PL_ST_STOPPING;
    } else {
        s_stats.state = SDIO_PL_ST_STOPPING; /* still settle then stamp t1 */
    }
    sdio_prof_irq_restore(irq);

    /* Bounded wait for in-flight END (task context). */
    for (spin = 0U; spin < SDIO_PROF_STOP_SPIN_MAX; spin++) {
        irq = sdio_prof_irq_save();
        pending = s_pending.valid;
        sdio_prof_irq_restore(irq);
        if (pending == 0U) {
            break;
        }
    }

    irq = sdio_prof_irq_save();
    if (s_pending.valid != 0U) {
        /* Explicit drop: do not leave stale pending for next start. */
        s_pending.valid = 0U;
        s_stats.stop_drop++;
    }
    sdio_prof_cnt_pair(&lo, &hi);
    s_stats.win_t1_lo = lo;
    s_stats.win_t1_hi = hi;
    s_stats.state = SDIO_PL_ST_STOPPED;
    sdio_prof_irq_restore(irq);
}

void sdio_prof_light_reset(void)
{
    uint32_t irq = sdio_prof_irq_save();
    /* Force idle; safe after stop or for emergency clear. */
    memset(&s_stats, 0, sizeof(s_stats));
    memset(&s_pending, 0, sizeof(s_pending));
    s_token_gen = 0U;
    s_mem_last_sample_t0 = 0U;
    s_heap_peak_used_kb = 0U;
    s_stats.state = SDIO_PL_ST_IDLE;
    sdio_prof_irq_restore(irq);
    sdio_prof_ring_free();
}

uint32_t sdio_prof_light_state(void)
{
    return s_stats.state;
}

uint32_t sdio_prof_light_is_running(void)
{
    return (s_stats.state == SDIO_PL_ST_RUNNING) ? 1U : 0U;
}

void sdio_prof_light_snapshot(sdio_prof_light_stats_t *out)
{
    uint32_t irq;

    if (out == NULL) {
        return;
    }
    irq = sdio_prof_irq_save();
    *out = s_stats;
    sdio_prof_irq_restore(irq);
}

void sdio_prof_light_dump_header(sdio_prof_light_dump_header_t *out)
{
    uint32_t irq;
    uint32_t count;

    if (out == NULL) {
        return;
    }

    irq = sdio_prof_irq_save();
    memset(out, 0, sizeof(*out));
    if (s_ring != NULL) {
        count = s_stats.head - s_stats.tail;
        if (count > SDIO_PROF_RING_DEPTH) {
            count = SDIO_PROF_RING_DEPTH;
        }
    } else {
        count = 0U;
    }
    out->magic = SDIO_PROF_LIGHT_DUMP_MAGIC;
    out->version = SDIO_PROF_LIGHT_DUMP_VERSION;
    out->header_len = (uint16_t)sizeof(*out);
    out->event_size = (uint16_t)sizeof(sdio_prof_light_evt_t);
    out->stats_size = (uint16_t)sizeof(sdio_prof_light_stats_t);
    out->ring_depth = (s_ring != NULL) ? SDIO_PROF_RING_DEPTH : 0U;
    out->seq_first = s_stats.tail;
    out->event_count = count;
    out->total_events = s_stats.seq;
    out->stats = s_stats;
    sdio_prof_irq_restore(irq);
}

uint32_t sdio_prof_light_copy_events(uint32_t event_index,
                                     sdio_prof_light_evt_t *out,
                                     uint32_t max_n)
{
    uint32_t irq;
    uint32_t count;
    uint32_t n = 0U;
    uint32_t first;

    if ((out == NULL) || (max_n == 0U)) {
        return 0U;
    }

    irq = sdio_prof_irq_save();
    if (s_ring == NULL) {
        sdio_prof_irq_restore(irq);
        return 0U;
    }
    if ((s_stats.state != SDIO_PL_ST_STOPPED) && (s_stats.state != SDIO_PL_ST_IDLE)) {
        sdio_prof_irq_restore(irq);
        return 0U;
    }

    count = s_stats.head - s_stats.tail;
    if (count > SDIO_PROF_RING_DEPTH) {
        count = SDIO_PROF_RING_DEPTH;
    }
    if (event_index >= count) {
        sdio_prof_irq_restore(irq);
        return 0U;
    }
    if (max_n > (count - event_index)) {
        max_n = count - event_index;
    }

    first = s_stats.tail + event_index;
    while (n < max_n) {
        out[n] = s_ring[(first + n) & (SDIO_PROF_RING_DEPTH - 1U)];
        n++;
    }
    sdio_prof_irq_restore(irq);
    return n;
}

uint32_t sdio_prof_light_drain(sdio_prof_light_evt_t *out, uint32_t max_n)
{
    uint32_t irq;
    uint32_t n = 0U;

    if ((out == NULL) || (max_n == 0U)) {
        return 0U;
    }

    irq = sdio_prof_irq_save();
    if (s_ring == NULL) {
        sdio_prof_irq_restore(irq);
        return 0U;
    }
    if ((s_stats.state != SDIO_PL_ST_STOPPED) && (s_stats.state != SDIO_PL_ST_IDLE)) {
        sdio_prof_irq_restore(irq);
        return 0xFFFFFFFFu;
    }

    while ((n < max_n) && (s_stats.tail != s_stats.head)) {
        out[n] = s_ring[s_stats.tail & (SDIO_PROF_RING_DEPTH - 1U)];
        s_stats.tail++;
        n++;
    }
    sdio_prof_irq_restore(irq);
    return n;
}
