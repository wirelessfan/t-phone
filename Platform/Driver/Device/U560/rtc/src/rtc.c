/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : rtc.c
Description : Always-on real-time counter access.
History:
***************************************************************************/

#include "rtc.h"

#define HW_REG32(addr) (*(volatile uint32_t*)(addr))

uint32_t AON_rtcGetCurrCnt()
{
    uint32_t cur_cnt = 0;

    cur_cnt = *(volatile uint32_t *)(AON_RTC_CUR_CNT);

    return cur_cnt;
}