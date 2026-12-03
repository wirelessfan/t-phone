/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : pools.h
Description : Buffer pools for AP diagnostic streams.
History:
***************************************************************************/

#ifndef U560_AP_DIAG_POOLS_H
#define U560_AP_DIAG_POOLS_H

#include "ap_diag/pagebuf.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AP_DIAG_POOL_AP_LOG_PAGE_SIZE   (10U * 1024U)
#define AP_DIAG_POOL_AP_LOG_PAGE_COUNT  8U
#define AP_DIAG_POOL_CPS_MSG_PAGE_SIZE  4096U
#define AP_DIAG_POOL_CPS_MSG_PAGE_COUNT 2U
#define AP_DIAG_POOL_CPS_MSG_DEFAULT_ENABLED 0U
#define AP_DIAG_POOL_BULK_PAGE_SIZE     8192U
#define AP_DIAG_POOL_BULK_PAGE_COUNT    2U

void ap_diag_pools_init(void);

ap_diag_pagebuf_t *ap_diag_pool_ap_log(void);
ap_diag_pagebuf_t *ap_diag_pool_cps_msg(void);
void ap_diag_pool_cps_msg_set_enabled(uint32_t enabled);
uint32_t ap_diag_pool_cps_msg_enabled(void);
ap_diag_pagebuf_t *ap_diag_pool_bulk(void);

#ifdef __cplusplus
}
#endif

#endif /* U560_AP_DIAG_POOLS_H */
