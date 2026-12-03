/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bg_log.h
Description : Background log buffering.
History:
***************************************************************************/

#ifndef U560_BG_LOG_H
#define U560_BG_LOG_H

#include <stdint.h>
#include <stddef.h>

/* Enable explicitly when collecting a JTAG/DAP crash timeline. */
#ifndef U560_BG_LOG_ENABLE
#define U560_BG_LOG_ENABLE 1
#endif

/*
 * Keep U560_BG_LOG_ENABLE as the feature switch, and use this switch when the
 * fixed RTT_NC backing region must be compiled out without touching callers.
 */
#ifndef U560_BG_LOG_REGION_ENABLE
#define U560_BG_LOG_REGION_ENABLE 0
#endif

#if (U560_BG_LOG_ENABLE == 1) && (U560_BG_LOG_REGION_ENABLE == 1)
#define U560_BG_LOG_ACTIVE 1
#else
#define U560_BG_LOG_ACTIVE 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Background ring log for last-gasp debugging through JTAG prepare/AHB mode.
 *
 * The region intentionally occupies the whole RTT_NC window:
 *   0x6020C000 .. 0x6020CFFF
 *
 * Record format is fixed at 64 bits:
 *   u16 event_id, u16 p0, u16 p1, u16 p2
 */
#define BG_LOG_BASE_ADDR     0x6020C000u
#define BG_LOG_TOTAL_BYTES   0x00001000u
#define BG_LOG_HEADER_BYTES  64u
#define BG_LOG_RECORD_BYTES  8u
#define BG_LOG_CAPACITY      256u
#define BG_LOG_INDEX_MASK    (BG_LOG_CAPACITY - 1u)
#define BG_LOG_PADDING_BYTES (BG_LOG_TOTAL_BYTES - BG_LOG_HEADER_BYTES - (BG_LOG_CAPACITY * BG_LOG_RECORD_BYTES))
#define BG_LOG_MAGIC         0x474C4742u /* "BGLG" little-endian */
#define BG_LOG_VERSION       1u

typedef struct
{
    uint16_t event_id;
    uint16_t p0;
    uint16_t p1;
    uint16_t p2;
} bg_log_record_t;

typedef struct
{
    uint32_t magic;
    uint16_t version;
    uint16_t header_size;
    uint16_t record_size;
    uint16_t capacity;
    uint32_t total_bytes;
    uint32_t write_index;
    uint32_t wrap_count;
    uint32_t init_count;
    uint32_t dropped;
    uint32_t flags;
    uint32_t base_addr;
    uint32_t reserved[6];
} bg_log_header_t;

typedef struct
{
    bg_log_header_t header;
    bg_log_record_t records[BG_LOG_CAPACITY];
    uint8_t padding[BG_LOG_PADDING_BYTES];
} bg_log_region_t;

#if (U560_BG_LOG_ACTIVE == 1)
extern volatile bg_log_region_t g_bg_log_region;
#endif

enum
{
    BG_LOG_EVT_INIT                       = 0x0001u,
    BG_LOG_EVT_TIME                       = 0x0002u,

    BG_LOG_EVT_CELL_STATE                = 0x2000u,
    BG_LOG_EVT_CELL_SIM_QUERY            = 0x2010u,
    BG_LOG_EVT_CELL_SIM_RESULT           = 0x2011u,

    BG_LOG_EVT_AT_SEND_BEGIN             = 0x2100u,
    BG_LOG_EVT_AT_SEND_DONE              = 0x2101u,
    BG_LOG_EVT_AT_REQ_QUEUE              = 0x2110u,
    BG_LOG_EVT_AT_REQ_DEQUEUE            = 0x2111u,
    BG_LOG_EVT_AT_REQ_COMPLETE           = 0x2112u,
    BG_LOG_EVT_AT_REQ_WAIT_DONE          = 0x2113u,
    BG_LOG_EVT_AT_RX_FINAL               = 0x2120u,
    BG_LOG_EVT_AT_RX_ERROR               = 0x2121u,
};

enum
{
    BG_LOG_DROP_INACTIVE       = 1u,
    BG_LOG_DROP_TRANSPORT_SELF = 2u,
    BG_LOG_DROP_PENDING        = 3u,
    BG_LOG_DROP_STOPPED        = 4u,
    BG_LOG_DROP_OVERSIZE       = 5u,
    BG_LOG_DROP_NO_PAGE        = 6u,
    BG_LOG_DROP_COMMIT_FAIL    = 7u,
};

#if (U560_BG_LOG_ACTIVE == 1)

void bg_log_init(void);
void bg_log_reset(void);

void bg_log_put(uint16_t event_id, uint16_t p0, uint16_t p1, uint16_t p2);

/*
 * No-lock variant for callers that already hold the minimum interrupt mask or
 * are deliberately avoiding any IRQ state changes in a hot path.
 */
void bg_log_put_nolock(uint16_t event_id, uint16_t p0, uint16_t p1, uint16_t p2);

void bg_log_time(uint16_t event_id, uint16_t tag);
void bg_log_time_nolock(uint16_t event_id, uint16_t tag);

uintptr_t bg_log_base_addr(void);
uint32_t bg_log_total_bytes(void);
uint32_t bg_log_capacity(void);

#else

#define bg_log_init()                                  ((void)0)
#define bg_log_reset()                                 ((void)0)
#define bg_log_put(event_id, p0, p1, p2)              ((void)0)
#define bg_log_put_nolock(event_id, p0, p1, p2)       ((void)0)
#define bg_log_time(event_id, tag)                    ((void)0)
#define bg_log_time_nolock(event_id, tag)             ((void)0)
#define bg_log_base_addr()                            ((uintptr_t)0)
#define bg_log_total_bytes()                          0u
#define bg_log_capacity()                             0u

#endif /* U560_BG_LOG_ACTIVE */

#ifdef __cplusplus
}
#endif

#endif /* U560_BG_LOG_H */
