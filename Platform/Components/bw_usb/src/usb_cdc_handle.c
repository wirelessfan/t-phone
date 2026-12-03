/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_cdc_handle.c
Description : USB serial channels and device mode control.
History:
***************************************************************************/

#include "usb_function.h"
#include <string.h>

#include "basic_io.h"
#include "basic_state.h"
#include "irq_ctrl.h"
#include "dw_usb2_reg.h"
#include "usb_cdc_handle.h"
#include "task.h"
#include "usb_ch9.h"
#include "usb_ch9_desc.h"
#include "usb_diag.h"
#include "usb_rndis_core.h"
#include "usb_ecm_core.h"
#include "u560_cplog_trace_relay.h"
#include "u560_cpcomm.h"
#include "mem_share.h"
#include "usb_trace_if.h"
#if ENABLE_U560_UART_AT
#include "uart_at.h"
#endif
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
#include "u560_usb_trace_cli.h"
#endif

#ifndef U560_USB_DEFAULT_STATE
#define U560_USB_DEFAULT_STATE USB_DEVICE_MODE_RUNTIME
#endif

static usb_device_mode_t g_usb_device_mode = (usb_device_mode_t)U560_USB_DEFAULT_STATE;
static int g_usb_net_mode = U560_USB_NET_MODE;
USB_NOCACHE_RAM_SECTION ALIGNMENT_CACHELINE uint8_t g_usb_diag_rx_buffer[512];
USB_NOCACHE_RAM_SECTION ALIGNMENT_CACHELINE uint8_t g_usb_at_rx_buffer[512];
static volatile uint16_t usAtRxCount;
static uint16_t usAtRxOffset;
static volatile uint8_t ucAtTxBusy;
static volatile uint8_t ucAtConfigured;
static volatile uint32_t ulAtSession;
USB_NOCACHE_RAM_SECTION ALIGNMENT_CACHELINE static uint8_t ucAtTx[512];
static volatile u560_usb_trace_vcp_mode_t g_usb_trace_vcp_mode = U560_USB_TRACE_VCP_MODE_CPLOG;

extern void Usb_ReadSetupPasktet(void);
extern void USBD_IRQHandler(void);

static void VcpATOutHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed);
static void VcpATInHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed);
static void VcpDiagOutHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed);
static void VcpDiagInHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed);
static void VcpLogTraceOutHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed);
static void VcpLogTraceInHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed);
static void RndisIrqInHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed);
static void RndisInHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed);
static void RndisOutHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed);
static void ControlOutHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed);
static void ControlInHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed);
static void DisConHandler(struct Usb_DevData *CallBackRef);
static inline void ControlOutStsPhaseRecvDone_BufferDma(void);
void ControlOutStsPhaseRecvDone_DescDma(void);

static USBCH9_DATA g_cdc_data = {
    .ch9_func = {
        .Usb_Ch9SetupDevDescReply = Usb_Ch9SetupDevDescReply,
        .Usb_Ch9SetupCfgDescReply = Usb_Ch9SetupCfgDescReply,
        .Usb_Ch9SetupBosDescReply = Usb_Ch9SetupBosDescReply,
        .Usb_Ch9SetupStrDescReply = Usb_Ch9SetupStrDescReply,
        .Usb_SetConfiguration = Usb_SetConfiguration,
        .Usb_SetConfigurationApp = Usb_SetConfigurationApp,
        .Usb_SetInterfaceHandler = 0,
        .Usb_ClassReq = ClassReq,
        .Usb_GetDescReply = 0
    },
    .data_ptr = 0
};

USB_NOCACHE_RAM_SECTION ALIGNMENT_CACHELINE USB_HANDLE_INFO UsbHandleInfo;
COM_DIAG_HANDLE_INFO ComDiagHandleInfo;
COM_AT_HANDLE_INFO ComAtHandleInfo;
USB_RNDIS_HANDLE_INFO RndisHandleInfo;
struct Usb_DevData UsbInstance;
u32 usbCtrlClassType = TYPE_NONE;

void usb_update_phy_tune()
{

	uint32_t regcu;
	usb_phyt_tune_t phyt;

    phyt.tune.txPREEMPLUSEtune0 = 0;
    phyt.tune.txPREEAMPAMPtune0 = 3;
    phyt.tune.txPREStune0 = 1;
    phyt.tune.txPRIStune0 = 1;
    phyt.tune.txVREFtune0 = 8;
    phyt.tune.txFSLStune0 = 3;
    phyt.tune.txHSVtune0 = 3;
	
	/*update phy tune*/
	regcu = io_in32(U560_SOC_GLOBAL_ADDR + 0x118);
    regcu = (regcu & 0xFFFE0000U) | phyt.val;
    io_out32(U560_SOC_GLOBAL_ADDR + 0x118, regcu);


#if 0
	io_printf("---usb--tune--cfg--\n");
	io_printf("txPREEMPLUSEtune0 == %d\n",phyt.tune.txPREEMPLUSEtune0);
	io_printf("txPREEAMPAMPtune0 == %d\n",phyt.tune.txPREEAMPAMPtune0);
	io_printf("txPREStune0 == %d\n",phyt.tune.txPREStune0);
	io_printf("txPRIStune0 == %d\n",phyt.tune.txPRIStune0);
	io_printf("txVREFtune0 == %d\n",phyt.tune.txVREFtune0);
	io_printf("txFSLStune0 == %d\n",phyt.tune.txFSLStune0);
	io_printf("txHSVtune0 == %d\n",phyt.tune.txHSVtune0);
#endif

}

static void usbPowerOn(void)
{
    u32 regcu;

    regcu = io_in32(U560_SOC_GLOBAL_ADDR);
    regcu |= ((u32)1u << 27);
    io_out32(U560_SOC_GLOBAL_ADDR, regcu);

    regcu = io_in32(U560_SOC_PCU_ADDR + 0x20u);
    regcu &= ~((u32)1u << 29);
    io_out32(U560_SOC_PCU_ADDR + 0x20u, regcu);
    regcu = io_in32(U560_SOC_PCU_ADDR + 0x20u);
    regcu &= ~((u32)1u << 30);
    io_out32(U560_SOC_PCU_ADDR + 0x20u, regcu);

    regcu = io_in32(U560_SOC_GLOBAL_ADDR);
    regcu |= 0x2u;
    io_out32(U560_SOC_GLOBAL_ADDR, regcu);

#if 0
    regcu = io_in32(U560_SOC_GLOBAL_ADDR + 0x124u);
    regcu = (regcu | ((u32)1u << 9)) & ~(u32)1u;
    io_out32(U560_SOC_GLOBAL_ADDR + 0x124u, regcu);
#else
	/*USB Open BIT4 & 5 PULLUP , NEW GPIO Design*/
	regcu = io_in32(U560_SOC_GLOBAL_ADDR + 0x124);
	regcu = (regcu | ((uint32_t)1 << 9)) & (~(uint32_t)1);
	regcu = (regcu | ((uint32_t)1 << 4)) | ((uint32_t)1 << 5);
	io_out32(U560_SOC_GLOBAL_ADDR + 0x124, regcu);
#endif
    regcu = io_in32(U560_SOC_GLOBAL_ADDR + 0x110u);
    regcu |= ((u32)1u << 4);
    io_out32(U560_SOC_GLOBAL_ADDR + 0x110u, regcu);

    usb_update_phy_tune();
}

COM_DIAG_HANDLE_INFO *getComDiagHandleInfoPtr(void)
{
    return &ComDiagHandleInfo;
}

COM_AT_HANDLE_INFO *getComAtHandleInfoPtr(void)
{
    return &ComAtHandleInfo;
}

USB_RNDIS_HANDLE_INFO *getRndisHandleInfoPtr(void)
{
    return &RndisHandleInfo;
}

void *getUsbDevInstance(void)
{
    return &UsbInstance;
}

int UsbSetDeviceMode(usb_device_mode_t mode)
{
    if ((mode != USB_DEVICE_MODE_RUNTIME) && (mode != USB_DEVICE_MODE_DOWNLOAD)) {
        return XST_FAILURE;
    }

    g_usb_device_mode = mode;
    return XST_SUCCESS;
}

usb_device_mode_t UsbGetDeviceMode(void)
{
    return g_usb_device_mode;
}

void u560_usb_crash_poll_once(void)
{
    /* One bounded poll pass lets mini_dump service USB control commands. */
    if (UsbInstance.PrivateData == NULL)
    {
        return;
    }
    UsbHandleInfo.xUsbInitState = USB_POLL_MODE;
    UsbPollHandler(UsbHandleInfo.xUsbInstancePtr);
    /* RESET clears the configuration; keep EP0 alive until SET_CONFIG.
     * Restore poll mode after callbacks, which can change xUsbInitState. */
    UsbHandleInfo.xUsbInitState = USB_POLL_MODE;
    if (GetConfigDone(UsbInstance.PrivateData) != 0U)
    {
        usb_diag_poll_service();
    }
}

void u560_usb_crash_poll_forever(void)
{
    for (;;)
    {
        u560_usb_crash_poll_once();
        __asm volatile("nop");
    }
}

int u560_usb_profile(void)
{
    return U560_USB_PROFILE;
}

int u560_usb_profile_is_vcp(void)
{
    return (U560_USB_PROFILE == U560_USB_PROFILE_VCP) ? 1 : 0;
}

int u560_usb_profile_uses_rndis(void)
{
    return ((U560_USB_PROFILE == U560_USB_PROFILE_RNDIS_ONLY) ||
            (U560_USB_PROFILE == U560_USB_PROFILE_FULL)) ? 1 : 0;
}


int u560_usb_profile_is_full(void)
{
    return (U560_USB_PROFILE == U560_USB_PROFILE_FULL) ? 1 : 0;
}


int u560_usb_net_is_ecm(void)
{
    return (g_usb_net_mode == U560_USB_NET_MODE_ECM) ? 1 : 0;
}

void u560_usb_net_mode_set(int mode)
{
    g_usb_net_mode = (mode == U560_USB_NET_MODE_ECM) ? U560_USB_NET_MODE_ECM
                                                     : U560_USB_NET_MODE_RNDIS;
}

int u560_usb_net_mode_get(void)
{
    return g_usb_net_mode;
}

int u560_usb_transport_ready(void)
{
    if (UsbInstance.PrivateData == NULL) {
        return 0;
    }

    if (UsbHandleInfo.xUsbInitState == USB_NULL_MODE) {
        return 0;
    }

#if defined(U560_USB_FORCE_INIT_IGNORE_AP_USEUSB) && (U560_USB_FORCE_INIT_IGNORE_AP_USEUSB == 1)
    return 1;
#endif

    return chip_is_ap_usb_owner(getChipCommonMemShrCtrl()) ? 1 : 0;
}

int u560_usb_init(void)
{
    int ret = UsbVcpInit();
    if ((ret == XST_SUCCESS) && u560_usb_profile_uses_rndis()) {
        usb_rndis_core_init();
        if (u560_usb_net_is_ecm()) {
            usb_ecm_core_init();
        }
    }
    return ret;
}

int UsbVcpInit(void)
{
    Usb_Config *config;
    int Status;

    memset(&UsbHandleInfo, 0, sizeof(UsbHandleInfo));
    memset(&ComDiagHandleInfo, 0, sizeof(ComDiagHandleInfo));
    memset(&ComAtHandleInfo, 0, sizeof(ComAtHandleInfo));
    memset(&RndisHandleInfo, 0, sizeof(RndisHandleInfo));
    memset(&UsbInstance, 0, sizeof(UsbInstance));

    UsbHandleInfo.xUsbLogVCPState = VCP_STATE_CLOSE;
    UsbHandleInfo.xUsbInstancePtr = &UsbInstance;
    ComDiagHandleInfo.xUsbInstancePtr = &UsbInstance;
    ComAtHandleInfo.xUsbInstancePtr = &UsbInstance;
    RndisHandleInfo.xUsbInstancePtr = &UsbInstance;
    ComDiagHandleInfo.rxData = g_usb_diag_rx_buffer;
    ComAtHandleInfo.rxData = g_usb_at_rx_buffer;


    if (usb_composite_prepare() != 0) return XST_FAILURE;
    usbPowerOn();
    config = LookupConfig(USB_DEVICE_ID);
    if (config == 0) {
        return XST_FAILURE;
    }

    Status = CfgInitialize(&UsbInstance, config, config->BaseAddress);
    if (Status != XST_SUCCESS) {
        return Status;
    }

    usbTraceInit();
    comDiagVcpInit();
    comAtVcpInit();

    Set_DrvData(UsbInstance.PrivateData, &g_cdc_data);
    Set_Ch9Handler(UsbInstance.PrivateData, Ch9Handler);
    SetEpHandler(UsbInstance.PrivateData, USB_EP_CONTROL, USB_EP_DIR_OUT, ControlOutHandler);
    SetEpHandler(UsbInstance.PrivateData, USB_EP_CONTROL, USB_EP_DIR_IN, ControlInHandler);
    SetEpHandler(UsbInstance.PrivateData, USB_VCP_TRC_BULK_OUT_EP, USB_EP_DIR_OUT, VcpLogTraceOutHandler);
    SetEpHandler(UsbInstance.PrivateData, USB_VCP_TRC_BULK_IN_EP, USB_EP_DIR_IN, VcpLogTraceInHandler);
    SetEpHandler(UsbInstance.PrivateData, USB_VCP_DIAG_BULK_OUT_EP, USB_EP_DIR_OUT, VcpDiagOutHandler);
    SetEpHandler(UsbInstance.PrivateData, USB_VCP_DIAG_BULK_IN_EP, USB_EP_DIR_IN, VcpDiagInHandler);
    SetEpHandler(UsbInstance.PrivateData, USB_VCP_AT_BULK_OUT_EP, USB_EP_DIR_OUT, VcpATOutHandler);
    SetEpHandler(UsbInstance.PrivateData, USB_VCP_AT_BULK_IN_EP, USB_EP_DIR_IN, VcpATInHandler);
    SetEpHandler(UsbInstance.PrivateData, USB_RNDIS_IRQ_EP, USB_EP_DIR_IN, RndisIrqInHandler);
    SetEpHandler(UsbInstance.PrivateData, USB_RNDIS_BULK_OUT_EP, USB_EP_DIR_OUT, RndisOutHandler);
    SetEpHandler(UsbInstance.PrivateData, USB_RNDIS_BULK_IN_EP, USB_EP_DIR_IN, RndisInHandler);
    Set_Disconnect(UsbInstance.PrivateData, DisConHandler);

    if (usb_function_init() != 0) return XST_FAILURE;
    IRQ_RegisterCallBack(USB_DEV_INT_ID, USBD_IRQHandler);
    IRQ_Enable(USB_DEV_INT_ID);

    Status = usb_composite_start();

    return Status;
}

static inline void ControlOutStsPhaseRecvDone_BufferDma(void)
{
    // if rndis CMD out pkt read over ,enter rndis prepare stage
    if (usbCtrlClassType == TYPE_RNDIS)
    {
        usb_rndis_handle_ep0_recv(UsbInstance.PrivateData);
        usbCtrlClassType = TYPE_NONE;
    }
}

void ControlOutStsPhaseRecvDone_DescDma(void)
{
    struct dwc2_udc *udc = (struct dwc2_udc *)UsbInstance.PrivateData;

    udc->Ep0State = USB_CTL_STATUS_IN;
    EpBufferSend(UsbInstance.PrivateData, 0, NULL, 0);
    ControlOutStsPhaseRecvDone_BufferDma();
}

/* OUT data stage finished: in buffer-DMA builds send the zero-length status
 * IN, exactly as the LAST_DATA_OUT branch always did. The RNDIS command is
 * consumed later by the STATUS_IN completion, so do not dispatch it here.
 * Descriptor-DMA builds leave the status stage to the DCD. */
static void ControlOutDataOutDone(void)
{
    struct dwc2_udc *udc = (struct dwc2_udc *)UsbInstance.PrivateData;

    if (!USING_DESC_DMA)
    {
        udc->Ep0State = USB_CTL_STATUS_IN;
        EpBufferSend(UsbInstance.PrivateData, 0, NULL, 0);
    }
}

/****************************************************************************/
/**
* This function EP0 used to Contorl out Stage
*
* @param    CallBackRef is pointer to Usb_DevData instance.
* @param    RequestedBytes is number of bytes requested to recv.
* @param    BytesTxed is actual number of bytes recv from Host.
*
* @return    None
*
* @note        Contorl thansfer OUT.
*
*****************************************************************************/
static void ControlOutHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed)
{
    struct dwc2_udc *udc = (struct dwc2_udc *)UsbInstance.PrivateData;

    (void)CallBackRef;
    (void)RequestedBytes;

#ifdef USB_EP0_TRACE
    io_printf("ControlOutHandler Ep0State=%d\r\n",udc->Ep0State);
#endif
    if (udc->Ep0State  == USB_CTL_IDLE) /* SetUp Stage*/
    {
        return;
    }
    else if (udc->Ep0State == USB_CTL_STATUS_OUT) /* OUT Status Stage Completed*/
    {
        udc->Ep0State = USB_CTL_IDLE;
        Usb_ReadSetupPasktet();
    }
    else if (udc->Ep0State == USB_CTL_DATA_OUT)  /* OUT DATA Stage*/
    {
        /* update transfer length */
        udc->Ep0_databuf += BytesTxed;
        udc->Ep0_remainsize -= BytesTxed;

        /* This branch only became reachable once Ep0RecvStateInit() selects
         * DATA_OUT for lengths above one MPS; keep the packet boundary in
         * sync with the value EP0 requests are truncated to. */
        if (udc->Ep0_remainsize > (uint32_t)USB_CTRL_EP_MPS)
        {
            udc->Ep0State = USB_CTL_DATA_OUT;
            (void)EpBufferRecv(UsbInstance.PrivateData, 0, udc->Ep0_databuf, udc->Ep0_remainsize);
        }
        else if (udc->Ep0_remainsize > 0U) {
            udc->Ep0State = USB_CTL_LAST_DATA_OUT;
            (void)EpBufferRecv(UsbInstance.PrivateData, 0, udc->Ep0_databuf, udc->Ep0_remainsize);
        }
        else {
            /* The final packet landed exactly on the boundary: there is no
             * next read to arm, so run the status stage from here. */
            udc->Ep0State = USB_CTL_LAST_DATA_OUT;
            ControlOutDataOutDone();
        }
    }
    else if (udc->Ep0State == USB_CTL_LAST_DATA_OUT) /*send in status to Host @IN@*/
    {
        ControlOutDataOutDone();
    }
}

/****************************************************************************/
/**
* This function EP0 used to Contorl in Stage
*
* @param    CallBackRef is pointer to Usb_DevData instance.
* @param    RequestedBytes is number of bytes requested to send.
* @param    BytesTxed is actual number of bytes send to Host.
*
* @return    None
*
* @note        Contorl thansfer IN.
*
*****************************************************************************/
static void ControlInHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed)
{
    struct dwc2_udc *udc = (struct dwc2_udc *)UsbInstance.PrivateData;

    (void)CallBackRef;
    (void)RequestedBytes;

#ifdef USB_EP0_TRACE
    io_printf("ControlInHandler Ep0State=%d,usbCtrlClassType=%d\r\n",udc->Ep0State,usbCtrlClassType);
    io_printf("======send <%d,%d,%d>\n",RequestedBytes,BytesTxed,udc->Ep0_remainsize - BytesTxed);
#endif
    if (udc->Ep0State  == USB_CTL_IDLE) /* SetUp Stage*/
    {
        return;
    }
    else if (udc->Ep0State == USB_CTL_STATUS_IN) /* IN status completed */
    {
        if (!USING_DESC_DMA)
        {
            ControlOutStsPhaseRecvDone_BufferDma();
        }
        udc->Ep0State = USB_CTL_IDLE;
        Usb_ReadSetupPasktet();
    }
    else if (udc->Ep0State == USB_CTL_DATA_IN) /*IN DATA Stage*/
    {
        /*IN DATA Stage*/
        udc->Ep0_databuf += BytesTxed;
        udc->Ep0_remainsize -= BytesTxed;
        if (udc->Ep0_remainsize >0 && udc->Ep0_remainsize > 64)
        {
            udc->Ep0State = USB_CTL_DATA_IN;
            EpBufferSend(UsbInstance.PrivateData, 0, udc->Ep0_databuf, udc->Ep0_remainsize);
        }
        else if (udc->Ep0_remainsize >0 && udc->Ep0_remainsize <= 64 && udc->Ep0_zlp  == 1)
        {
            udc->Ep0State = USB_CTL_DATA_IN;
            EpBufferSend(UsbInstance.PrivateData, 0, udc->Ep0_databuf, udc->Ep0_remainsize);
        }
        else if (udc->Ep0_remainsize >0 && udc->Ep0_remainsize <= 64 && udc->Ep0_zlp  == 0)
        {
            udc->Ep0State = USB_CTL_LAST_DATA_IN;
            EpBufferSend(UsbInstance.PrivateData, 0, udc->Ep0_databuf, udc->Ep0_remainsize);
        }
        else
        {
            if (udc->Ep0_zlp)
            {
                udc->Ep0_zlp = 0;
                udc->Ep0State = USB_CTL_LAST_DATA_IN;
                EpBufferSend(UsbInstance.PrivateData, 0, NULL, 0);
            }
        }
    }
    else if (udc->Ep0State == USB_CTL_LAST_DATA_IN)  /*read out status from Host  @OUT@ */
    {
        int ret;
        udc->Ep0State = USB_CTL_STATUS_OUT;
        ret = EpBufferRecv(UsbInstance.PrivateData, 0, NULL, 0);
#ifdef USB_EP0_TRACE
        io_printf("ControlInHandler arm status OUT ret=%d DOEPTSIZ0=0x%08x DOEPCTL0=0x%08x\r\n",
                ret,
                USB_OTG_OUTEP(0)->DOEPTSIZ,
                USB_OTG_OUTEP(0)->DOEPCTL);
#else
        (void)ret;
#endif
    }
}

static void VcpLogTraceOutHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed)
{
    uint32_t log_cmd_magic;
    uint32_t log_cmd_state;
    int poll_mode;

    (void)CallBackRef;
    (void)RequestedBytes;
    UsbHandleInfo.logCmdSize = BytesTxed;
    poll_mode = (UsbHandleInfo.xUsbInitState == USB_POLL_MODE) ? 1 : 0;

    if (u560_usb_trace_vcp_mode_get() == U560_USB_TRACE_VCP_MODE_SIMPLE)
    {
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
        if (BytesTxed > 0u)
        {
            u560_usb_trace_cli_on_rx_from_isr(&UsbHandleInfo.xUsbCmd[0], (uint32_t)BytesTxed);
        }
#else
        (void)BytesTxed;
#endif
        (void)EpBufferRecv(UsbInstance.PrivateData, USB_VCP_TRC_BULK_OUT_EP,
                           UsbHandleInfo.xUsbCmd, sizeof(UsbHandleInfo.xUsbCmd));
        return;
    }

    if (BytesTxed == 8u)
    {
        memcpy(&log_cmd_magic, &UsbHandleInfo.xUsbCmd[0], sizeof(log_cmd_magic));
        memcpy(&log_cmd_state, &UsbHandleInfo.xUsbCmd[4], sizeof(log_cmd_state));
        if ((log_cmd_magic == 0x7f7f7f7fu) &&
            ((u560_usb_trace_vcp_mode_get() == U560_USB_TRACE_VCP_MODE_CPLOG) ||
             (log_cmd_state == VCP_STATE_CLOSE)))
        {
            UsbHandleInfo.xUsbLogVCPState = (uint8_t)log_cmd_state;
            if (UsbHandleInfo.xUsbLogVCPState == VCP_STATE_CLOSE)
            {
                u560_usb_trace_set_owner(U560_TRACE_VCP_OWNER_NONE);
            }
            if (poll_mode != 0)
            {
                if (UsbHandleInfo.xUsbLogVCPState == VCP_STATE_CLOSE)
                {
                    u560_cplog_trace_relay_set_ap_usb_log_open(0);
                }
            }
            else
            {
                u560_cplog_trace_relay_set_ap_usb_log_open_from_isr(
                    (UsbHandleInfo.xUsbLogVCPState == VCP_STATE_OPEN) ? 1 : 0);
            }
            if (UsbHandleInfo.xUsbLogVCPState == VCP_STATE_OPEN)
            {
                u560_cpcomm_raise(U560_LOGTOOL_CP_IPC_INT_MASK);
            }
            (void)EpBufferRecv(UsbInstance.PrivateData, USB_VCP_TRC_BULK_OUT_EP,
                               UsbHandleInfo.xUsbCmd, sizeof(UsbHandleInfo.xUsbCmd));
            return;
        }
    }

    (void)EpBufferRecv(UsbInstance.PrivateData, USB_VCP_TRC_BULK_OUT_EP,
                       UsbHandleInfo.xUsbCmd, sizeof(UsbHandleInfo.xUsbCmd));
}

static void VcpLogTraceInHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed)
{
    UsbTxCompleteCallBack_t done_cb;
    void *done_para;

    (void)CallBackRef;
    (void)RequestedBytes;

    done_cb = UsbHandleInfo.pUsbTransDoneCb;
    done_para = UsbHandleInfo.pPara;
    if (done_cb != NULL)
    {
        (void)done_cb(done_para, UsbHandleInfo.xUsbInitState, 1u);
    }

    (void)BytesTxed;
}

u560_usb_trace_vcp_mode_t u560_usb_trace_vcp_mode_get(void)
{
    return (u560_usb_trace_vcp_mode_t)g_usb_trace_vcp_mode;
}

const char *u560_usb_trace_vcp_mode_name(u560_usb_trace_vcp_mode_t mode)
{
    switch (mode)
    {
        case U560_USB_TRACE_VCP_MODE_CPLOG:
            return "cplog";
        case U560_USB_TRACE_VCP_MODE_SIMPLE:
            return "simple";
        default:
            return "unknown";
    }
}

int u560_usb_trace_vcp_mode_set(u560_usb_trace_vcp_mode_t mode)
{
    if ((mode != U560_USB_TRACE_VCP_MODE_CPLOG) &&
        (mode != U560_USB_TRACE_VCP_MODE_SIMPLE))
    {
        return XST_FAILURE;
    }

    taskENTER_CRITICAL();
    if (g_usb_trace_vcp_mode == mode)
    {
        taskEXIT_CRITICAL();
        return XST_SUCCESS;
    }

    if (u560_usb_trace_get_owner() != U560_TRACE_VCP_OWNER_NONE)
    {
        taskEXIT_CRITICAL();
        return XST_FAILURE;
    }

    UsbHandleInfo.xUsbLogVCPState = VCP_STATE_CLOSE;
    u560_cplog_trace_relay_set_ap_usb_log_open(0);
    u560_usb_trace_set_owner(U560_TRACE_VCP_OWNER_NONE);

    g_usb_trace_vcp_mode = mode;
    taskEXIT_CRITICAL();

#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
    u560_usb_trace_cli_on_mode_change(mode);
#endif

    return XST_SUCCESS;
}

static void VcpDiagOutHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed)
{
    (void)CallBackRef;
    (void)RequestedBytes;
    ComDiagHandleInfo.rxSize = BytesTxed;
    usb_diag_on_rx(g_usb_diag_rx_buffer, (size_t)BytesTxed);
    (void)EpBufferRecv(UsbInstance.PrivateData, USB_VCP_DIAG_BULK_OUT_EP, g_usb_diag_rx_buffer, sizeof(g_usb_diag_rx_buffer));
}

static void VcpDiagInHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed)
{
    (void)CallBackRef;
    usb_diag_on_tx_done(RequestedBytes, BytesTxed);
}

void usb_at_reset(int from_isr)
{
    (void)from_isr;
    ucAtConfigured = 0U;
    usAtRxOffset = 0U;
    usAtRxCount = 0U;
    ucAtTxBusy = 0U;
    ulAtSession++;
}

int usb_at_configure(u8 value)
{
    usb_at_reset(1);
    if (value != 0U) {
        int rc = EpBufferRecv(UsbInstance.PrivateData, USB_VCP_AT_BULK_OUT_EP,
                              g_usb_at_rx_buffer, sizeof(g_usb_at_rx_buffer));
        ucAtConfigured = (rc == XST_SUCCESS);
        return rc;
    }
    return 0;
}

static void VcpATOutHandler(void *ref, u32 requested, u32 received)
{
    (void)ref;
    (void)requested;
    if (received == 0U) {
        (void)EpBufferRecv(UsbInstance.PrivateData, USB_VCP_AT_BULK_OUT_EP,
                           g_usb_at_rx_buffer, sizeof(g_usb_at_rx_buffer));
    } else if (received <= sizeof(g_usb_at_rx_buffer)) {
        usAtRxCount = (uint16_t)received;
#if ENABLE_U560_UART_AT
        if (UsbHandleInfo.xUsbInitState != USB_POLL_MODE)
        {
            uart_at_on_usb_rx_from_isr();
        }
#endif
    }
}

static void VcpATInHandler(void *ref, u32 requested, u32 sent)
{
    (void)ref;
    (void)requested;
    (void)sent;
    ucAtTxBusy = 0U;
}

int u560_usb_session(uint32_t *session)
{
    taskENTER_CRITICAL();
    int ready = ucAtConfigured;
    if (session != NULL) {
        *session = ulAtSession;
    }
    taskEXIT_CRITICAL();
    return ready;
}

int u560_usb_read(uint32_t session, void *data, size_t size)
{
    if (!data || size == 0U) {
        return -1;
    }
    taskENTER_CRITICAL();
    if (!ucAtConfigured || session != ulAtSession) {
        taskEXIT_CRITICAL();
        return -1;
    }
    size_t count = size < usAtRxCount ? size : usAtRxCount;
    if (count > 0U) {
        memcpy(data, g_usb_at_rx_buffer + usAtRxOffset, count);
        usAtRxCount -= count;
        usAtRxOffset += count;
        if (usAtRxCount == 0U) {
            usAtRxOffset = 0U;
            if (EpBufferRecv(UsbInstance.PrivateData, USB_VCP_AT_BULK_OUT_EP,
                             g_usb_at_rx_buffer, sizeof(g_usb_at_rx_buffer)) != XST_SUCCESS) {
                usb_at_reset(0);
            }
        }
    }
    taskEXIT_CRITICAL();
    return (int)count;
}

int u560_usb_write(uint32_t session, const void *data, size_t size)
{
    if (!data || size == 0U || size > sizeof(ucAtTx)) {
        return -1;
    }
    taskENTER_CRITICAL();
    int count = -1;
    if (ucAtConfigured && session == ulAtSession) {
        count = 0;
        if (!ucAtTxBusy) {
            memcpy(ucAtTx, data, size);
            ucAtTxBusy = 1U;
            if (EpBufferSend(UsbInstance.PrivateData, USB_VCP_AT_BULK_IN_EP,
                             ucAtTx, size) == XST_SUCCESS) {
                count = (int)size;
            } else {
                ucAtTxBusy = 0U;
                count = -1;
            }
        }
    }
    taskEXIT_CRITICAL();
    return count;
}

static void RndisIrqInHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed)
{
    (void)CallBackRef;
    (void)RequestedBytes;
    (void)BytesTxed;
}

static void RndisInHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed)
{
    (void)CallBackRef;
    usb_rndis_handle_tx_complete(RequestedBytes, BytesTxed);
}

static volatile uint32_t g_rndis_rx_pend_log;

static void RndisOutHandler(void *CallBackRef, u32 RequestedBytes, u32 BytesTxed)
{
    uint8_t *completed_buffer;
    uint8_t *next_buffer;
    int submit_result;
    int next_armed = 0;

    (void)CallBackRef;
    (void)RequestedBytes;
    RndisHandleInfo.rxSize = BytesTxed;
    completed_buffer = usb_rndis_complete_rx_dma_buffer(BytesTxed);
    next_buffer = usb_rndis_next_rx_dma_buffer();
    if (next_buffer != NULL) {
        if (EpBufferRecv(UsbInstance.PrivateData, USB_RNDIS_BULK_OUT_EP,
                         next_buffer, RNDIS_DATA_OUT_SZ) != XST_SUCCESS) {
            usb_rndis_cancel_rx_dma_buffer_from_isr(next_buffer);
        } else {
            next_armed = 1;
        }
    } else {
        /* Hot ISR path: log every 512 packets, then every 1024 after 10K. */
        g_rndis_rx_pend_log++;
        if (((g_rndis_rx_pend_log <= 10240U) &&
             ((g_rndis_rx_pend_log & 511U) == 0U)) ||
            ((g_rndis_rx_pend_log > 10240U) &&
             ((g_rndis_rx_pend_log & 1023U) == 0U))) {
            io_printf("rxpend %lu\r\n", (unsigned long)g_rndis_rx_pend_log);
        }
    }
    submit_result = usb_rndis_submit_bulk_out(completed_buffer, BytesTxed);
    if (submit_result != 0) {
        /* The RX task did not accept it; never leave a staging slot pending. */
        usb_rndis_release_rx_dma_buffer_from_isr(completed_buffer);
        /* If B was unavailable or its arm failed, A is now free: keep OUT armed. */
        if (next_armed == 0) {
            next_buffer = usb_rndis_next_rx_dma_buffer();
            if ((next_buffer != NULL) &&
                (EpBufferRecv(UsbInstance.PrivateData, USB_RNDIS_BULK_OUT_EP,
                              next_buffer, RNDIS_DATA_OUT_SZ) != XST_SUCCESS)) {
                usb_rndis_cancel_rx_dma_buffer_from_isr(next_buffer);
            }
        }
    }
}

static void DisConHandler(struct Usb_DevData *CallBackRef)
{
    (void)CallBackRef;
}

void Usb_NotifyConnected(uint8_t ucIsFromTask)
{
    usbPowerOn();
    usbd_link_connect(ucIsFromTask);
    io_printf("usb notify connect\n");
}

void Usb_NotifyDisconnected(uint8_t ucIsFromTask)
{
    UsbHandleInfo.xUsbLogVCPState = VCP_STATE_CLOSE;
    u560_cplog_trace_relay_set_ap_usb_log_open(0);
    u560_cplog_trace_relay_on_usb_disconnect();  /* reset tx_busy stuck by mid-transfer unplug */
    u560_usb_trace_set_owner(U560_TRACE_VCP_OWNER_NONE);
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
    u560_usb_trace_cli_on_usb_disconnect_from_isr();
#endif
    UsbHandleInfo.xUsbInitState = USB_NULL_MODE;
    usb_diag_on_transport_down();
    usb_rndis_invalidate_tx((ucIsFromTask == 0U) ? 1 : 0);
    usb_rndis_set_usb_ready(0);
    usb_rndis_set_host_connected(0);

    usbd_link_disconnect(ucIsFromTask);
    if (!usb_dc_faulted()) usb_function_reset(ucIsFromTask == 0);

    io_printf("usb notify disconnect\n");
}


static uint8_t g_usb_plug_level = 1U; /* assume plugged at boot (USB was inited) */

void usb_hotplug_on_event(uint8_t plug_level)
{
    /* Normalise to 0/1 */
    plug_level = (plug_level != 0u) ? 1u : 0u;

    /* Debounce */
    if (plug_level == g_usb_plug_level) {
        return;
    }

    g_usb_plug_level = plug_level;

    if (plug_level == 0u) {
        /* ===== UNPLUG ===== */
        io_printf("usb hotplug: cable unplugged\r\n");
        Usb_NotifyDisconnected(1);
    } else {
        /* ===== PLUG ===== */
        io_printf("usb hotplug: cable plugged, reconnecting...\r\n");
        Usb_NotifyConnected(1);
    }
}

uint8_t usb_hotplug_get_state(void)
{
    return g_usb_plug_level;
}

/* Legacy network function event adapter. The DCD emits generic events only. */
void usbd_event_handler(uint8_t event)
{
    if (event == USBD_EVENT_RESET)
    {
        int poll_mode = (UsbHandleInfo.xUsbInitState == USB_POLL_MODE);
        usb_function_reset(1);
        /* DMA was stopped by the reset handler. Release a fatal sender
         * waiting for a completion that the host reset has cancelled. */
        if (poll_mode != 0) usb_diag_on_transport_down();
    }
}

void usbd_event_recovery_handler(int from_isr)
{
    usb_function_reset(from_isr);
}
