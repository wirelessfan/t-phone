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



typedef struct
{
    uint32_t isrCnt;
    uint32_t isrRtc;
}RtcIsrCnt_t;

typedef enum
{
    RTC_CNT_DIS = 0,
    RTC_CNT_EN = 1,
}rtcCtrlEum_e;

void AON_rtcCtrl(rtcCtrlEum_e rtcCtrl);

void AON_rtcSendTrigSig();

uint32_t AON_rtcGetCurrCnt();
uint64_t AON_rtcGetCurr64();
uint32_t AON_rtcGetCurrForLog();
uint32_t AON_rtcGetCapVal();

//<! 得到aon
void AON_rtcSetRecoveryVal(uint32_t recValue);
void AON_rtcSetAndTrigWakeupVal(uint32_t wakeVal);
uint32_t AON_rtcGetWakeupTime(void);
void AON_rtcIntEn(void);
void AON_rtcDelayUtil(uint32_t rtcCnt);
uint32_t AON_isRtcBoverRtcAutil(uint32_t u32A, uint32_t u32B);
uint32_t AON_deltaRtcBsuba(uint32_t u32A, uint32_t u32B);
void RTC_isrHandler(void);

#endif // _RTC_H_