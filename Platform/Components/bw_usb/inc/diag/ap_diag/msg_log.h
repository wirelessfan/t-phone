/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : msg_log.h
Description : AP diagnostic log messages.
History:
***************************************************************************/

#ifndef U560_AP_DIAG_MSG_LOG_H
#define U560_AP_DIAG_MSG_LOG_H

#include <stdint.h>

#include "ap_diag/msg_common.h"

#ifdef __cplusplus
extern "C" {
#endif

int ap_diag_msg_log_append(ap_diag_pagebuf_t *pagebuf,
                           const char *text,
                           uint32_t text_len,
                           uint32_t total_entry_count,
                           uint32_t drop_entry_count);

#ifdef __cplusplus
}
#endif

#endif /* U560_AP_DIAG_MSG_LOG_H */
