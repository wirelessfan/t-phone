/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ap_deepsleep.h
Description : AP deep sleep entry and wakeup handling.
History:
***************************************************************************/

#ifndef AP_DEEPSLEEP_H
#define AP_DEEPSLEEP_H

#include <stdint.h>

#include "ap_sleep_common.h"

#define AP_DEEP_SLEEP_REASON_IDLE        0x00000001u
#define AP_DEEP_SLEEP_REASON_PERIODIC    0x00000002u
#define AP_DEEP_SLEEP_REASON_DEBUG       0x00000003u

#define AP_DEEP_SLEEP_FLAG_DEBUG_HOLD        (1u << 0)
#define AP_DEEP_SLEEP_FLAG_ALLOW_SOC_DS      (1u << 1)
#define AP_DEEP_SLEEP_FLAG_ALLOW_DRAM_DOWN   (1u << 2)
#define AP_DEEP_SLEEP_FLAG_KEEP_CPU_IRQ_DISABLED (1u << 3)

int ap_deep_sleep_request(uint32_t wake_rtc,
                          uint32_t expected_sleep_ms,
                          uint32_t reason,
                          uint32_t flags);
void ap_deep_sleep_prepare(void);
void ap_wakeup_reinit(void);
void ap_deep_sleep(void);

#endif /* AP_DEEPSLEEP_H */
