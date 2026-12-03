/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_debug_inf.h
Description : USB controller status and debug access.
History:
***************************************************************************/

#ifndef USB_DEBUG_INF_
#define USB_DEBUG_INF_

#include <stdint.h>
#include "dw_usbd_core.h"

#ifndef USB_DRIVER_DUMP_IRQDEPTH
#define USB_DRIVER_DUMP_IRQDEPTH 64
#endif

#ifndef USB_DRIVER_DUMP_EPDEPTH
#define USB_DRIVER_DUMP_EPDEPTH 128
#endif

#ifndef EP_RECORD_COUNT
#define EP_RECORD_COUNT 8 /* must be 2^n */
#endif

typedef struct usbd_irq_handle_tick
{
    uint16_t core_inx;
    uint16_t ps_state;

    uint32_t enterTime;
    uint32_t runTime;

    uint32_t outTime;
    uint32_t inTime;

    uint32_t setupTime;
    uint32_t rCtlTime;
    uint32_t rOutEpTime;

    uint32_t rInEptime;
    uint32_t logInEptime;
} UsbdIrqTickRecord_t;

typedef struct usbd_ep_chan_record
{
    uint32_t addr;
    uint32_t length;
    uint32_t reqTime;
    uint32_t doneTime;
    uint32_t costTime;
} UsbdEpRecord_t;

typedef struct usbd_ep_reg_record
{
    uint32_t GINTSTS;
    uint32_t DSTS;
    uint32_t DAINT;
    uint32_t DAINT_MASK;

    uint32_t DIEPINT0;
    uint32_t DIEPSZ0;
    uint32_t DIEPDMA0;
    uint32_t DOEPINT0;
    uint32_t DOEPSZ0;
    uint32_t DOEPDMA0;

    uint32_t DIEPINT2;
    uint32_t DIEPSZ2;
    uint32_t DIEPDMA2;

    uint32_t DOEPINT3;
    uint32_t DOEPSZ3;
    uint32_t DOEPDMA3;

    uint32_t DIEPINT5;
    uint32_t DIEPSZ5;
    uint32_t DIEPDMA5;
} UsbdRegRecord_t;

typedef struct usb_api_eps
{
    uint32_t epIntReg;
    uint16_t epCore;
    uint16_t glbIntIdx;
} api_ep_t;

typedef struct usb_setup_record
{
    uint8_t epcore;
    uint8_t pp_flag;
    uint16_t ep0_int_inx;
} sp_ep_t;

typedef struct usbd_ep_record
{
    uint32_t stopPos;
    uint32_t ep0Cnt;
    uint32_t glbintReg;
    uint32_t instatusExpCnt;
    uint32_t inMaxTime;
    uint32_t outMaxTime;

    uint8_t ep0Core[USB_DRIVER_DUMP_EPDEPTH];
    uint8_t ep0State[USB_DRIVER_DUMP_EPDEPTH];
    uint8_t ep0Type[USB_DRIVER_DUMP_EPDEPTH];
    uint32_t ep0IntReg[USB_DRIVER_DUMP_EPDEPTH];
    uint32_t ep0OtherIntReg[USB_DRIVER_DUMP_EPDEPTH];

    uint8_t glbIntIdx[USB_DRIVER_DUMP_EPDEPTH];

    api_ep_t api_ep[16];
    sp_ep_t sp;
} UsbdEpIntRecord_t;

/* Per-EP descriptor + register snapshot. One entry per transfer-complete IRQ.
 * The descriptor content lets you walk straight back to the pool entry that the
 * DMA engine was consuming when the EP misbehaved. */
typedef struct ep_debug_record
{
    uint8_t  core_idx;
    uint8_t  num_descs;     /* active descriptor count at snapshot time */
    uint16_t cfg_desc_num;  /* descriptors allocated to this EP */

    uint32_t setup_wIndex;  /* EP0 only: SETUP wIndex (COM/VCP interface id) */

    uint8_t  ep_state;      /* stall flag */
    uint8_t  dir_in;
    uint8_t  setupPPFlg;    /* EP0 only: ping/pong setup bank */
    uint8_t  glb_inx;       /* global irq counter index */

    uint32_t ep_ctrl;       /* DIEPCTL / DOEPCTL */
    uint32_t ep_int;        /* DIEPINT / DOEPINT */
    uint32_t ep_tsiz;       /* DIEPTSIZ / DOEPTSIZ */
    uint32_t ep_dma;        /* DIEPDMA / DOEPDMA (points at the descriptor list) */

    uint32_t otherIntReg;   /* EP0 only: opposite direction int */
    uint32_t otherEpCtrl;   /* EP0 only: opposite direction ctrl */

#ifdef USBD_CFG_USE_DESC
    usb_xfer_buf_t  buf_status;   /* buf_list[num_descs-1] */
    usb_xfer_desc_t desc_status;  /* desc_list[num_descs-1] (bs/l/ioc/xfer_size + buf_ptr) */
#endif
} ep_SnapShot_t;

typedef struct ep_recorder
{
    uint32_t req_cnt;       /* total snapshots taken for this EP */
    uint16_t record_cnt;    /* entries currently valid in ring */
    uint16_t cur_pos;       /* next write slot */
    ep_SnapShot_t ep_snap[EP_RECORD_COUNT];
} ep_Recorder_t;

typedef struct usbd_drv_debug_ctrl
{
    uint32_t assertFlg;
    uint32_t setupPPFlg;

    uint32_t usbIrqCnt;
    uint32_t stopPos;

    uint32_t ep_out_intReg;
    uint32_t ep_in_intReg;
    uint32_t glb_intReg;

    uint32_t rOutEpReqCnt;
    uint32_t rOutEpDoneCnt;
    uint32_t rInEpReqCnt;
    uint32_t rInEpDoneCnt;
    uint32_t LogInEpReqCnt;
    uint32_t LogInEpDoneCnt;

    UsbdIrqTickRecord_t usbIrqTRecord[USB_DRIVER_DUMP_IRQDEPTH];
    UsbdRegRecord_t usbRegRecord;
    UsbdEpIntRecord_t usbIntRegRecord;

    /* Per-EP descriptor/register ring, indexed by logical EP number. */
    ep_Recorder_t ep_record[USB_NUM_BIDIR_ENDPOINTS];
} UsbDDebugDrvCtrl_t;

#ifdef USBD_DRIVER_DEBUG
extern UsbDDebugDrvCtrl_t g_usbd_debug_ctrl_inst;
UsbDDebugDrvCtrl_t *usbd_debug_get_ctrl(void);
void usbd_debug_set_ctrl(UsbDDebugDrvCtrl_t *ctrl);
void usbd_debug_init(void);
void usbd_debug_irq_record(UsbDDebugDrvCtrl_t *usbDDebugDrvCtrlPtr, uint8_t work_flow, uint32_t record_stime, uint8_t core_inx);
void usbd_debug_sp_record(uint8_t core_inx);
void usbd_debug_ep_handle_record(uint8_t ep_idx, uint8_t dir);
void usbd_debug_ep_record(UsbDDebugDrvCtrl_t *usbDDebugDrvCtrlPtr, uint8_t ep_idx, uint8_t dir, uint8_t core_inx);
void usbd_debug_ep_desc_record(uint8_t ep_idx, uint8_t dir);
void Usbd_DebugDrv_EpRegRecord(void);
#endif

#endif
