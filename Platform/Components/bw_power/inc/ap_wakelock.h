/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ap_wakelock.h
Description : Wake locks for AP sleep control.
History:
***************************************************************************/

#ifndef AP_WAKELOCK_H
#define AP_WAKELOCK_H

#include <stdint.h>

void ap_wakelock_init(void);
uint32_t ap_wakelock_active_mask(void);

#endif /* AP_WAKELOCK_H */


