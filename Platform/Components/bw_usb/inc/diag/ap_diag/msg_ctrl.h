/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : msg_ctrl.h
Description : AP diagnostic control messages.
History:
***************************************************************************/

#ifndef U560_AP_DIAG_MSG_CTRL_H
#define U560_AP_DIAG_MSG_CTRL_H

#include <stdint.h>

#include "ap_diag/msg_common.h"
#include "ap_diag/record.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct __attribute__((packed))
{
    uint32_t timestamp_ms;
    uint16_t command;
    uint16_t flags;
    uint32_t arg0;
    uint32_t arg1;
} ap_diag_ctrl_msg_t;

AP_DIAG_SCHEMA(AP_DIAG_CTRL_RECORD, ap_diag_ctrl_msg_t, 0U, 1U);

int ap_diag_msg_ctrl_emit(ap_diag_pagebuf_t *pagebuf, const ap_diag_ctrl_msg_t *msg);

#ifdef __cplusplus
}
#endif

#endif /* U560_AP_DIAG_MSG_CTRL_H */
