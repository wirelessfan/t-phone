/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : msg_gnss.h
Description : GNSS diagnostic messages.
History:
***************************************************************************/

#ifndef U560_AP_DIAG_MSG_GNSS_H
#define U560_AP_DIAG_MSG_GNSS_H

#include <stdint.h>

#include "ap_diag/msg_common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct __attribute__((packed))
{
    uint32_t timestamp_ms;
    int32_t lat_e7;
    int32_t lon_e7;
    int32_t alt_cm;
    uint32_t fix_flags;
    uint32_t sat_count;
} ap_diag_gnss_msg_t;

int ap_diag_msg_gnss_emit(ap_diag_pagebuf_t *pagebuf, const ap_diag_gnss_msg_t *msg);

#ifdef __cplusplus
}
#endif

#endif /* U560_AP_DIAG_MSG_GNSS_H */
