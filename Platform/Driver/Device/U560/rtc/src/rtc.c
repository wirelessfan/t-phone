/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : rtc.c
Description : Always-on real-time counter access.
History:
***************************************************************************/

#include "rtc.h"
// #include "basic_io.h"

#define HW_REG32(addr) (*(volatile uint32_t*)(addr))

//RtcIsrCnt_t g_rtcIsrCntDbg[4]={0};

uint32_t AON_rtcGetCurrCnt()
{
    uint32_t cur_cnt = 0;

    cur_cnt = *(volatile uint32_t *)(AON_RTC_CUR_CNT);

    return cur_cnt;
}

#if 0
void AON_rtcCtrl(rtcCtrlEum_e rtcCtrl)
{
    io_out32(AON_RTC_CNT_INIT_HI, 2);
    io_out32(AON_RTC_CNT_INIT_LO, 0x10);
    io_out32(AON_RTC_EN_ADDR, rtcCtrl<<RTC_EN_BIT_POS);
    return ;
}

void AON_rtcSendTrigSig()
{
    io_out32(AON_RTC_CAP_TRIG, RTC_CAP_TRIG_EN);
    return ;
}

uint64_t AON_rtcGetCurr64(void)
{
    uint32_t rtcLo = io_in32(AON_RTC_CUR_CNT);
    uint32_t rtcHi= io_in32(AON_RTC_CUR_CNT_HI);
    uint64_t rtcwhole = ((uint64_t)rtcHi<<32) + rtcLo;

    return rtcwhole;
}

uint32_t AON_rtcGetCurrForLog()
{
    uint32_t cur_cnt = 0;
    //cur_cnt = io_in32(AON_RTC_CUR_CNT);
    return cur_cnt;
}

uint32_t AON_rtcGetCapVal()
{
    uint32_t cur_cnt ;
    cur_cnt = io_in32(AON_RTC_CAP_CNT);
    return cur_cnt;
}

//!< set Aon Rec Value
void AON_rtcSetRecoveryVal(uint32_t recValue)
{
    io_out32(AON_RTC_REC_VALUE, recValue);
    return ;
}

//!< set&trig Aon Rtc wakeup timepoint
void AON_rtcSetAndTrigWakeupVal(uint32_t wakeVal)
{
    io_out32(AON_RTC_DEEP_SLEEP_TIME, wakeVal);
    io_out32(AON_RTC_DEEP_SLEEP_TRG, 1);
    return ;
}

uint32_t AON_rtcGetWakeupTime(void)
{
    uint32_t cur_cnt ;
    cur_cnt = io_in32(AON_RTC_DEEP_SLEEP_TIME);
    return cur_cnt;
}

void AON_rtcIntEn(void)
{
    io_out32(AON_RTC_INT_EN, 0x7);
    return ;
}

/***********************************************
*@brief      rtc delay above 30us+
*@param[in]  para1:xxx
*@param[in]  para1:xxx
*@param[in]  paran:xxx
*@return
*@author     haozhou
*@date       2025.4.9
***********************************************/
void AON_rtcDelayUtil(uint32_t rtcCnt)
{
    uint32_t oldRtc = HW_REG32(AON_RTC_CUR_CNT);
    uint32_t rtcDelta = 0;
    uint32_t i = 0;

    while (rtcDelta <= rtcCnt)
    {
        for (i=0; i<0x10; i++)
        {
            asm volatile("");
        }
        rtcDelta = HW_REG32(AON_RTC_CUR_CNT) - oldRtc; //support rtc around
    }
}

/***********************************************
*@brief
*@param[in]  para1:xxx
*@param[in]  para1:xxx
*@param[in]  paran:xxx
*@return
*@author     haozhou
*@date       2025.4.9
***********************************************/
uint32_t AON_isRtcBoverRtcAUtil(uint32_t u32A, uint32_t u32B)
{
    uint32_t DeltaBA = u32B-u32A;
    uint32_t isBoverA = 1;

    if ((DeltaBA >= 0x80000000)||(0==DeltaBA))
    {
        isBoverA = 0;
    }
    return isBoverA;
}

/***********************************************
*@brief
*@param[in]  para1:xxx
*@param[in]  paran:xxx
*@return
*@author     haozhou
*@date       2025.5.20
***********************************************/
uint32_t AON_deltaRtcBsubA(uint32_t u32A, uint32_t u32B)
{
    uint32_t DeltaBA = u32B-u32A;
    return DeltaBA;
}
#endif