/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : sdio_prof_light.h
Description : Lightweight SDIO transfer profiling.
History:
***************************************************************************/

/**
 * @file sdio_prof_light.h
 * @brief SDIO WiFi LightEvent profile (v0.3 state machine, pull-only).
 *
 * See docs/sdio_wifi_profile_light_design.md
 */
#ifndef U560_SDIO_PROF_LIGHT_H
#define U560_SDIO_PROF_LIGHT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef CONFIG_SDIO_PROFILE_NONE
#define CONFIG_SDIO_PROFILE_NONE  0
#define CONFIG_SDIO_PROFILE_FULL  1
#define CONFIG_SDIO_PROFILE_LIGHT 2
#endif

#ifndef CONFIG_SDIO_PROFILE
#define CONFIG_SDIO_PROFILE CONFIG_SDIO_PROFILE_NONE
#endif

#define SDIO_PL_F_WR      (1U << 0)
#define SDIO_PL_F_RD      (1U << 1)
#define SDIO_PL_F_ADMA    (1U << 2)
#define SDIO_PL_F_PAD     (1U << 3)
#define SDIO_PL_F_ERR     (1U << 4)
#define SDIO_PL_F_SG      (1U << 5)
#define SDIO_PL_F_BLK_HI  (1U << 6)
#define SDIO_PL_F_FLOWCTRL (1U << 7)

#define SDIO_PL_OP_CMD53      1U
#define SDIO_PL_OP_CMD53_FAIL 2U
#define SDIO_PL_OP_CMD52      3U
#define SDIO_PL_OP_CMD52_FAIL 4U
#define SDIO_PL_OP_HEAP       5U
#define SDIO_PL_OP_LWIP_POOL  6U
#define SDIO_PL_OP_NETBUF     7U

#ifndef SDIO_PROF_RING_DEPTH
/* 4096 * 16B = 64 KiB; fits the current DDR image with USB enabled. */
#define SDIO_PROF_RING_DEPTH (4U * 1024U)
#endif

#define SDIO_PROF_LIGHT_DUMP_MAGIC   0x4C504453U /* "SDPL" little-endian */
#define SDIO_PROF_LIGHT_DUMP_VERSION 1U

/* Session state (control plane + hot path). */
#define SDIO_PL_ST_IDLE     0U
#define SDIO_PL_ST_RUNNING  1U
#define SDIO_PL_ST_STOPPING 2U
#define SDIO_PL_ST_STOPPED  3U

typedef struct {
    uint32_t t0;
    uint32_t dur;
    uint16_t payload_div16;
    uint8_t  blkcnt;
    uint8_t  flags;
    uint8_t  op;
    uint8_t  fn;
    uint16_t seq;
} sdio_prof_light_evt_t;

typedef struct {
    uint32_t payload_tx_lo, payload_tx_hi;
    uint32_t payload_rx_lo, payload_rx_hi;
    uint32_t bus_tx_lo, bus_tx_hi;
    uint32_t bus_rx_lo, bus_rx_hi;
    uint32_t pad_tx_lo, pad_tx_hi;
    uint32_t pad_rx_lo, pad_rx_hi;

    uint32_t cmd53_ok;
    uint32_t cmd53_fail;
    uint32_t cmd53_blk_sum;   /* real blkcnt sum (not event-saturated) */
    uint32_t adma_sg;
    uint32_t ring_drop;
    uint32_t early_fail;
    uint32_t orphan_end;
    uint32_t stop_drop;       /* pending invalidated at STOP timeout */

    uint32_t busy_ticks_lo;
    uint32_t busy_ticks_hi;

    uint32_t win_t0_lo, win_t0_hi;
    uint32_t win_t1_lo, win_t1_hi;

    uint32_t state;           /* SDIO_PL_ST_* */
    uint32_t seq;
    uint32_t head;
    uint32_t tail;
    uint32_t cntfrq;

    uint32_t cmd52_cnt;
    uint32_t cmd52_fail;
} sdio_prof_light_stats_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t version;
    uint16_t header_len;
    uint16_t event_size;
    uint16_t stats_size;
    uint32_t ring_depth;
    uint32_t seq_first;
    uint32_t event_count;
    uint32_t total_events;
    uint32_t flags;
    sdio_prof_light_stats_t stats;
} sdio_prof_light_dump_header_t;

/**
 * Accept a new CMD53 only in RUNNING.
 * Returns non-zero token if accepted; 0 if sampling not accepting new BEGINs.
 *
 * END for a non-zero token is always allowed (RUNNING or STOPPING) until consumed.
 */
uint32_t sdio_prof_light_cmd53_begin(uint8_t wr,
                                     uint8_t fn,
                                     uint16_t blkcnt,
                                     uint32_t payload_bytes,
                                     uint32_t bus_bytes,
                                     uint8_t flags);

void sdio_prof_light_cmd53_end(uint32_t token, uint32_t status);

void sdio_prof_light_cmd53_fail_early(uint8_t wr,
                                      uint8_t fn,
                                      uint16_t blkcnt,
                                      uint32_t bus_bytes,
                                      uint32_t status);

uint32_t sdio_prof_light_cmd52_begin(void);
void sdio_prof_light_cmd52_end(uint32_t token,
                               uint8_t wr,
                               uint8_t fn,
                               uint32_t addr,
                               uint8_t value,
                               uint32_t status,
                               uint8_t flags);

/**
 * Outer-scope light sample (Option A): L1 owns payload/bus for WiFi EXT path.
 * While outer is active, L0 Sd_Dev_SdioRWBlock must not BEGIN/END light samples.
 */
void sdio_prof_light_outer_enter(void);
void sdio_prof_light_outer_leave(void);
uint32_t sdio_prof_light_outer_active(void);

int sdio_prof_light_start(void);
void sdio_prof_light_mem_sample(void);
/**
 * Stop accepting new BEGINs; wait for in-flight END (bounded).
 * On timeout: invalidate pending and count stop_drop.
 * win_t1 is sampled after settle (or drop).
 */
void sdio_prof_light_stop(void);
void sdio_prof_light_reset(void);

uint32_t sdio_prof_light_state(void);
uint32_t sdio_prof_light_is_running(void); /* RUNNING only (accepts BEGIN) */

void sdio_prof_light_snapshot(sdio_prof_light_stats_t *out);
void sdio_prof_light_dump_header(sdio_prof_light_dump_header_t *out);
uint32_t sdio_prof_light_copy_events(uint32_t event_index,
                                     sdio_prof_light_evt_t *out,
                                     uint32_t max_n);

/**
 * Drain events. Only allowed in STOPPED (or IDLE after reset).
 * Returns count, or 0xFFFFFFFF if not stop-settled.
 */
uint32_t sdio_prof_light_drain(sdio_prof_light_evt_t *out, uint32_t max_n);

uint32_t sdio_prof_light_cntfrq(void);

#ifdef __cplusplus
}
#endif

#endif /* U560_SDIO_PROF_LIGHT_H */
