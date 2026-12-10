/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : rtc.h
Description : Always-on real-time counter access.
History:
***************************************************************************/

#ifndef _RTC_H_
#define _RTC_H_

#include "stdint.h"

#define AON_BASE_ADDR    0x60100000

#define AON_RTC_CUR_CNT  (AON_BASE_ADDR + 0x1018)


uint32_t AON_rtcGetCurrCnt();

#endif // _RTC_H_