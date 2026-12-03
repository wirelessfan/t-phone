/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_trace_if.c
Description : USB trace channel ownership and transport.
History:
***************************************************************************/

#include <string.h>

#include "usb_trace_if.h"

static UsbTxCompleteCallBack_t g_usb_trace_cb;
static void *g_usb_trace_cb_para;

static volatile u560_trace_vcp_owner_t xTraceOwner;

u560_trace_vcp_owner_t u560_usb_trace_get_owner(void)
{
    return xTraceOwner;
}

void u560_usb_trace_set_owner(u560_trace_vcp_owner_t owner)
{
    xTraceOwner = owner;
}

void usbTraceInit(void)
{
    g_usb_trace_cb = 0;
    g_usb_trace_cb_para = 0;
}

void usbTraceRecord(u32 stc, usbTraceId_e type, u32 cnt, u32 para, u32 para2)
{
    (void)stc;
    (void)type;
    (void)cnt;
    (void)para;
    (void)para2;
}

s32 usbRegisterTranDoneCallBack(UsbTxCompleteCallBack_t cb, void *pPara)
{
    g_usb_trace_cb = cb;
    g_usb_trace_cb_para = pPara;
    return 0;
}

s32 usbRegisterTranDoneCallBackSwitchPs(UsbTxCompleteCallBack_t cb)
{
    g_usb_trace_cb = cb;
    return 0;
}

void usbPrintLastLog(int len)
{
    (void)len;
}
