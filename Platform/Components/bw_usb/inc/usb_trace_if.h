/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_trace_if.h
Description : USB trace channel ownership and transport.
History:
***************************************************************************/

#ifndef _USB_TRACE_IF_H_
#define _USB_TRACE_IF_H_

#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"
#include "timers.h"
#include "basic_types.h"

typedef enum
{
    USB_SEND_MSG_SEG = 0x0,
    USB_SEND_MSG_SEG_RETRY = 0x2,
    USB_INT_RCV = 0x3,
    USB_INT_GIVE_SEMA = 0x4,
    USB_INT_CALL_BACK = 0x5,
    USB_INT_CALL_BACK2 = 0x6,
    USB_TRC_TASK_IN_CNT = 0x8,
    USB_TRC_RUN_CNT = 0x9,
    USB_TRC_TASK_MSG_COME = 0xA,
    USB_TRC_RCV_STATE_CHANGE = 0xC,
    USB_SEND_BUFF = 0xD,
    USB_SEND_BUFF_RETRY = 0xE,
    USB_TRC_USR_COUNT_SEMA_INC = 0x10,
    USB_TRC_EVENT_STATS = 0x20
} usbTraceId_e;

typedef int32_t (*UsbTxCompleteCallBack_t)(void *pPara, uint8_t usbInitState, uint8_t isInIsr);

typedef enum
{
    U560_TRACE_VCP_OWNER_NONE = 0,
    U560_TRACE_VCP_OWNER_CPLOG = 1,
    U560_TRACE_VCP_OWNER_SIMPLECLI = 3
} u560_trace_vcp_owner_t;

u560_trace_vcp_owner_t u560_usb_trace_get_owner(void);
void u560_usb_trace_set_owner(u560_trace_vcp_owner_t owner);

void usbTraceInit(void);
void usbTraceRecord(u32 stc, usbTraceId_e type, u32 cnt, u32 para, u32 para2);
s32 usbRegisterTranDoneCallBack(UsbTxCompleteCallBack_t cb, void *pPara);
s32 usbRegisterTranDoneCallBackSwitchPs(UsbTxCompleteCallBack_t cb);
void usbPrintLastLog(int len);

#endif /* _USB_TRACE_IF_H_ */
