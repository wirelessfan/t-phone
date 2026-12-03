/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_debug_inf.c
Description : USB controller status and debug access.
History:
***************************************************************************/

/* usb_debug_inf.h pulls in dw_usbd_core.h -> dw_usb2_hw.h, where USBD_DRIVER_DEBUG
 * is optionally defined; include it first so the gate below sees the toggle. */
#include "usb_debug_inf.h"

#ifdef USBD_DRIVER_DEBUG

#include "dw_usb2_reg.h"
#include "dw_usbd_core.h"
#include "dw_timer.h"
#include "platform_config.h"
#include <string.h>

extern int usb_is_plugstate(void);
extern void *get_usbd_device_pointer(void);

static UsbDDebugDrvCtrl_t *g_usbd_debug_ctrl;

/* Debug control block lives in the non-cacheable .usb_uncached region so a
 * halted-core RAM dump (tools/debugger/dump_ca7 flow) reads a coherent snapshot.
 * Address is printed at init; the symbol is also listed in targets/ca7/usb.toml. */
USB_NOCACHE_RAM_SECTION UsbDDebugDrvCtrl_t g_usbd_debug_ctrl_inst;

UsbDDebugDrvCtrl_t *usbd_debug_get_ctrl(void)
{
    return g_usbd_debug_ctrl;
}

void usbd_debug_set_ctrl(UsbDDebugDrvCtrl_t *ctrl)
{
    g_usbd_debug_ctrl = ctrl;
}

void usbd_debug_init(void)
{
    memset(&g_usbd_debug_ctrl_inst, 0, sizeof(g_usbd_debug_ctrl_inst));
    g_usbd_debug_ctrl = &g_usbd_debug_ctrl_inst;
}

static inline uint32_t dwc2_get_outep_intstatus_debug(uint8_t epnum)
{
    return USB_OTG_OUTEP((uint32_t)epnum)->DOEPINT;
}

static inline uint32_t dwc2_get_inep_intstatus_debug(uint8_t epnum)
{
    uint32_t msk;
    uint32_t emp;

    msk = USB_OTG_DEV->DIEPMSK;
    emp = USB_OTG_DEV->DIEPEMPMSK;
    msk |= ((emp >> (epnum & 0x07U)) & 0x1U) << 7;
    (void)msk;

    return USB_OTG_INEP((uint32_t)epnum)->DIEPINT;
}

void usbd_debug_sp_record(uint8_t core_inx)
{
    UsbDDebugDrvCtrl_t *usbDDebugDrvCtrlPtr = usbd_debug_get_ctrl();
    struct dwc2_udc *g_usbd_dev_ptr = (struct dwc2_udc *)get_usbd_device_pointer();

    if ((usbDDebugDrvCtrlPtr == NULL) || (usbDDebugDrvCtrlPtr->assertFlg == 0x1FU)) {
        return;
    }

    usbDDebugDrvCtrlPtr->usbIntRegRecord.sp.ep0_int_inx = usbDDebugDrvCtrlPtr->usbIntRegRecord.stopPos;
    usbDDebugDrvCtrlPtr->usbIntRegRecord.sp.epcore = core_inx;
    usbDDebugDrvCtrlPtr->usbIntRegRecord.sp.pp_flag = g_usbd_dev_ptr->pp_setup_sel;
}

void usbd_debug_ep_handle_record(uint8_t ep_idx, uint8_t dir)
{
    UsbDDebugDrvCtrl_t *usbDDebugDrvCtrlPtr = usbd_debug_get_ctrl();

    if ((usbDDebugDrvCtrlPtr == NULL) || (usbDDebugDrvCtrlPtr->assertFlg == 0x1FU)) {
        return;
    }

    if (dir == 0U) {
        if (ep_idx == 3U) {
            usbDDebugDrvCtrlPtr->rOutEpDoneCnt++;
        }
    } else {
        if (ep_idx == 2U) {
            usbDDebugDrvCtrlPtr->rInEpDoneCnt++;
        } else if (ep_idx == 5U) {
            usbDDebugDrvCtrlPtr->LogInEpDoneCnt++;
        }
    }
}

void usbd_debug_ep_record(UsbDDebugDrvCtrl_t *usbDDebugDrvCtrlPtr, uint8_t ep_idx, uint8_t dir, uint8_t core_inx)
{
    uint8_t glb_int_inx;
    struct dwc2_udc *g_usbd_dev_ptr = (struct dwc2_udc *)get_usbd_device_pointer();

    if ((usbDDebugDrvCtrlPtr == NULL) || (usbDDebugDrvCtrlPtr->assertFlg == 0x1FU)) {
        return;
    }

    glb_int_inx = (uint8_t)(usbDDebugDrvCtrlPtr->usbIrqCnt & (USB_DRIVER_DUMP_IRQDEPTH - 1U));

    if (ep_idx == 0U) {
        uint32_t stoppos;

        usbDDebugDrvCtrlPtr->usbIntRegRecord.ep0Cnt++;
        usbDDebugDrvCtrlPtr->usbIntRegRecord.glbintReg = usbDDebugDrvCtrlPtr->glb_intReg;
        usbDDebugDrvCtrlPtr->usbIntRegRecord.stopPos = usbDDebugDrvCtrlPtr->usbIntRegRecord.ep0Cnt & (USB_DRIVER_DUMP_EPDEPTH - 1U);
        stoppos = usbDDebugDrvCtrlPtr->usbIntRegRecord.stopPos;
        usbDDebugDrvCtrlPtr->usbIntRegRecord.glbIntIdx[stoppos] = glb_int_inx;
        usbDDebugDrvCtrlPtr->usbIntRegRecord.ep0State[stoppos] = g_usbd_dev_ptr->Ep0State;
        usbDDebugDrvCtrlPtr->usbIntRegRecord.ep0Type[stoppos] = dir;
        usbDDebugDrvCtrlPtr->usbIntRegRecord.ep0Core[stoppos] = core_inx;

        if (dir == 0U) {
            usbDDebugDrvCtrlPtr->usbIntRegRecord.ep0IntReg[stoppos] = usbDDebugDrvCtrlPtr->ep_out_intReg;
            usbDDebugDrvCtrlPtr->usbIntRegRecord.ep0OtherIntReg[stoppos] = dwc2_get_inep_intstatus_debug(0);
        } else {
            usbDDebugDrvCtrlPtr->usbIntRegRecord.ep0IntReg[stoppos] = usbDDebugDrvCtrlPtr->ep_in_intReg;
            usbDDebugDrvCtrlPtr->usbIntRegRecord.ep0OtherIntReg[stoppos] = dwc2_get_outep_intstatus_debug(0);
        }
    } else {
        usbDDebugDrvCtrlPtr->usbIntRegRecord.api_ep[ep_idx].epCore = core_inx;
        usbDDebugDrvCtrlPtr->usbIntRegRecord.api_ep[ep_idx].glbIntIdx = glb_int_inx;

        if (dir == 0U) {
            usbDDebugDrvCtrlPtr->usbIntRegRecord.api_ep[ep_idx].epIntReg = usbDDebugDrvCtrlPtr->ep_out_intReg;
        } else {
            usbDDebugDrvCtrlPtr->usbIntRegRecord.api_ep[ep_idx].epIntReg = usbDDebugDrvCtrlPtr->ep_in_intReg;
        }
    }
}

/* Snapshot the descriptor the DMA engine was last consuming for `ep_idx` in the
 * given direction, together with the endpoint registers. Called from the
 * transfer-complete path before the SG handler resets num_descs, so the active
 * descriptor (desc_list[num_descs-1]) is still valid here. */
static void usbd_debug_fill_ep_snapshot(ep_SnapShot_t *snap, struct dwc2_udc *dev,
                                        UsbDDebugDrvCtrl_t *ctrl, uint8_t ep_idx, uint8_t dir)
{
    struct dwc2_ep_state *ep = dir ? &dev->in_ep[ep_idx] : &dev->out_ep[ep_idx];

    snap->core_idx = 0;
    snap->dir_in = dir;
    snap->ep_state = ep->ep_stalled;
    snap->num_descs = ep->ep_sg_xfter.num_descs;
    snap->cfg_desc_num = ep->ep_sg_xfter.cfg_desc_num;
    snap->glb_inx = (uint8_t)(ctrl->usbIrqCnt & (USB_DRIVER_DUMP_IRQDEPTH - 1U));
    snap->setup_wIndex = 0;
    snap->setupPPFlg = 0;
    snap->otherIntReg = 0;
    snap->otherEpCtrl = 0;

    if (dir == 0U) {
        snap->ep_ctrl = USB_OTG_OUTEP(ep_idx)->DOEPCTL;
        snap->ep_int  = dwc2_get_outep_intstatus_debug(ep_idx);
        snap->ep_tsiz = USB_OTG_OUTEP(ep_idx)->DOEPTSIZ;
        snap->ep_dma  = USB_OTG_OUTEP(ep_idx)->DOEPDMA;
    } else {
        snap->ep_ctrl = USB_OTG_INEP(ep_idx)->DIEPCTL;
        snap->ep_int  = dwc2_get_inep_intstatus_debug(ep_idx);
        snap->ep_tsiz = USB_OTG_INEP(ep_idx)->DIEPTSIZ;
        snap->ep_dma  = USB_OTG_INEP(ep_idx)->DIEPDMA;
    }

    if (ep_idx == 0U) {
        if (dev->setup != NULL) {
            snap->setup_wIndex = dev->setup->wIndex;
        }
        snap->setupPPFlg = dev->pp_setup_sel;
        if (dir == 0U) {
            snap->otherIntReg = dwc2_get_inep_intstatus_debug(0);
            snap->otherEpCtrl = USB_OTG_INEP(0)->DIEPCTL;
        } else {
            snap->otherIntReg = dwc2_get_outep_intstatus_debug(0);
            snap->otherEpCtrl = USB_OTG_OUTEP(0)->DOEPCTL;
        }
    }

#ifdef USBD_CFG_USE_DESC
    if ((ep->ep_sg_xfter.num_descs > 0U) &&
        (ep->ep_sg_xfter.desc_list != NULL) &&
        (ep->ep_sg_xfter.buf_list != NULL)) {
        snap->desc_status = ep->ep_sg_xfter.desc_list[ep->ep_sg_xfter.num_descs - 1U];
        snap->buf_status  = ep->ep_sg_xfter.buf_list[ep->ep_sg_xfter.num_descs - 1U];
    }
#endif
}

void usbd_debug_ep_desc_record(uint8_t ep_idx, uint8_t dir)
{
    UsbDDebugDrvCtrl_t *ctrl = usbd_debug_get_ctrl();
    struct dwc2_udc *dev = (struct dwc2_udc *)get_usbd_device_pointer();
    ep_Recorder_t *rec;

    if ((ctrl == NULL) || (ctrl->assertFlg == 0x1FU)) {
        return;
    }
    if (ep_idx >= USB_NUM_BIDIR_ENDPOINTS) {
        return;
    }

    rec = &ctrl->ep_record[ep_idx];
    rec->req_cnt++;
    usbd_debug_fill_ep_snapshot(&rec->ep_snap[rec->cur_pos], dev, ctrl, ep_idx, dir);
    rec->cur_pos = (uint16_t)((rec->cur_pos + 1U) & (EP_RECORD_COUNT - 1U));
    if (rec->record_cnt < EP_RECORD_COUNT) {
        rec->record_cnt++;
    }
}

void usbd_debug_irq_record(UsbDDebugDrvCtrl_t *usbDDebugDrvCtrlPtr, uint8_t work_flow, uint32_t record_stime, uint8_t core_inx)
{
    uint32_t stoppos;

    if ((usbDDebugDrvCtrlPtr == NULL) || (usbDDebugDrvCtrlPtr->assertFlg == 0x1FU)) {
        return;
    }

    stoppos = usbDDebugDrvCtrlPtr->stopPos;
    if (work_flow == 1U) {
        usbDDebugDrvCtrlPtr->usbIrqCnt++;
        usbDDebugDrvCtrlPtr->stopPos = usbDDebugDrvCtrlPtr->usbIrqCnt & (USB_DRIVER_DUMP_IRQDEPTH - 1U);
        stoppos = usbDDebugDrvCtrlPtr->stopPos;
        usbDDebugDrvCtrlPtr->usbIrqTRecord[stoppos].enterTime = dw_timer_current_value(PWM_TIMER1);
        usbDDebugDrvCtrlPtr->usbIrqTRecord[stoppos].core_inx = core_inx;
        usbDDebugDrvCtrlPtr->usbIrqTRecord[stoppos].ps_state = 0U;
    } else if (work_flow == 2U) {
        usbDDebugDrvCtrlPtr->usbIrqTRecord[stoppos].outTime = record_stime - dw_timer_current_value(PWM_TIMER1);
    } else if (work_flow == 3U) {
        usbDDebugDrvCtrlPtr->usbIrqTRecord[stoppos].inTime = record_stime - dw_timer_current_value(PWM_TIMER1);
    } else if (work_flow == 4U) {
        usbDDebugDrvCtrlPtr->usbIrqTRecord[stoppos].runTime = usbDDebugDrvCtrlPtr->usbIrqTRecord[stoppos].enterTime - dw_timer_current_value(PWM_TIMER1);
    }
}

void Usbd_DebugDrv_EpRegRecord(void)
{
    UsbDDebugDrvCtrl_t *usbDDebugDrvCtrlPtr = usbd_debug_get_ctrl();
    struct dwc2_udc *g_usbd_dev_ptr = (struct dwc2_udc *)get_usbd_device_pointer();

    if ((usbDDebugDrvCtrlPtr == NULL) || (usb_is_plugstate() == 0)) {
        return;
    }

    usbDDebugDrvCtrlPtr->assertFlg = 0x1FU;
    usbDDebugDrvCtrlPtr->setupPPFlg = g_usbd_dev_ptr->pp_setup_sel;

    usbDDebugDrvCtrlPtr->usbRegRecord.GINTSTS = USB_OTG_GLB->GINTSTS;
    usbDDebugDrvCtrlPtr->usbRegRecord.DSTS = USB_OTG_DEV->DSTS;
    usbDDebugDrvCtrlPtr->usbRegRecord.DAINT = USB_OTG_DEV->DAINT;
    usbDDebugDrvCtrlPtr->usbRegRecord.DAINT_MASK = USB_OTG_DEV->DAINTMSK;

    usbDDebugDrvCtrlPtr->usbRegRecord.DIEPINT0 = dwc2_get_inep_intstatus_debug(0);
    usbDDebugDrvCtrlPtr->usbRegRecord.DIEPSZ0 = USB_OTG_INEP(0)->DIEPTSIZ;
    usbDDebugDrvCtrlPtr->usbRegRecord.DIEPDMA0 = USB_OTG_INEP(0)->DIEPDMA;
    usbDDebugDrvCtrlPtr->usbRegRecord.DOEPINT0 = dwc2_get_outep_intstatus_debug(0);
    usbDDebugDrvCtrlPtr->usbRegRecord.DOEPSZ0 = USB_OTG_OUTEP(0)->DOEPTSIZ;
    usbDDebugDrvCtrlPtr->usbRegRecord.DOEPDMA0 = USB_OTG_OUTEP(0)->DOEPDMA;

    usbDDebugDrvCtrlPtr->usbRegRecord.DIEPINT2 = dwc2_get_inep_intstatus_debug(2);
    usbDDebugDrvCtrlPtr->usbRegRecord.DIEPSZ2 = USB_OTG_INEP(2)->DIEPTSIZ;
    usbDDebugDrvCtrlPtr->usbRegRecord.DIEPDMA2 = USB_OTG_INEP(2)->DIEPDMA;
    usbDDebugDrvCtrlPtr->usbRegRecord.DOEPINT3 = dwc2_get_outep_intstatus_debug(3);
    usbDDebugDrvCtrlPtr->usbRegRecord.DOEPSZ3 = USB_OTG_OUTEP(3)->DOEPTSIZ;
    usbDDebugDrvCtrlPtr->usbRegRecord.DOEPDMA3 = USB_OTG_OUTEP(3)->DOEPDMA;
    usbDDebugDrvCtrlPtr->usbRegRecord.DIEPINT5 = dwc2_get_inep_intstatus_debug(5);
    usbDDebugDrvCtrlPtr->usbRegRecord.DIEPSZ5 = USB_OTG_INEP(5)->DIEPTSIZ;
    usbDDebugDrvCtrlPtr->usbRegRecord.DIEPDMA5 = USB_OTG_INEP(5)->DIEPDMA;
}

#endif
