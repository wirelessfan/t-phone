/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_arch_counter_calibration.h
Description : Calibration of the ARM architectural counter.
History:
***************************************************************************/

#ifndef U560_ARCH_COUNTER_CALIBRATION_H
#define U560_ARCH_COUNTER_CALIBRATION_H

#include <stdint.h>

/*
 * Generic-counter calibration against the always-on RTC.  The caller supplies
 * the two counter samples so this header is usable by both bare-metal mini and
 * the FreeRTOS AP without an OS or register-access dependency. Zero-initialize
 * the state before first use; later windows retain the last valid frequency.
 */
#define U560_ARCH_COUNTER_CAL_RTC_HZ          32768u
#define U560_ARCH_COUNTER_CAL_MIN_RTC_TICKS   32768u
/* Keep the accepted window below half a 32-bit counter wrap.  Check both
 * the full CNTPCT delta and the RTC/raw-frequency estimate: the full delta
 * also catches windows spanning one or more complete 32-bit RTC wraps. */
#define U560_ARCH_COUNTER_CAL_MAX_COUNTER_TICKS 0x80000000u

typedef struct
{
    uint64_t start_cntpct;
    uint32_t start_rtc;
    uint32_t raw_cntfrq_hz;
    uint32_t counter_ticks;
    uint32_t rtc_ticks;
    uint32_t effective_hz;
    uint32_t started;
    uint32_t valid;
} u560_arch_counter_calibration_t;

static inline void u560_arch_counter_calibration_start(
    u560_arch_counter_calibration_t *cal,
    uint32_t raw_cntfrq_hz,
    uint64_t cntpct,
    uint32_t rtc)
{
    if (cal == 0) {
        return;
    }

    cal->start_cntpct = cntpct;
    cal->start_rtc = rtc;
    cal->raw_cntfrq_hz = raw_cntfrq_hz;
    cal->counter_ticks = 0u;
    cal->rtc_ticks = 0u;
    cal->started = 1u;
}

/*
 * Returns 0 when a frequency was filled, -1 when not started, -2 while the
 * sampling window is shorter than one RTC second, -3 for a degenerate sample
 * (zero counter delta or zero rounded frequency), and -4 when the window
 * reaches the half-wrap limit by either the full CNTPCT delta or the
 * RTC/raw-frequency estimate.  -2 and -4 leave the window open: the caller
 * should retry later (-2) or restart with fresh samples (-4).
 */
static inline int u560_arch_counter_calibration_stop_and_fill(
    u560_arch_counter_calibration_t *cal,
    uint64_t cntpct,
    uint32_t rtc)
{
    uint64_t scaled_ticks;
    uint64_t est_counter_ticks;
    uint64_t elapsed_counter_ticks;
    uint32_t effective_hz;

    if ((cal == 0) || (cal->started == 0u)) {
        return -1;
    }

    elapsed_counter_ticks = cntpct - cal->start_cntpct;
    cal->rtc_ticks = rtc - cal->start_rtc;
    if (elapsed_counter_ticks >= U560_ARCH_COUNTER_CAL_MAX_COUNTER_TICKS) {
        return -4;
    }
    cal->counter_ticks = (uint32_t)elapsed_counter_ticks;
    if (cal->rtc_ticks < U560_ARCH_COUNTER_CAL_MIN_RTC_TICKS) {
        return -2;
    }
    est_counter_ticks = ((uint64_t)cal->rtc_ticks * cal->raw_cntfrq_hz) /
                        U560_ARCH_COUNTER_CAL_RTC_HZ;
    if (est_counter_ticks >= U560_ARCH_COUNTER_CAL_MAX_COUNTER_TICKS) {
        return -4;
    }
    if (cal->counter_ticks == 0u) {
        cal->started = 0u;
        return -3;
    }

    scaled_ticks = ((uint64_t)cal->counter_ticks * U560_ARCH_COUNTER_CAL_RTC_HZ) +
                   ((uint64_t)cal->rtc_ticks / 2u);
    effective_hz = (uint32_t)(scaled_ticks / cal->rtc_ticks);
    cal->started = 0u;
    if (effective_hz == 0u) {
        return -3;
    }
    cal->effective_hz = effective_hz;
    cal->valid = 1u;
    return 0;
}

static inline uint32_t u560_arch_counter_calibration_effective_hz(
    const u560_arch_counter_calibration_t *cal,
    uint32_t fallback_hz)
{
    if ((cal != 0) && (cal->valid != 0u) && (cal->effective_hz != 0u)) {
        return cal->effective_hz;
    }
    return fallback_hz;
}

#endif /* U560_ARCH_COUNTER_CALIBRATION_H */
