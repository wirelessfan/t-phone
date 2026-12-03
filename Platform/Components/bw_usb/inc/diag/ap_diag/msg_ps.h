/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : msg_ps.h
Description : Packet service diagnostic messages.
History:
***************************************************************************/

#ifndef U560_AP_DIAG_MSG_PS_H
#define U560_AP_DIAG_MSG_PS_H

#include <stdint.h>

#include "ap_diag/msg_common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct __attribute__((packed))
{
    uint32_t timestamp_ms;
    uint32_t state;
    uint32_t reason;
    uint32_t detail0;
    uint32_t detail1;
} ap_diag_ps_msg_t;

int ap_diag_msg_ps_emit(ap_diag_pagebuf_t *pagebuf, const ap_diag_ps_msg_t *msg);

#ifdef __cplusplus
}
#endif

#endif /* U560_AP_DIAG_MSG_PS_H */
