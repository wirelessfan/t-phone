/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dw_usbd_hal.c
Description : DesignWare USB device hardware abstraction.
History:
***************************************************************************/

#include "dw_usbd_hal.h"
#include "basic_state.h"
#include "usb_def.h"
#include "dw_usb2_reg.h"

//=====================================usb Device Wrapper Api==============================================
/*lint -save -e**/
void Usbd_SetEpHandler(struct dwc2_udc *InstancePtr, u8 Epnum,
			u8 Dir, void (*Handler)(void *, u32, u32))
{
	struct dwc2_ep_state *Ept;

	if (Epnum >= USB_EP_MAX_NUM) return ; 
	if (Epnum == 0)
	{
		if (Dir == DW_USB_EP_DIR_IN)
		{
			Ept = &InstancePtr->in_ep[Epnum];
		} else {
			Ept = &InstancePtr->out_ep[Epnum];	
		}
	} else {

		if (Dir == DW_USB_EP_DIR_IN)
		{
			Ept = &InstancePtr->in_ep[Epnum];
		} else {
			Ept = &InstancePtr->out_ep[Epnum];
		}
	}

	Ept->Handler = (void (*)(void *, u32, u32))Handler;
}


			
Usbd_Config *Usbd_LookupConfig(u16 DeviceId)
{
	return (Usbd_Config *)(getUsbd_config());
}



s32 Usbd_IsSuperSpeed(struct dwc2_udc *InstancePtr)
{

	if (InstancePtr->AppData->Speed != USB_SPEED_SUPER) {
		return (s32)XST_FAILURE;
	}

	return (s32)XST_SUCCESS;
}

void Usbd_SetTestMode(void *InstancePtr, u32 testMode)
{
	u32	RegVal;

	RegVal = USB_OTG_DEV->DCTL;

	RegVal &= ~(RegVal);
	RegVal |= testMode;

	USB_OTG_DEV->DCTL = RegVal;

}


void Usbd_SetSpeed(void *InstancePtr, u32 Speed)
{
	u32	RegVal;

	RegVal = USB_OTG_DEV->DCFG;

	RegVal &= ~(USB_DCFG_SPEED_MASK);
	RegVal |= Speed;

	USB_OTG_DEV->DCFG = RegVal;
}

void Usbd_EnableEvtIntr(void *InstancePtr,u32 Mask)
{

}

void  Usbd_Start()
{
    USB_OTG_DEV->DCTL &= ~USB_OTG_DCTL_SDIS;
}

/*lint -restore*/
