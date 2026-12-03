/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_ch9.c
Description : USB Chapter 9 device request handling.
History:
***************************************************************************/

#include "usb_function.h"
/***************************** Include Files *********************************/
#include <string.h>

#include "basic_io.h"
#include "basic_state.h"
#include "platform_config.h"
#include "usb_cdc_handle.h"
#include "usb_ch9.h"
#include "usb_ch9_desc.h"
#include "usb_rndis_core.h"
#include "usb_ecm_core.h"

#define  Xil_AssertVoid(x)   {}

/************************** Constant Definitions *****************************/

/**************************** Type Definitions *******************************/

/***************** Macros (Inline Functions) Definitions *********************/

/************************** Function Prototypes ******************************/
static void Usb_StdDevReq(struct Usb_DevData *InstancePtr,
                                SetupPacket *SetupData);

/*****************************************************************************/
/**
* This function handles a Setup Data packet from the host.
*
* @param    InstancePtr is a pointer to Usb_DevData instance of the controller.
* @param    SetupData is the structure containing the setup request.
*
* @return    None.
*
* @note        None.
*
******************************************************************************/
extern void Set_Usb_EnumStag(void);

void Ch9Handler(struct Usb_DevData *InstancePtr,
            SetupPacket *SetupData)
{
    /* Every SETUP aborts the previous function's control transfer. */
    usbCtrlClassType = TYPE_NONE;
    if (usb_function_setup(InstancePtr, SetupData)) return;
    switch (SetupData->bRequestType & USB_REQ_TYPE_MASK) {
    case USB_CMD_STDREQ:
        Set_Usb_EnumStag();
        Usb_StdDevReq(InstancePtr, SetupData);
        break;

    case USB_CMD_CLASSREQ:
        Ep0StallRestart(InstancePtr->PrivateData);
        break;

    case USB_CMD_VENDREQ:

#ifdef CH9_DEBUG
        io_printf("vendor request %x\n", SetupData->bRequest);
#endif
        break;

    default:
        /* Stall on Endpoint 0 */
#ifdef CH9_DEBUG
        io_printf("unknown class req, stalling at %s\n", __func__);
#endif
        EpSetStall(InstancePtr->PrivateData, 0, USB_EP_DIR_OUT);
        break;
    }

}

/*****************************************************************************/
/**
* This function handles a standard device request.
*
* @param    InstancePtr is a pointer to Usb_DevData instance of the controller.
* @param    SetupData is a pointer to the data structure containing the
*            setup request.
*
* @return    None.
*
* @note        None.
*
******************************************************************************/
static void Usb_StdDevReq(struct Usb_DevData *InstancePtr,
                  SetupPacket *SetupData)
{
    static u8 TmpBuffer[10];  /* when used by soc need uncache memory */

    s32 Status;
    u8 Error = 0;
    u32 ReplyLen;
    u32 TotalLen;
    USBCH9_DATA *usb_data =
            (USBCH9_DATA *)Get_DrvData(InstancePtr->PrivateData);
    u8 EpNum = SetupData->wIndex & USB_ENDPOINT_NUMBER_MASK;
    USB_HANDLE_INFO *usbHandleInfoPtr = &UsbHandleInfo;
    u8 *ReplyBuf = usbHandleInfoPtr->Reply;
    /*
     * Direction -- USB_EP_DIR_IN or USB_EP_DIR_OUT
     */
    u8 Direction = !!(SetupData->wIndex & USB_ENDPOINT_DIR_MASK);

    Xil_AssertVoid(InstancePtr != NULL);
    Xil_AssertVoid(SetupData != NULL);

    /* Check that the requested reply length is not bigger than our reply
     * buffer. This should never happen...
     */
    if (SetupData->wLength > USB_REQ_REPLY_LEN
        && SetupData->bRequest != USB_REQ_GET_DESCRIPTOR) {
        configASSERT(0);
        return;
    }

    switch (SetupData->bRequest) {

    case USB_REQ_GET_STATUS:

        switch (SetupData->bRequestType & USB_STATUS_MASK) {
        case USB_STATUS_DEVICE:
#ifdef CH9_DEBUG
            io_printf("GET STATUS DEVICE\r\n");
#endif
            /* It seems we do not have to worry about zeroing out
             * the rest of the reply buffer even though we are only
             * using the first two bytes.
             */
            *((u16 *)&usbHandleInfoPtr->Reply[0]) = 0x0100;
            break;

        case USB_STATUS_INTERFACE:
#ifdef CH9_DEBUG
            io_printf("GET STATUS INTERFACE\r\n");
#endif
            *((u16 *)&usbHandleInfoPtr->Reply[0]) = 0x0;
            break;

        case USB_STATUS_ENDPOINT:
#ifdef CH9_DEBUG
            io_printf("GET STATUS ENDPOINT\r\n");
#endif
            *((u16 *)&usbHandleInfoPtr->Reply[0]) =
                    IsEpStalled(InstancePtr->PrivateData, EpNum, Direction);
            break;

        default:
#ifdef CH9_DEBUG
            io_printf("unknown request for status %x\r\n",
                SetupData->bRequestType);
#endif
            break;
        }

#ifdef CONFIG_PLATFORM_CHIP
        Ep0SendStateInit(usbHandleInfoPtr->Reply, SetupData->wLength);
#endif
        Status = EpBufferSend(InstancePtr->PrivateData, 0,
                        usbHandleInfoPtr->Reply, SetupData->wLength);
        if (XST_SUCCESS != Status) {
            for (;;);
        }
        break;

    case USB_REQ_SET_ADDRESS:

        /* With bit 24 set the address value is held in a shadow
         * register until the status phase is acked. At which point it
         * address value is written into the address register.
         */
        SetDeviceAddress(InstancePtr->PrivateData, SetupData->wValue);
        InstancePtr->State = USB_STATE_ADDRESS;
#ifdef CH9_DEBUG
        io_printf("usb enum: SET_ADDRESS %d\r\n", SetupData->wValue);
#endif

#ifdef CONFIG_PLATFORM_CHIP
        Ep0SendStateInit(NULL, 0);
#endif
        EpBufferSend(InstancePtr->PrivateData, 0, NULL, 0);
        break;

    case USB_REQ_GET_INTERFACE:
#ifdef CH9_DEBUG
        io_printf("GET INTERFACE %d/%d/%d\r\n",
            SetupData->wIndex, SetupData->wLength, 0);
#endif
        break;

    case USB_REQ_GET_DESCRIPTOR:
        /* Get descriptor type. */
        switch ((SetupData->wValue >> 8) & 0xff) {

        case USB_TYPE_DEVICE_DESC:
        case USB_TYPE_DEVICE_QUALIFIER:
            /*
             * Set up the reply buffer with the device descriptor
             * data.
             */
            TotalLen = usb_data->ch9_func.
                    Usb_Ch9SetupDevDescReply(
                        InstancePtr, ReplyBuf,
                        USB_REQ_REPLY_LEN);

            ReplyLen = TotalLen > SetupData->wLength ?
                        SetupData->wLength : TotalLen;
#ifdef CH9_DEBUG
            io_printf("usb enum: GET_DEV_DESC %d/%d (total=%d)\r\n",
                        ReplyLen, SetupData->wLength, TotalLen);
#endif
            if (((SetupData->wValue >> 8) & 0xff) ==
                    USB_TYPE_DEVICE_QUALIFIER) {
                ReplyBuf[0] = (u8)ReplyLen;
                ReplyBuf[1] = (u8)0x6;
                ReplyBuf[2] = (u8)0x0;
                ReplyBuf[3] = (u8)0x2;
                ReplyBuf[4] = (u8)0xFF;
                ReplyBuf[5] = (u8)0x00;
                ReplyBuf[6] = (u8)0x0;
                ReplyBuf[7] = (u8)0x10;
                ReplyBuf[8] = (u8)0;
                ReplyBuf[9] = (u8)0x0;
            }
#ifdef CONFIG_PLATFORM_CHIP
            Ep0SendStateInit(ReplyBuf, ReplyLen);
#endif
            Status = EpBufferSend(InstancePtr->PrivateData, 0,
                    ReplyBuf, ReplyLen);
            if (XST_SUCCESS != Status) {
                /* Failure case needs to be handled */
                for (;;);
            }
            break;

        case USB_TYPE_CONFIG_DESC:
            /* Set up the reply buffer with the configuration
             * descriptor data.
             */
            TotalLen = usb_data->ch9_func.
                    Usb_Ch9SetupCfgDescReply(
                        InstancePtr, usbHandleInfoPtr->Reply,
                        USB_REQ_REPLY_LEN);
            ReplyLen = TotalLen > SetupData->wLength ?
                        SetupData->wLength : TotalLen;
#ifdef CH9_DEBUG
            io_printf("usb enum: GET_CFG_DESC %d/%d (total=%d)\r\n",
                   ReplyLen, SetupData->wLength, TotalLen);
#endif
#ifdef CONFIG_PLATFORM_CHIP
            Ep0SendStateInit(usbHandleInfoPtr->Reply, ReplyLen);
#endif
            Status = EpBufferSend(InstancePtr->PrivateData, 0,
                            usbHandleInfoPtr->Reply, ReplyLen);
            if (XST_SUCCESS != Status) {
                /* Failure case needs to be handled */
                for (;;);
            }
            break;

        case USB_TYPE_STRING_DESC:
            /* Set up the reply buffer with the configuration
             * descriptor data.
             */
            ReplyLen = usb_data->ch9_func.
                    Usb_Ch9SetupStrDescReply(
                        InstancePtr, usbHandleInfoPtr->Reply, 128,
                        SetupData->wValue & 0xFF);
#ifdef CH9_DEBUG
            (void)ReplyLen;
#endif
            ReplyLen = ReplyLen > SetupData->wLength ?
                        SetupData->wLength : ReplyLen;
#ifdef CONFIG_PLATFORM_CHIP
            Ep0SendStateInit(usbHandleInfoPtr->Reply, ReplyLen);
#endif
            Status = EpBufferSend(InstancePtr->PrivateData, 0,
                            usbHandleInfoPtr->Reply, ReplyLen);
            if (XST_SUCCESS != Status) {
                /* Failure case needs to be handled */
                for (;;);
            }
            break;

        case USB_TYPE_BOS_DESC:
            /* Set up the reply buffer with the BOS descriptor
             * data.
             */
            ReplyLen = usb_data->ch9_func.
                    Usb_Ch9SetupBosDescReply(usbHandleInfoPtr->Reply,
                            USB_REQ_REPLY_LEN);
#ifdef CH9_DEBUG
            io_printf("GET BOS DESC %d/%d\r\n", ReplyLen,
                   SetupData->wLength);
#endif
            ReplyLen = ReplyLen > SetupData->wLength ?
                        SetupData->wLength : ReplyLen;
#ifdef CONFIG_PLATFORM_CHIP
            Ep0SendStateInit(usbHandleInfoPtr->Reply, ReplyLen);
#endif
            Status = EpBufferSend(InstancePtr->PrivateData, 0,
                            usbHandleInfoPtr->Reply, ReplyLen);
            if (XST_SUCCESS != Status) {
                /* Failure case needs to be handled */
                for (;;);
            }
            break;

        default:
            if (usb_data->ch9_func.Usb_GetDescReply) {
                /* send any class dependent descriptors */
                ReplyLen = usb_data->ch9_func.Usb_GetDescReply(InstancePtr,
                                    SetupData, usbHandleInfoPtr->Reply);
                if (ReplyLen == 0) {
                    Error = 1;
                } else {
#ifdef CONFIG_PLATFORM_CHIP
                    Ep0SendStateInit(usbHandleInfoPtr->Reply, ReplyLen);
#endif
                    Status = EpBufferSend(InstancePtr->PrivateData, 0,
                                    usbHandleInfoPtr->Reply, ReplyLen);
                    if (XST_SUCCESS != Status) {
                        /* Failure case needs to be handled */
                        for (;;);
                    }
                }
            } else {
                Error = 1;
            }
            break;
        }
        break;

    case USB_REQ_SET_CONFIGURATION:

#ifdef CH9_DEBUG
        io_printf("usb enum: SET_CONFIG %d\r\n", SetupData->wValue);
#endif

        if (InstancePtr->Speed == USB_SPEED_SUPER) {
#ifdef USB_LPM_MODE
            AcceptU1U2Sleep(InstancePtr->PrivateData);
#endif
        }

        if (usb_data->ch9_func.Usb_SetConfigurationApp(InstancePtr, SetupData) != XST_SUCCESS) {
            Ep0StallRestart(InstancePtr->PrivateData);
            return;
        }

#ifdef CONFIG_PLATFORM_CHIP
        Ep0SendStateInit(NULL, 0);
#endif
        EpBufferSend(InstancePtr->PrivateData, 0, NULL, 0);
        break;

    case USB_REQ_GET_CONFIGURATION:
#ifdef CH9_DEBUG
        io_printf("GET CONFIGURATION\r\n");
#endif
        /* When we run CV test suite application in Windows, need to
         * add GET_CONFIGURATION command to pass test suite
         */
        *((u8 *)&usbHandleInfoPtr->Reply[0]) =
                GetConfigDone(InstancePtr->PrivateData);
#ifdef CONFIG_PLATFORM_CHIP
        Ep0SendStateInit(usbHandleInfoPtr->Reply, SetupData->wLength);
#endif
        Status = EpBufferSend(InstancePtr->PrivateData, 0,
                        usbHandleInfoPtr->Reply, SetupData->wLength);
        if (XST_SUCCESS != Status) {
            for (;;);
        }
        break;

    case USB_REQ_CLEAR_FEATURE:
#ifdef CH9_DEBUG
        io_printf("CLEAR FEATURE\r\n");
#endif
        switch (SetupData->bRequestType & USB_STATUS_MASK) {
        case USB_STATUS_ENDPOINT:
            if (SetupData->wValue == USB_ENDPOINT_HALT) {
                EpClearStall(InstancePtr->PrivateData, EpNum, Direction);
            }
            break;

        case USB_STATUS_DEVICE:
            if (InstancePtr->Speed == USB_SPEED_SUPER) {
                if (SetupData->wValue == USB_U1_ENABLE) {
                    U1SleepDisable(InstancePtr->PrivateData);
                } else if (SetupData->wValue == USB_U2_ENABLE) {
                    U2SleepDisable(InstancePtr->PrivateData);
                }
            }
            break;

        default:
            Error = 1;
            break;
        }

#ifdef CONFIG_PLATFORM_CHIP
        Ep0SendStateInit(NULL, 0);
#endif
        EpBufferSend(InstancePtr->PrivateData, 0, NULL, 0);
        break;

    case USB_REQ_SET_FEATURE:
#ifdef CH9_DEBUG
        io_printf("SET FEATURE\r\n");
#endif
        switch (SetupData->bRequestType & USB_STATUS_MASK) {
        case USB_STATUS_ENDPOINT:
            if (SetupData->wValue == USB_ENDPOINT_HALT) {
                EpSetStall(InstancePtr->PrivateData, EpNum, Direction);
            }

#ifdef CONFIG_PLATFORM_CHIP
            Ep0SendStateInit(NULL, 0);
#endif
            EpBufferSend(InstancePtr->PrivateData, 0, NULL, 0);
            break;

        case USB_STATUS_INTERFACE:
            /* When we run CV test suite application in Windows, need to
             * add INTRF_FUNC_SUSNPEND command to pass test suite
             */
            switch (SetupData->wValue) {
            case USB_INTRF_FUNC_SUSPEND:
                /* enable Low power suspend */
                /* enable remote wakeup */
                break;
            default:
                Error = 1;
                break;
            }
            break;

        case USB_STATUS_DEVICE:
            if (InstancePtr->Speed == USB_SPEED_SUPER) {
                if (SetupData->wValue == USB_U1_ENABLE) {
#ifdef USB_LPM_MODE
                    U1SleepEnable(InstancePtr->PrivateData);
#endif
                } else if (SetupData->wValue == USB_U2_ENABLE) {
#ifdef USB_LPM_MODE
                    U2SleepEnable(InstancePtr->PrivateData);
#endif
                }
            }

            if (SetupData->wValue == USB_TEST_MODE) {
                u32 TestSel = (SetupData->wIndex >> 8) & 0xFF;

#ifdef CONFIG_PLATFORM_CHIP
                Ep0SendStateInit(NULL, 0);
#endif
                EpBufferSend(InstancePtr->PrivateData, 0, NULL, 0);
                usleep(1000);

                switch (TestSel) {
                case USB_TEST_J:
                case USB_TEST_K:
                case USB_TEST_SE0_NAK:
                case USB_TEST_PACKET:
                case USB_TEST_FORCE_ENABLE:
                    /* Set Bits in PORTSCR */
                    SetBits(InstancePtr->PrivateData, TestSel << 16);
                    io_printf("switch to test_mode = %d \r\n", TestSel);
                    Usb_SetTestMode(InstancePtr->PrivateData, TestSel << 4);
                    break;
                default:
                    /* Unsupported test selector */
                    break;
                }
            }
            break;

        default:
            Error = 1;
            break;
        }

        break;

    case USB_REQ_SET_INTERFACE:

#ifdef CH9_DEBUG
        io_printf("SET INTERFACE %d/%d\n", SetupData->wValue, SetupData->wIndex);
#endif
        /* Call the set interface handler, if any*/
        if (usb_data->ch9_func.Usb_SetInterfaceHandler != NULL) {
            usb_data->ch9_func.Usb_SetInterfaceHandler(
                            InstancePtr, SetupData);
        }

#ifdef CONFIG_PLATFORM_CHIP
        Ep0SendStateInit(NULL, 0);
#endif
        EpBufferSend(InstancePtr->PrivateData, 0, NULL, 0);
        break;

    case USB_REQ_SET_SEL:
#ifdef CH9_DEBUG
        io_printf("SET SEL \r\n");
#endif

#ifdef CONFIG_PLATFORM_CHIP
        Ep0RecvStateInit(TmpBuffer, 6);
#endif
        EpBufferRecv(InstancePtr->PrivateData, 0, TmpBuffer, 6);
        SetU1SleepTimeout(InstancePtr->PrivateData, 0x0A);
        SetU2SleepTimeout(InstancePtr->PrivateData, 0x04);
        break;

    case USB_REQ_SET_ISOCH_DELAY:
#ifdef CH9_DEBUG
        io_printf("SET ISOCH DELAY \r\n");
#endif
        break;

    default:
#ifdef CH9_DEBUG
        io_printf("Usb_StdDevReq,default error \r\n");
#endif
        Error = 1;
        break;
    }

    /* Set the send stall bit if there was an error */
    if (Error) {
#ifdef CH9_DEBUG
        io_printf("std dev req %d/%d error, stall 0 in out\n",
            SetupData->bRequest, (SetupData->wValue >> 8) & 0xff);
#endif
        EpSetStall(InstancePtr->PrivateData, 0, USB_EP_DIR_OUT);
    }
}

/*****************************************************************************/
/**
* This function is class handler for Mass storage and is called when
* Setup packet received is for Class request(not Standard Device request)
*
* @param    InstancePtr is pointer to Usb_DevData instance.
* @param    SetupData is pointer to SetupPacket received.
*
* @return    None
*
* @note        None.
*
******************************************************************************/
void ClassReq(struct Usb_DevData *InstancePtr, SetupPacket *SetupData)
{
    Xil_AssertVoid(InstancePtr != NULL);
    Xil_AssertVoid(SetupData   != NULL);

    u8 tempdata[7] ={0x00, 0xc2, 0x01, 0x00, 0x00, 0x00, 0x08};
    USB_HANDLE_INFO *usbHandleInfoPtr = &UsbHandleInfo;

    /* ECM owns the CDC Ethernet Networking class requests; let the shared
     * VCP/RNDIS switch below handle everything else. */
    if (u560_usb_profile_uses_rndis() && u560_usb_net_is_ecm()) {
        if (usb_ecm_handle_class_req(InstancePtr, SetupData) != 0) {
            return;
        }
    }

    switch(SetupData->bRequest)
    {
        case XUSB_CDC_REQ_GET_LINE_CODING:
        {
#ifdef USB_EP0_TRACE
            io_printf("GET_LINE_CODING\r\n");
#endif
            usbCtrlClassType = TYPE_VCP;
            memcpy(usbHandleInfoPtr->xusb_cdc_line_coding,tempdata,7);

#ifdef CONFIG_PLATFORM_CHIP
            Ep0SendStateInit(usbHandleInfoPtr->xusb_cdc_line_coding,7);
#endif
            EpBufferSend(InstancePtr->PrivateData, 0, usbHandleInfoPtr->xusb_cdc_line_coding, 7);
            break;
        }
        case XUSB_CDC_REQ_SET_LINE_CODING:
        {
#ifdef USB_EP0_TRACE
            io_printf("SET_LINE_CODING\r\n");
#endif
            usbCtrlClassType = TYPE_VCP;

#ifdef CONFIG_PLATFORM_CHIP
            Ep0RecvStateInit(usbHandleInfoPtr->xusb_cdc_line_coding,7);
#endif
            EpBufferRecv(InstancePtr->PrivateData, 0, usbHandleInfoPtr->xusb_cdc_line_coding, 7);
            break;
        }
        case XUSB_CDC_REQ_SET_CARRIER:
        {
#ifdef USB_EP0_TRACE
            io_printf("SET_CARRIER\n");
#endif
            usbCtrlClassType = TYPE_VCP;

#ifdef CONFIG_PLATFORM_CHIP
            Ep0SendStateInit(NULL,0);
            EpBufferSend(InstancePtr->PrivateData, 0, NULL, 0);
#endif
            break;
        }
        case XUSB_CDC_REQ_SEND_BREAK:
        {
#ifdef USB_EP0_TRACE
            io_printf("SEND_BREAK\n");
#endif
            usbCtrlClassType = TYPE_VCP;
            if (0x0000 == SetupData->wValue)
            {
                usbd_send_msg_to_admin(USBD_EVENT_TYPE_RNDIS_KEEP_ALIVE);
            }
            else
            {
                usbd_send_msg_to_admin(USBD_EVENT_TYPE_RESET_STOP_TIMER);
            }

#ifdef CONFIG_PLATFORM_CHIP
            Ep0SendStateInit(NULL,0);
            EpBufferSend(InstancePtr->PrivateData, 0, NULL, 0);
#endif
            break;
        }

        case XUSB_SEND_ENCAPSULATED_COMMAND:
        {
            usbCtrlClassType = TYPE_RNDIS;
            if (u560_usb_profile_uses_rndis() && !u560_usb_net_is_ecm()) {
                USB_RNDIS_HANDLE_INFO *rndisInfo =
                        (USB_RNDIS_HANDLE_INFO *)getRndisHandleInfoPtr();

#ifdef CONFIG_PLATFORM_CHIP
                Ep0RecvStateInit(rndisInfo->encapsulated_recvbuf,SetupData->wLength);
#endif
                EpBufferRecv(InstancePtr->PrivateData, 0, rndisInfo->encapsulated_recvbuf, SetupData->wLength);
            }
            break;
        }
        case XUSB_GET_ENCAPSULATED_RESPONSE:
        {
            usbCtrlClassType = TYPE_NONE;
            if (u560_usb_profile_uses_rndis() && !u560_usb_net_is_ecm()) {
                USB_RNDIS_HANDLE_INFO *rndisInfo =
                        (USB_RNDIS_HANDLE_INFO *)getRndisHandleInfoPtr();
                u32 msgLength = usb_rndis_get_ep0_response_length();

#ifdef CONFIG_PLATFORM_CHIP
                Ep0SendStateInit(rndisInfo->encapsulated_sndbuf,msgLength);
#endif
                EpBufferSend(InstancePtr->PrivateData, 0,rndisInfo->encapsulated_sndbuf,msgLength);
            }
            break;
        }
        default:
        {
            break;
        }
    }
}
