/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_sdio_trace.h
Description : SDIO trace reporting over AP diagnostics.
History:
***************************************************************************/

#ifndef U560_SDIO_TRACE_H
#define U560_SDIO_TRACE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    AP_DIAG_WIFI_SDIO_EVT_CMD52_BEGIN = 1U,
    AP_DIAG_WIFI_SDIO_EVT_CMD52_DONE = 2U,
    AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_BEGIN = 3U,
    AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_DONE = 4U,
    AP_DIAG_WIFI_SDIO_EVT_CMD53_BEGIN = 5U,
    AP_DIAG_WIFI_SDIO_EVT_CMD53_DONE = 6U,
    AP_DIAG_WIFI_SDIO_EVT_CMD53_CMD_FAIL = 7U,
    AP_DIAG_WIFI_SDIO_EVT_CMD53_XFER_FAIL = 8U,
    AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_SG_BEGIN = 9U,
    AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_SG_DONE = 10U
} ap_diag_wifi_sdio_event_t;

#define AP_DIAG_WIFI_SDIO_FLAG_WRITE      (1U << 0)
#define AP_DIAG_WIFI_SDIO_FLAG_INCR_ADDR  (1U << 1)
#define AP_DIAG_WIFI_SDIO_FLAG_PADDED     (1U << 2)
#define AP_DIAG_WIFI_SDIO_FLAG_ADMA       (1U << 3)
#define AP_DIAG_WIFI_SDIO_FLAG_ERROR      (1U << 15)

int u560_sdio_trace_event(uint16_t event_id,
                          uint16_t flags,
                          uint32_t arg0,
                          uint32_t arg1,
                          uint32_t arg2);
void u560_sdio_trace_set_enabled(uint32_t enabled);
uint32_t u560_sdio_trace_enabled(void);

#ifdef __cplusplus
}
#endif

#endif /* U560_SDIO_TRACE_H */
