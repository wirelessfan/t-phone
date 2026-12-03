/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dw_usbd_hal.h
Description : DesignWare USB device hardware abstraction.
History:
***************************************************************************/

#ifndef  __DW_USBD_HAL_H__
#define __DW_USBD_HAL_H__

/*lint -save -e**/
#include "dw_usbd_core.h"
#include "basic_types.h"


static inline void *Usbd_get_drvdata(struct dwc2_udc *InstancePtr) {
	return InstancePtr->data_ptr;
}

static inline void Usbd_set_drvdata(struct dwc2_udc *InstancePtr, void *data) {
	InstancePtr->data_ptr = data;
}

static inline void Usbd_set_ch9handler(
		struct dwc2_udc *InstancePtr,
		void (*func)(struct Usb_DevData *, SetupPacket *)) {
	InstancePtr->Chapter9 = func;
}

static inline void Usbd_set_rsthandler(
		struct dwc2_udc *InstancePtr,
		void (*func)(struct Usb_DevData *)) {
	InstancePtr->ResetIntrHandler = func;
}

static inline void Usbd_set_disconnect(
		struct dwc2_udc *InstancePtr,
		void (*func)(struct Usb_DevData *)) {
	InstancePtr->DisconnectIntrHandler = func;
}

void Usbd_SetEpHandler(struct dwc2_udc *InstancePtr, u8 Epnum,
					u8 Dir, void (*Handler)(void *, u32, u32));

Usbd_Config *Usbd_LookupConfig(u16 DeviceId);

s32 Usbd_IsSuperSpeed(struct dwc2_udc *InstancePtr);

void Usbd_SetSpeed(void *InstancePtr, u32 Speed);
void Usbd_SetTestMode(void *InstancePtr, u32 testMode);
void Usbd_EnableEvtIntr(void *InstancePtr,u32 Mask);
void  Usbd_Start();


/*lint -restore*/
#endif
