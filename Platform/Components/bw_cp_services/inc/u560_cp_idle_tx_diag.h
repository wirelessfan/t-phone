/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_cp_idle_tx_diag.h
Description : CP idle transmit diagnostics.
History:
***************************************************************************/

#ifndef U560_CP_IDLE_TX_DIAG_H
#define U560_CP_IDLE_TX_DIAG_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bind the AP -> CP virtio TX observer. Safe to call more than once. */
int u560_cp_idle_tx_diag_init(void);

/* Produce a concise snapshot of recent packets sent while CP was idle.
 * When clear is non-zero, the retained records and counters are reset after
 * the snapshot has been formatted. */
int u560_cp_idle_tx_diag_format(char *buffer, size_t buffer_len, int clear);

#ifdef __cplusplus
}
#endif

#endif /* U560_CP_IDLE_TX_DIAG_H */
