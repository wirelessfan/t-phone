/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : msg_wifi_sdio.h
Description : Wi-Fi SDIO diagnostic messages.
History:
***************************************************************************/

#ifndef U560_AP_DIAG_MSG_WIFI_SDIO_H
#define U560_AP_DIAG_MSG_WIFI_SDIO_H

#include <stdint.h>

#include "ap_diag/msg_common.h"
#include "ap_diag/record.h"
#include "u560_sdio_trace.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct __attribute__((packed))
{
    uint32_t timestamp_ms;
    uint32_t timestamp_cnt_lo;
    uint32_t timestamp_cnt_hi;
    uint32_t seq;
    uint16_t event_id;
    uint16_t flags;
    uint32_t arg0;
    uint32_t arg1;
    uint32_t arg2;
} ap_diag_wifi_sdio_msg_t;

typedef struct __attribute__((packed))
{
    uint32_t begin_timestamp_ms;
    uint32_t begin_timestamp_cnt_lo;
    uint32_t begin_timestamp_cnt_hi;
    uint32_t end_timestamp_ms;
    uint32_t end_timestamp_cnt_lo;
    uint32_t end_timestamp_cnt_hi;
    uint32_t seq;
    uint16_t event_id;
    uint16_t flags;
    uint32_t arg0;
    uint32_t arg1;
    uint32_t begin_arg2;
    uint32_t end_arg2;
} ap_diag_wifi_sdio_msg_v2_t;

AP_DIAG_SCHEMA(AP_DIAG_WIFI_SDIO_V1_RECORD, ap_diag_wifi_sdio_msg_t, 5U, 1U);
AP_DIAG_SCHEMA_V2(AP_DIAG_WIFI_SDIO_V2_RECORD, ap_diag_wifi_sdio_msg_v2_t, 5U, 2U);

int ap_diag_msg_wifi_sdio_emit(ap_diag_pagebuf_t *pagebuf, const ap_diag_wifi_sdio_msg_t *msg);
int ap_diag_msg_wifi_sdio_trace(uint16_t event_id,
                                uint16_t flags,
                                uint32_t arg0,
                                uint32_t arg1,
                                uint32_t arg2);
void ap_diag_msg_wifi_sdio_trace_set_enabled(uint32_t enabled);
uint32_t ap_diag_msg_wifi_sdio_trace_enabled(void);

#ifdef __cplusplus
}
#endif

#endif /* U560_AP_DIAG_MSG_WIFI_SDIO_H */
