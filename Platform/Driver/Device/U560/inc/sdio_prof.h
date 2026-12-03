/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : sdio_prof.h
Description : SDIO profiling modes and instrumentation.
History:
***************************************************************************/

/**
 * @file sdio_prof.h
 * @brief Unified SDIO profile probes (NONE / FULL / LIGHT) ? v0.3.
 *
 * L0/L1 must only call SDIO_PROF_* (never u560_sdio_trace_event directly).
 *
 * FULL maps 1:1 to V1 event ids for wifi_sdio_timeline.
 * LIGHT samples CMD53 only; EXT/SG begin/done are no-ops (SG path uses CMD53).
 */
#ifndef U560_SDIO_PROF_H
#define U560_SDIO_PROF_H

#include <stdint.h>

#ifndef CONFIG_SDIO_PROFILE_NONE
#define CONFIG_SDIO_PROFILE_NONE  0
#define CONFIG_SDIO_PROFILE_FULL  1
#define CONFIG_SDIO_PROFILE_LIGHT 2
#endif

#ifndef CONFIG_SDIO_PROFILE
#define CONFIG_SDIO_PROFILE CONFIG_SDIO_PROFILE_NONE
#endif

/* Shared flag bits (LIGHT event packing; safe to use in call sites always). */
#ifndef SDIO_PL_F_WR
#define SDIO_PL_F_WR      (1U << 0)
#define SDIO_PL_F_RD      (1U << 1)
#define SDIO_PL_F_ADMA    (1U << 2)
#define SDIO_PL_F_PAD     (1U << 3)
#define SDIO_PL_F_ERR     (1U << 4)
#define SDIO_PL_F_SG      (1U << 5)
#define SDIO_PL_F_BLK_HI  (1U << 6)
#define SDIO_PL_F_FLOWCTRL (1U << 7)
#endif

#if (CONFIG_SDIO_PROFILE == CONFIG_SDIO_PROFILE_LIGHT)

#include "sdio_prof_light.h"

#define SDIO_PROF_CMD53_BEGIN(wr, fn, blk, payload_b, bus_b, flags) \
    sdio_prof_light_cmd53_begin((uint8_t)(wr), (uint8_t)(fn), (uint16_t)(blk), \
                                (uint32_t)(payload_b), (uint32_t)(bus_b), (uint8_t)(flags))

#define SDIO_PROF_CMD53_END(token, status) \
    sdio_prof_light_cmd53_end((uint32_t)(token), (uint32_t)(status))

#define SDIO_PROF_CMD53_CMD_FAIL(wr, fn, blk, addr, info) \
    ((void)(wr), (void)(fn), (void)(blk), (void)(addr), (void)(info))

#define SDIO_PROF_CMD53_XFER_FAIL(wr, fn, blk, addr, info) \
    ((void)(wr), (void)(fn), (void)(blk), (void)(addr), (void)(info))

#define SDIO_PROF_CMD53_FAIL_EARLY(wr, fn, blk, bus_b, status) \
    sdio_prof_light_cmd53_fail_early((uint8_t)(wr), (uint8_t)(fn), (uint16_t)(blk), \
                                     (uint32_t)(bus_b), (uint32_t)(status))

#define SDIO_PROF_CMD52_LIGHT_BEGIN() \
    sdio_prof_light_cmd52_begin()

#define SDIO_PROF_CMD52_LIGHT_END(token, wr, fn, addr, value, status, flags) \
    sdio_prof_light_cmd52_end((uint32_t)(token), (uint8_t)(wr), (uint8_t)(fn), \
                              (uint32_t)(addr), (uint8_t)(value), \
                              (uint32_t)(status), (uint8_t)(flags))

/* Option A: no sticky pad sideband. */
#define SDIO_PROF_NOTE_PAD(payload_b, bus_b) ((void)0)

#define SDIO_PROF_OUTER_ENTER() sdio_prof_light_outer_enter()
#define SDIO_PROF_OUTER_LEAVE() sdio_prof_light_outer_leave()
#define SDIO_PROF_OUTER_ACTIVE() sdio_prof_light_outer_active()

#define SDIO_PROF_CMD52_BEGIN(wr, fn, addr, inb) \
    ((void)(wr), (void)(fn), (void)(addr), (void)(inb))
#define SDIO_PROF_CMD52_DONE(wr, fn, addr, status) \
    ((void)(wr), (void)(fn), (void)(addr), (void)(status))

#define SDIO_PROF_IO_RW_EXT_BEGIN(flags, fn_blk, addr, size) \
    ((void)(flags), (void)(fn_blk), (void)(addr), (void)(size))
#define SDIO_PROF_IO_RW_EXT_DONE(flags, fn_blk, addr, ret) \
    ((void)(flags), (void)(fn_blk), (void)(addr), (void)(ret))

#define SDIO_PROF_IO_RW_EXT_SG_BEGIN(flags, fn_blk, addr, size) \
    ((void)(flags), (void)(fn_blk), (void)(addr), (void)(size))
#define SDIO_PROF_IO_RW_EXT_SG_DONE(flags, fn_blk, addr, ret) \
    ((void)(flags), (void)(fn_blk), (void)(addr), (void)(ret))

/* Aliases used by port code */
#define SDIO_PROF_EXT_BEGIN SDIO_PROF_IO_RW_EXT_BEGIN
#define SDIO_PROF_EXT_DONE  SDIO_PROF_IO_RW_EXT_DONE
#define SDIO_PROF_SG_BEGIN  SDIO_PROF_IO_RW_EXT_SG_BEGIN
#define SDIO_PROF_SG_DONE   SDIO_PROF_IO_RW_EXT_SG_DONE
#define SDIO_PROF_CMD52_END SDIO_PROF_CMD52_DONE

#elif (CONFIG_SDIO_PROFILE == CONFIG_SDIO_PROFILE_FULL)

#include "u560_sdio_trace.h"

#define SDIO_PROF_CMD53_BEGIN(wr, fn, blk, payload_b, bus_b, flags)             \
    (u560_sdio_trace_event(AP_DIAG_WIFI_SDIO_EVT_CMD53_BEGIN,                   \
                           (uint16_t)(((wr) ? AP_DIAG_WIFI_SDIO_FLAG_WRITE : 0U) | \
                                      ((flags) & 0xFFFFu)),                     \
                           ((uint32_t)(fn) << 24) | ((uint32_t)(blk) & 0xFFFFu), \
                           0U,                                                  \
                           (uint32_t)(bus_b)),                                  \
     1U)

#define SDIO_PROF_CMD53_END(token, status)                                      \
    do {                                                                        \
        if ((token) != 0U) {                                                    \
            (void)u560_sdio_trace_event(                                        \
                AP_DIAG_WIFI_SDIO_EVT_CMD53_DONE,                               \
                (uint16_t)(((status) != 0U) ? AP_DIAG_WIFI_SDIO_FLAG_ERROR : 0U), \
                0U, 0U, (uint32_t)(status));                                    \
        }                                                                       \
    } while (0)

#define SDIO_PROF_CMD53_CMD_FAIL(wr, fn, blk, addr, info)                       \
    (void)u560_sdio_trace_event(AP_DIAG_WIFI_SDIO_EVT_CMD53_CMD_FAIL,           \
                                (uint16_t)(((wr) ? AP_DIAG_WIFI_SDIO_FLAG_WRITE : 0U) | \
                                           AP_DIAG_WIFI_SDIO_FLAG_ERROR),       \
                                ((uint32_t)(fn) << 24) | ((uint32_t)(blk) & 0xFFFFu), \
                                (uint32_t)(addr), (uint32_t)(info))

#define SDIO_PROF_CMD53_XFER_FAIL(wr, fn, blk, addr, info)                      \
    (void)u560_sdio_trace_event(AP_DIAG_WIFI_SDIO_EVT_CMD53_XFER_FAIL,          \
                                (uint16_t)(((wr) ? AP_DIAG_WIFI_SDIO_FLAG_WRITE : 0U) | \
                                           AP_DIAG_WIFI_SDIO_FLAG_ERROR),       \
                                ((uint32_t)(fn) << 24) | ((uint32_t)(blk) & 0xFFFFu), \
                                (uint32_t)(addr), (uint32_t)(info))

#define SDIO_PROF_CMD53_FAIL_EARLY(wr, fn, blk, bus_b, status)                  \
    (void)u560_sdio_trace_event(AP_DIAG_WIFI_SDIO_EVT_CMD53_DONE,               \
                                (uint16_t)(((wr) ? AP_DIAG_WIFI_SDIO_FLAG_WRITE : 0U) | \
                                           AP_DIAG_WIFI_SDIO_FLAG_ERROR),       \
                                ((uint32_t)(fn) << 24) | ((uint32_t)(blk) & 0xFFFFu), \
                                0U, (uint32_t)(status))

#define SDIO_PROF_CMD52_LIGHT_BEGIN() (0U)
#define SDIO_PROF_CMD52_LIGHT_END(token, wr, fn, addr, value, status, flags)    \
    ((void)(token), (void)(wr), (void)(fn), (void)(addr), (void)(value),        \
     (void)(status), (void)(flags))

#define SDIO_PROF_NOTE_PAD(payload_b, bus_b) ((void)0)
#define SDIO_PROF_OUTER_ENTER() ((void)0)
#define SDIO_PROF_OUTER_LEAVE() ((void)0)
#define SDIO_PROF_OUTER_ACTIVE() (0U)

#define SDIO_PROF_CMD52_BEGIN(wr, fn, addr, inb)                                \
    (void)u560_sdio_trace_event(AP_DIAG_WIFI_SDIO_EVT_CMD52_BEGIN,              \
                                (uint16_t)((wr) ? AP_DIAG_WIFI_SDIO_FLAG_WRITE : 0U), \
                                (uint32_t)(fn), (uint32_t)(addr), (uint32_t)(inb))

#define SDIO_PROF_CMD52_DONE(wr, fn, addr, status)                              \
    (void)u560_sdio_trace_event(AP_DIAG_WIFI_SDIO_EVT_CMD52_DONE,               \
                                (uint16_t)(((wr) ? AP_DIAG_WIFI_SDIO_FLAG_WRITE : 0U) | \
                                           (((status) != 0) ? AP_DIAG_WIFI_SDIO_FLAG_ERROR : 0U)), \
                                (uint32_t)(fn), (uint32_t)(addr), (uint32_t)(status))

#define SDIO_PROF_CMD52_END SDIO_PROF_CMD52_DONE

#define SDIO_PROF_IO_RW_EXT_BEGIN(flags, fn_blk, addr, size)                    \
    (void)u560_sdio_trace_event(AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_BEGIN,          \
                                (uint16_t)(flags), (uint32_t)(fn_blk),          \
                                (uint32_t)(addr), (uint32_t)(size))

#define SDIO_PROF_IO_RW_EXT_DONE(flags, fn_blk, addr, ret)                      \
    (void)u560_sdio_trace_event(AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_DONE,           \
                                (uint16_t)(flags), (uint32_t)(fn_blk),          \
                                (uint32_t)(addr), (uint32_t)(ret))

#define SDIO_PROF_IO_RW_EXT_SG_BEGIN(flags, fn_blk, addr, size)                 \
    (void)u560_sdio_trace_event(AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_SG_BEGIN,       \
                                (uint16_t)(flags), (uint32_t)(fn_blk),          \
                                (uint32_t)(addr), (uint32_t)(size))

#define SDIO_PROF_IO_RW_EXT_SG_DONE(flags, fn_blk, addr, ret)                   \
    (void)u560_sdio_trace_event(AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_SG_DONE,        \
                                (uint16_t)(flags), (uint32_t)(fn_blk),          \
                                (uint32_t)(addr), (uint32_t)(ret))

#define SDIO_PROF_EXT_BEGIN SDIO_PROF_IO_RW_EXT_BEGIN
#define SDIO_PROF_EXT_DONE  SDIO_PROF_IO_RW_EXT_DONE
#define SDIO_PROF_SG_BEGIN  SDIO_PROF_IO_RW_EXT_SG_BEGIN
#define SDIO_PROF_SG_DONE   SDIO_PROF_IO_RW_EXT_SG_DONE

#else /* NONE */

#define SDIO_PROF_CMD53_BEGIN(...) (0U)
#define SDIO_PROF_CMD53_END(...)   ((void)0)
#define SDIO_PROF_CMD53_CMD_FAIL(...) ((void)0)
#define SDIO_PROF_CMD53_XFER_FAIL(...) ((void)0)
#define SDIO_PROF_CMD53_FAIL_EARLY(...) ((void)0)
#define SDIO_PROF_CMD52_LIGHT_BEGIN() (0U)
#define SDIO_PROF_CMD52_LIGHT_END(...) ((void)0)
#define SDIO_PROF_NOTE_PAD(...)    ((void)0)
#define SDIO_PROF_OUTER_ENTER()    ((void)0)
#define SDIO_PROF_OUTER_LEAVE()    ((void)0)
#define SDIO_PROF_OUTER_ACTIVE()   (0U)
#define SDIO_PROF_CMD52_BEGIN(...) ((void)0)
#define SDIO_PROF_CMD52_DONE(...)  ((void)0)
#define SDIO_PROF_CMD52_END(...)   ((void)0)
#define SDIO_PROF_IO_RW_EXT_BEGIN(...) ((void)0)
#define SDIO_PROF_IO_RW_EXT_DONE(...)  ((void)0)
#define SDIO_PROF_IO_RW_EXT_SG_BEGIN(...) ((void)0)
#define SDIO_PROF_IO_RW_EXT_SG_DONE(...)  ((void)0)
#define SDIO_PROF_EXT_BEGIN(...)   ((void)0)
#define SDIO_PROF_EXT_DONE(...)    ((void)0)
#define SDIO_PROF_SG_BEGIN(...)    ((void)0)
#define SDIO_PROF_SG_DONE(...)     ((void)0)

#endif

#endif /* U560_SDIO_PROF_H */
