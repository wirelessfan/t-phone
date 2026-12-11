/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_wrapper.c
Description : U560 USB device controller adapter.
History:
***************************************************************************/

/***************************** Include Files *********************************/
#include <string.h>
#include <usb_wrapper.h>
#include "basic_state.h"
#include "usb_def.h"
#include "dw_usb2_reg.h"
#include "mem_share.h"

#ifdef ZYNQ_ARM
#include "trace_util.h"
#endif

/*lint -save -e**/
/************************** Variable Definitions *****************************/
extern struct dwc2_udc g_dwc2_udc;

/* ------------------------------------------------------------------------- *
 * Device wrapper helpers, previously in dw_usbd_hal.c/h.  They are private
 * to this adapter: the register sequences stay here and the core no longer
 * exposes a second abstraction layer for them.
 * ------------------------------------------------------------------------- */
static inline void *Usbd_get_drvdata(struct dwc2_udc *InstancePtr)
{
    return InstancePtr->data_ptr;
}

static inline void Usbd_set_drvdata(struct dwc2_udc *InstancePtr, void *data)
{
    InstancePtr->data_ptr = data;
}

static inline void Usbd_set_ch9handler(struct dwc2_udc *InstancePtr,
        void (*func)(struct Usb_DevData *, SetupPacket *))
{
    InstancePtr->Chapter9 = func;
}

static inline void Usbd_set_rsthandler(struct dwc2_udc *InstancePtr,
        void (*func)(struct Usb_DevData *))
{
    InstancePtr->ResetIntrHandler = func;
}

static inline void Usbd_set_disconnect(struct dwc2_udc *InstancePtr,
        void (*func)(struct Usb_DevData *))
{
    InstancePtr->DisconnectIntrHandler = func;
}

Usbd_Config *Usbd_LookupConfig(u16 DeviceId)
{
    (void)DeviceId;
    return (Usbd_Config *)getUsbd_config();
}

void Usbd_SetEpHandler(struct dwc2_udc *InstancePtr, u8 Epnum,
        u8 Dir, void (*Handler)(void *, u32, u32))
{
    struct dwc2_ep_state *Ept;

    if (Epnum >= USB_EP_MAX_NUM) return;
    Ept = (Dir == DW_USB_EP_DIR_IN) ? &InstancePtr->in_ep[Epnum]
                                    : &InstancePtr->out_ep[Epnum];
    Ept->Handler = (void (*)(void *, u32, u32))Handler;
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
    u32 RegVal;
    (void)InstancePtr;

    RegVal = USB_OTG_DEV->DCTL;
    RegVal &= ~(RegVal);
    RegVal |= testMode;
    USB_OTG_DEV->DCTL = RegVal;
}

void Usbd_SetSpeed(void *InstancePtr, u32 Speed)
{
    u32 RegVal;
    (void)InstancePtr;

    RegVal = USB_OTG_DEV->DCFG;
    RegVal &= ~(USB_DCFG_SPEED_MASK);
    RegVal |= Speed;
    USB_OTG_DEV->DCFG = RegVal;
}

void Usbd_EnableEvtIntr(void *InstancePtr, u32 Mask)
{
    (void)InstancePtr;
    (void)Mask;
}

void Usbd_Start(void)
{
    USB_OTG_DEV->DCTL &= ~USB_OTG_DCTL_SDIS;
}


/************************** Function Prototypes ******************************/
Usb_Config* LookupConfig(u16 DeviceId)
{
	return Usbd_LookupConfig(DeviceId);
}


s32 CfgInitialize(struct Usb_DevData *InstancePtr,
			Usb_Config *ConfigPtr, u32 BaseAddress)
{
	memset((void *)&g_dwc2_udc,0,sizeof(g_dwc2_udc));
	g_dwc2_udc.AppData = InstancePtr;
	InstancePtr->PrivateData = (void *)&g_dwc2_udc;

	return usb_dc_init(0);
}


s32 CfgInitializeButHw(struct Usb_DevData *InstancePtr,
			Usb_Config *ConfigPtr, u32 BaseAddress)
{
	memset((void *)&g_dwc2_udc,0,sizeof(g_dwc2_udc));
	g_dwc2_udc.AppData = InstancePtr;
	InstancePtr->PrivateData = (void *)&g_dwc2_udc;

	return 0;
}

void SetInstanceDummyCfg(void *InstancePtr)
{
    g_dwc2_udc.ResetDummyTst = 0x1;
}

u32 GetInstanceEnumCfg(void *InstancePtr)
{
    return g_dwc2_udc.ResetState;
}

void SetInstanceEnumCfg(void *InstancePtr)
{
	g_dwc2_udc.ResetState = RST_USB_PLUG;
}

void Usbd_Rst_Disconnect(void *InstancePtr)
{
    usbd_rst_disconnect();
}

void Usbd_Rst_Connect(void *InstancePtr)
{
    usbd_rst_connect();
}

void Usbd_Reconnect(void)
{
    usbd_reconnect();
}

void Usbd_Unplug_Reconnect(void)
{
    usbd_unplug_reconnect();
}

void SetInstanceHandler(void *InstancePtr,void (*Handler)(void *))
{
    g_dwc2_udc.ResetUpperCallBack = Handler;
}

void Set_Ch9Handler(
		void *InstancePtr,
		void (*func)(struct Usb_DevData *, SetupPacket *))
{
	Usbd_set_ch9handler((struct dwc2_udc *)InstancePtr, func);
}

void Set_RstHandler(void *InstancePtr, void (*func)(struct Usb_DevData *))
{
	Usbd_set_rsthandler((struct dwc2_udc *)InstancePtr, func);
}

void Set_Disconnect(void *InstancePtr, void (*func)(struct Usb_DevData *))
{
	Usbd_set_disconnect((struct dwc2_udc *)InstancePtr, func);
}

void Set_Usb_EnumStag(void)
{
	g_dwc2_udc.EnumStag = 0xABCD;
}

uint16_t  Get_Usb_Os_Plat(void)
{
    return g_dwc2_udc.Os;
}

void EpConfigure(void *UsbInstance, u8 EndpointNo, u8 dir, u32 Type)
{
	(void)UsbInstance;
	(void)EndpointNo;
	(void)dir;
	(void)Type;
}

s32 ConfigureDevice(void *UsbInstance, u8 *MemPtr, u32 memSize)
{
	(void)UsbInstance;
	(void)MemPtr;
	(void)memSize;
	return XST_SUCCESS;
}

void SetEpHandler(void *InstancePtr, u8 Epnum,
			u8 Dir, void (*Handler)(void *, u32, u32))
{
	Usbd_SetEpHandler((struct dwc2_udc *)InstancePtr, Epnum, Dir, Handler);
}

s32 Usb_Start(void *InstancePtr)
{
    if (usb_dc_faulted()) return XST_FAILURE;
	Usbd_Start();
	return XST_SUCCESS;
}


s32 Usb_ReadSetupPasktet( )
{
    g_dwc2_udc.pp_setup_sel = !g_dwc2_udc.pp_setup_sel;
    g_dwc2_udc.setup = g_dwc2_udc.pp_setup[g_dwc2_udc.pp_setup_sel];
    memset(g_dwc2_udc.setup, 0, sizeof(SetupPacket));
	dwc2_ep0_start_read_setup((u8 *)g_dwc2_udc.setup);
	return XST_SUCCESS;
}


void *Get_DrvData(void *InstancePtr)
{
	return Usbd_get_drvdata((struct dwc2_udc *)InstancePtr);
}

void Set_DrvData(void *InstancePtr, void *data)
{
	Usbd_set_drvdata((struct dwc2_udc *)InstancePtr, data);
}

s32 IsEpStalled(void *InstancePtr, u8 Epnum, u8 Dir)
{
	return usbd_ep_is_stalled((struct dwc2_udc *)InstancePtr, Epnum | (Dir ? USB_DIR_IN : 0U), Dir);
}

void EpClearStall(void *InstancePtr, u8 Epnum, u8 Dir)
{
	usbd_ep_clear_stall(Epnum | (Dir ? USB_DIR_IN : 0U));
}

u32 EpIsBusy(u8 Epnum)
{
    return  usbd_ep_status(Epnum);

}

s32 EpEnable(void *InstancePtr, u8 UsbEpNum, u8 Dir, u16 Maxsize, u8 Type)
{
	struct usbd_endpoint_cfg ep_cfg;
	ep_cfg.ep_mps = Maxsize;
	ep_cfg.ep_type = Type;

	if (Dir == USB_EP_DIR_OUT) {
		ep_cfg.ep_addr = UsbEpNum;
	} else {
		ep_cfg.ep_addr = UsbEpNum | USB_ENDP_DIR_MASK;
	}
	
	return usbd_ep_open(&ep_cfg);
}

s32 EpDisable(void *InstancePtr, u8 UsbEpNum, u8 Dir)
{
	return usbd_ep_close(UsbEpNum | (Dir ? USB_DIR_IN : 0U));
}


void Ep0SendStateInit(void *BufferPtr, uint32_t BufferLen)
{
    if (BufferLen == 0)
    {
        g_dwc2_udc.Ep0State = (uint8_t)USB_CTL_STATUS_IN;

    } else {

		if (USING_DESC_DMA)
		{
			g_dwc2_udc.Ep0State = (uint8_t)USB_CTL_LAST_DATA_IN;

		}
		else
		{
	        if (BufferLen > USB_CTRL_EP_MPS)
	            g_dwc2_udc.Ep0State = (uint8_t)USB_CTL_DATA_IN;
	        else
	            g_dwc2_udc.Ep0State = (uint8_t)USB_CTL_LAST_DATA_IN;

	        if (BufferLen % USB_CTRL_EP_MPS == 0) 
	    	{
	    		g_dwc2_udc.Ep0_zlp = 1;
	    	}
		}

    }

    g_dwc2_udc.Ep0_databuf = BufferPtr;
	g_dwc2_udc.Ep0_remainsize = BufferLen;

}


void Ep0RecvStateInit(void *BufferPtr, uint32_t BufferLen)
{
    if (BufferLen == 0)
    {
        g_dwc2_udc.Ep0State = (uint8_t)USB_CTL_STATUS_OUT;
    } else {

		if (USING_DESC_DMA)
		{
			if (BufferLen > USB_CTRL_EP_MPS)
			{
				g_dwc2_udc.Ep0State = (uint8_t)USB_CTL_DATA_OUT;
			} else {
				g_dwc2_udc.Ep0State = (uint8_t)USB_CTL_LAST_DATA_OUT;
			}
		}
		else
		{
			if (BufferLen > USB_CTRL_EP_MPS)
			{
				g_dwc2_udc.Ep0State = (uint8_t)USB_CTL_DATA_OUT;
			} else {
				g_dwc2_udc.Ep0State = (uint8_t)USB_CTL_LAST_DATA_OUT;
			}

		}

    }
    
	g_dwc2_udc.Ep0_databuf = BufferPtr;
	g_dwc2_udc.Ep0_remainsize = BufferLen;
		
}

void Ep0SwitchInStatus(){}



s32 EpBufferSubmitSg(void *InstancePtr, u8 UsbEp, const usbd_sg_request *request)
{
    (void)InstancePtr;
    if (!chip_is_ap_usb_owner(getChipCommonMemShrCtrl())) return XST_FAILURE;
    return usbd_ep_submit_sg(UsbEp, request);
}

s32 EpBufferSend_Queue(void *InstancePtr, u8 UsbEp, usb_request_cb * urb)
{
	if (!chip_is_ap_usb_owner(getChipCommonMemShrCtrl())) {
		return (s32)XST_FAILURE;
	}

	return usbd_ep_start_write_sg(UsbEp, urb);
}

s32 EpBufferSend(void *InstancePtr, u8 UsbEp,
			u8 *BufferPtr, u32 BufferLen)
{
	if (USING_DESC_DMA)
	{
		usb_request_cb urb;
		urb.callback_para = NULL;
		urb.data = BufferPtr;
		urb.size = BufferLen;
		urb.last_flag = 1;

		if (!chip_is_ap_usb_owner(getChipCommonMemShrCtrl())) {
			return (s32)XST_FAILURE;
		}

		return usbd_ep_start_write_sg(UsbEp,&urb);

	}
	else
	{
		if (!chip_is_ap_usb_owner(getChipCommonMemShrCtrl())) {
			return (s32)XST_FAILURE;
		}

		return usbd_ep_start_write(UsbEp, BufferPtr, BufferLen);
	}

}



s32 EpBufferRecv(void *InstancePtr, u8 UsbEp,
				u8 *BufferPtr, u32 Length)
{

	if (USING_DESC_DMA)
	{
		usb_request_cb urb;
		urb.callback_para = NULL;
		urb.data = BufferPtr;
		urb.size = ((UsbEp == 0) && (Length > USB_CTRL_EP_MPS)) ? USB_CTRL_EP_MPS : Length;
		urb.last_flag = 1;
		
		return usbd_ep_start_read_sg(UsbEp,&urb);

	}
	else
	{
		return usbd_ep_start_read(UsbEp,BufferPtr, Length);
	}

}

void EpSetStall(void *InstancePtr, u8 Epnum, u8 Dir)
{
	usbd_ep_set_stall(Epnum | (Dir ? USB_DIR_IN : 0U));
}

void SetBits(void *InstancePtr, u32 TestSel)
{
	(void)InstancePtr;
	(void)TestSel;
}

s32 SetDeviceAddress(void *InstancePtr, u16 Addr)
{
	return usbd_set_address((u8)Addr);
}

s32 SetU1SleepTimeout(void *InstancePtr, u8 Sleep)
{
	return 0;
}

s32 SetU2SleepTimeout(void *InstancePtr, u8 Sleep)
{
	return 0;
}

s32 AcceptU1U2Sleep(void *InstancePtr)
{
	return 0;

}

s32 U1SleepEnable(void *InstancePtr)
{
	return 0;
}

s32 U2SleepEnable(void *InstancePtr)
{
	return 0;
}

s32 U1SleepDisable(void *InstancePtr)
{
	return 0;
}

s32 U2SleepDisable(void *InstancePtr)
{
	return 0;
}


void Usb_SetSpeed(void *InstancePtr, u32 Speed)
{
	Usbd_SetSpeed(InstancePtr, Speed);
}

void Usb_SetTestMode(void *InstancePtr, u32 test_mode)
{
	Usbd_SetTestMode(InstancePtr,test_mode);
}


/****************************************************************************/
/**
* Handler called from polled mode for handling usb events
*
* @param	InstancePtr is a pointer to the XUsbPsu instance.
*
* @return	None.
*
* @note		None.
*
*****************************************************************************/
void UsbPollHandler(void *InstancePtr)
{
	USBD_IRQHandler();
}

/****************************************************************************/
/**
* Enables the events specified in the mask
*
* @param	InstancePtr is a pointer to the XUsbPsu instance.
*
* @return	None.
*
* @note		None.
*
*****************************************************************************/
void UsbEnableEvent(void *InstancePtr, u32 Mask)
{
	Usbd_EnableEvtIntr(InstancePtr, Mask);
}

/****************************************************************************/
/**
* Sets speed of the Core for connecting to Host
*
* @param	InstancePtr is a pointer to the Usb_DevData instance.
*
* @return	XST_SUCCESS else XST_FAILURE
*
* @note		None.
*
*****************************************************************************/
s32 IsSuperSpeed(struct Usb_DevData *InstancePtr)
{
	return Usbd_IsSuperSpeed((struct dwc2_udc *)InstancePtr->PrivateData);
}

/****************************************************************************/
/**
* Set the Config state
*
* @param	InstancePtr is a private member of Usb_DevData instance.
* @param	Flag is the config value.
*
* @return	None.
*
* @note		None.
*
*****************************************************************************/
void SetConfigDone(void *InstancePtr, u8 Flag)
{
	((struct dwc2_udc *)InstancePtr)->IsConfigDone = Flag;
}

/****************************************************************************/
/**
* Get the Config state
*
* @param	InstancePtr is a private member of Usb_DevData instance.
*
* @return	Current configuration value
*
* @note		None.
*
*****************************************************************************/
u8 GetConfigDone(void *InstancePtr)
{
	return (((struct dwc2_udc *)InstancePtr)->IsConfigDone);
}

void Ep0StallRestart(void *InstancePtr)
{
	usbd_ep_set_stall(0);
}

u32 GetUsbdStartState(void)
{
	return g_dwc2_udc.StartChck;
}

void StopTransfer(void *InstancePtr, u8 EpNum, u8 Dir)
{
	
}

s32 EpBufferSend2(void *InstancePtr, u8 UsbEp,
			u8 *BufferPtr, u32 BufferLen)
{
	if (UsbEp == 0 && BufferLen == 0)
		return XST_SUCCESS;
	else
		return usbd_ep_start_write(UsbEp, BufferPtr, BufferLen);

}

s32 EpBufferSendRetry(void *InstancePtr, u8 UsbEp, u32 pageIdx,
		 u8 *BufferPtr, u32 BufferLen)
{
    s32 result =0;
    
#ifdef ZYNQ_ARM

    TRC_HANDLE_INFO * trcHandleInfoPtr = getTrcHandleInfoPtr();
    //TRACE_CELL_MSG * cellPtr;

    //cellPtr = &trcHandleInfoPtr->trcCell;


    result = EpBufferSend2(InstancePtr, UsbEp, BufferPtr, BufferLen);
    //usbTraceRecord(STC_getLoCnt(), USB_SEND_BUFF,UsbEp,  cellPtr->tbytes, pageIdx);

#endif

    if(result != XST_SUCCESS)
    {
        //will not go here
    }
    return result;


}

u32 EpSendStateCheck(void *InstancePtr,u8 UsbEp)
{
    return XST_FAILURE; 
}

/*lint -restore*/

