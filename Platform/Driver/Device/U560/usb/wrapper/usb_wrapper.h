/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_wrapper.h
Description : U560 USB device controller adapter.
History:
***************************************************************************/

/******************************************************************************
* Copyright (C) 2017 - 2020 Xilinx, Inc.  All rights reserved.
* SPDX-License-Identifier: MIT
 ******************************************************************************/

/*****************************************************************************/
/**
 *
 * @file xusb_wrapper.h
 *
 * This file contains declarations for USBPSU Driver wrappers.
 *
 * <pre>
 * MODIFICATION HISTORY:
 *
 * Ver   Who  	Date     Changes
 * ----- ---- 	-------- -------------------------------------------------------
 *  1.0  BK	12/01/18 First release
 *	 MYK	12/01/18 Added hibernation support for device mode
 *	 vak	22/01/18 Added Microblaze support for usbpsu driver
 *	 vak	13/03/18 Moved the setup interrupt system calls from driver to
 *			 example.
 *  1.5  vak	02/06/19 Add UsbPollHandler and UsbEnableEvent API's
 *  1.7  pm	02/03/20 Add closure bracket for "extern c" c++ compilation
 *
 * </pre>
 *
 *****************************************************************************/

#ifndef _USB_WRAPPER_H  /* Prevent circular inclusions */
#define _USB_WRAPPER_H  /* by using protection macros  */

#ifdef __cplusplus
extern "C" {
#endif

/***************************** Include Files ********************************/
#include "dw_usbd_core.h"
#include "dw_usb2_hw.h"
#include "usb_def.h"

/************************** Constant Definitions ****************************/
#define USB_DEVICE_ID		0
#define	USB_INT_ID			USB_DEV_INT_ID


#define USB_EP_DIR_IN		DW_USB_EP_DIR_IN
#define USB_EP_DIR_OUT		DW_USB_EP_DIR_OUT

#define USB_DIR_OUT			0U		/* to device */
#define USB_DIR_IN			0x80U	/* to host */


/**
 * @name Endpoint Type
 * @{
 */
#define USB_EP_TYPE_CONTROL				0
#define USB_EP_TYPE_ISOCHRONOUS			1
#define USB_EP_TYPE_BULK				2
#define USB_EP_TYPE_INTERRUPT			3
/* @} */

#define USB_ENDPOINT_NUMBER_MASK        0x0f    /* in bEndpointAddress */
#define USB_ENDPOINT_DIR_MASK           0x80

/*
 * Device States
 */
#define	USB_STATE_ATTACHED		0
#define	USB_STATE_POWERED		1
#define	USB_STATE_DEFAULT		2
#define	USB_STATE_ADDRESS		3
#define	USB_STATE_CONFIGURED	4
#define	USB_STATE_SUSPENDED		5
   
#define USB_REQ_REPLY_LEN	    512	/**< Max size of reply buffer. */

#define	USB_TEST_J				1
#define	USB_TEST_K				2
#define	USB_TEST_SE0_NAK		3
#define	USB_TEST_PACKET			4
#define	USB_TEST_FORCE_ENABLE	5

/* TODO: If we enable this macro, reconnection is failed with 2017.3 */
//#define USB_LPM_MODE			

/*
 * return Physical EP number as dwc3 mapping
 */
#define PhysicalEp(epnum, direction)	(((epnum) << 1 ) | (direction))

/**************************** Type Definitions ******************************/

/************************** Variable Definitions *****************************/

/***************** Macros (Inline Functions) Definitions *********************/
Usb_Config* LookupConfig(u16 DeviceId);
void CacheInit(void);
s32 CfgInitialize(struct Usb_DevData *InstancePtr,
			Usb_Config *ConfigPtr, u32 BaseAddress);
void Set_Ch9Handler(void *InstancePtr, void (*func)(struct Usb_DevData *, SetupPacket *)); /*lint !e49*/
void Set_RstHandler(void *InstancePtr, void (*func)(struct Usb_DevData *));
void Set_Disconnect(void *InstancePtr, void (*func)(struct Usb_DevData *));
void EpConfigure(void *UsbInstance, u8 EndpointNo, u8 dir, u32 Type);
s32 ConfigureDevice(void *UsbInstance, u8 *MemPtr, u32 memSize);
void SetEpHandler(void *InstancePtr, u8 Epnum,
			u8 Dir, void (*Handler)(void *, u32, u32));
s32 Usb_Start(void *InstancePtr);
void UsbPollHandler(void *InstancePtr);
void UsbEnableEvent(void *InstancePtr, u32 Mask);
void *Get_DrvData(void *InstancePtr);
void Set_DrvData(void *InstancePtr, void *data);
s32 IsEpStalled(void *InstancePtr, u8 Epnum, u8 Dir);
void EpClearStall(void *InstancePtr, u8 Epnum, u8 Dir);
s32 EpBufferSend(void *InstancePtr, u8 UsbEp,
			u8 *BufferPtr, u32 BufferLen);
/* Submit an already prepared independent request; no append/clean in ISR. */
s32 EpBufferSubmitSg(void *InstancePtr, u8 UsbEp, const usbd_sg_request *request);
/* Legacy SG-DMA only: append one buffer to the endpoint's descriptor list. When
 * urb->last_flag is 0 the list is only extended; the call carrying
 * last_flag == 1 programs DIEPDMA/DOEPDMA and enables the endpoint. */
s32 EpBufferSend_Queue(void *InstancePtr, u8 UsbEp, usb_request_cb * urb);
s32 EpBufferRecv(void *InstancePtr, u8 UsbEp,
				u8 *BufferPtr, u32 Length);
void EpSetStall(void *InstancePtr, u8 Epnum, u8 Dir);
void SetBits(void *InstancePtr, u32 TestSel);
s32 SetDeviceAddress(void *InstancePtr, u16 Addr);
s32 SetU1SleepTimeout(void *InstancePtr, u8 Sleep);
s32 SetU2SleepTimeout(void *InstancePtr, u8 Sleep);
s32 AcceptU1U2Sleep(void *InstancePtr);
s32 U1SleepEnable(void *InstancePtr);
s32 U2SleepEnable(void *InstancePtr);
s32 U1SleepDisable(void *InstancePtr);
s32 U2SleepDisable(void *InstancePtr);
s32 EpEnable(void *InstancePtr, u8 UsbEpNum, u8 Dir, u16 Maxsize, u8 Type);
s32 EpDisable(void *InstancePtr, u8 UsbEpNum, u8 Dir);
void Usb_SetSpeed(void *InstancePtr, u32 Speed);
s32 IsSuperSpeed(struct Usb_DevData *InstancePtr);
void SetConfigDone(void *InstancePtr, u8 Flag);
u8 GetConfigDone(void *InstancePtr);
void Ep0StallRestart(void *InstancePtr);
void StopTransfer(void *InstancePtr, u8 EpNum, u8 Dir);

s32 EpBufferSend2(void *InstancePtr, u8 UsbEp,
			u8 *BufferPtr, u32 BufferLen);

s32 EpBufferSendRetry(void *InstancePtr, u8 UsbEp, u32 pageIdx,
		 u8 *BufferPtr, u32 BufferLen);

u32 EpSendStateCheck(void *InstancePtr,u8 UsbEp);


void Ep0SendStateInit(void *BufferPtr, uint32_t BufferLen);
void Ep0RecvStateInit(void *BufferPtr, uint32_t BufferLen);
void Ep0SwitchInStatus();
s32 CfgInitializeButHw(struct Usb_DevData *InstancePtr,
			Usb_Config *ConfigPtr, u32 BaseAddress);
void SetInstanceDummyCfg(void *InstancePtr);
void SetInstanceHandler(void *InstancePtr,void (*Handler)(void *));
u32 GetInstanceEnumCfg(void *InstancePtr);
void Usbd_Rst_Disconnect(void *InstancePtr);
void Usbd_Rst_Connect(void *InstancePtr);
void Usbd_Unplug_Reconnect(void);
void Usbd_Reconnect(void);
void Set_Usb_HostEvt(void);
uint16_t  Get_Usb_Os_Plat(void);
u32 GetUsbdStartState(void);
u32 EpIsBusy(u8 Epnum);
void Usb_SetTestMode(void *InstancePtr, u32 test_mode);
void SetInstanceEnumCfg(void *InstancePtr);




#ifdef __cplusplus
}
#endif

#endif  /* End of protection macro. */
/** @} */
