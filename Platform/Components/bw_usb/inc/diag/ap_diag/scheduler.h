/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : scheduler.h
Description : Scheduling of AP diagnostic USB transfers.
History:
***************************************************************************/

#ifndef U560_AP_DIAG_SCHEDULER_H
#define U560_AP_DIAG_SCHEDULER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int (*ap_diag_scheduler_bulk_producer_t)(void *arg);

void ap_diag_scheduler_init(void);
int ap_diag_scheduler_register_bulk_producer(ap_diag_scheduler_bulk_producer_t producer,
                                             void *arg);
int ap_diag_scheduler_start_aplog_fetch(uint32_t request_id);
void ap_diag_scheduler_cancel_aplog_fetch(void);
uint32_t ap_diag_scheduler_aplog_fetch_active(void);
int ap_diag_scheduler_has_pending(void);
int ap_diag_scheduler_service_once(void);

#ifdef __cplusplus
}
#endif

#endif /* U560_AP_DIAG_SCHEDULER_H */
