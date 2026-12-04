/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dw_usbd_core.c
Description : DesignWare USB device controller operations.
History:
***************************************************************************/

#include "platform_config.h"
#include "usb_dc_profile.h"
static const struct usb_dc_profile *dc_profile;
static volatile int dc_stop_failed;
/* Retain stop failure evidence for UART mini_dump/AHB, even after USB drops. */
volatile uint32_t g_usb_stop_timeout[4]; /* endpoint, EPCTL, EPINT, GINTSTS */
int usb_dc_faulted(void) { return dc_stop_failed; }
void usb_dc_set_profile(const struct usb_dc_profile *profile) { dc_profile=profile; }
#if defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1
static uint32_t extra_ep_saved[16][6], extra_fifo_saved[16], epinfo_saved;
#endif
/*
 *  dwc  usb2.0  otg - device driver
 *  Focus Point
 *  1. EP0  Send  must size <= 64byte once , software need subcontracting
 *  2. SETUP  Interrupt come . EP0 XferComplete bit also set , XfterComplete is Host xfter, SetUp is DMA xster complete
       SO , SetUp  be set after XferComplete Bit Set By Hardware
       Cpu Can Recv Once (0x9 ) Or Two (0x1 ,0x8) interrupt
 *  3. usb interrupt order : hardware handshake  -> UsbRst -> EnumDONE  -> contorl traction thansfer
 *  4. force device mode , must delay 25ms behind
 *  5. DMA USE LLRAM  , LLRAM  ReMAP  0 -> 0x80800000  ， length == 1MB
 *  6. BufferDMA  mode , Non-DWord Align Of Buffer not support (CH1.2.6)
 *  7. AHB Freq need satisfy minimum bus clock to assure turnaroud time (CH1.9)
 *  8. This section provides an overview of the  commonly used registers and bits (CH6.3)
 *  9. DMA INCR16 need memory  64 length align
 * 10. SETUP  --   OUT DATA    -- IN STATUS
 *     SETUP  --   IN DATA     -- OUT STATUS
 *     SETUP  --   INSTATUS
 *     NOTE  controll thansfer ep0  SETUP Paket , HARDWARE move Must ensure complete before setup interrupt ,
 *     otherwise need protect the control flow , maybe prev thansfer setup done used for data stage
 *  11 - Due to T2 Board usb run will stuck , add Timer OUT check usb stuck state ，
 *       >> so TIMER must ensure PC usbrst will not happen when usb connecting stuck ;
 *       >> its ok to unplug and plug usb ，when usb working Once in a while;
 */
#include <string.h>
#include "dw_usbd_core.h"
#include "dw_usb2_reg.h"
#include "dw_usb2_hw.h"
#include "usb_def.h"
#include "basic_io.h"
#include "usleep.h"
#include "u560_aon_cu.h"
#include "irq_ctrl.h"
#ifdef U560_ROMBOOT
#include "rom_patch.h"
#endif
#include "dw_pwr.h"


#ifndef U560_CM3
#ifndef CR8_NOOS_PROJECT
#ifndef U560_CA7
#include "usb_cdc_handle.h"
#include "usb_ch9.h"
#include "AdminExt.h"
#include "ipc.h"
#include "com_trace.h"

#endif
#endif
#endif

#include "dw_timer.h"

#ifdef U560_CA7
#include "FreeRTOS.h"
#include "task.h"
#include "bsp_cache.h"
#endif

#ifdef  USBD_DRIVER_DEBUG
#include "trace_util.h"
#include "usb_debug_inf.h"
#endif

/*lint  -save -e**/

#ifndef   __UNALIGNED_UINT32_WRITE
  #define __UNALIGNED_UINT32_WRITE(addr, val)    ((*((uint32_t *)(addr))) = (val))
#endif
#ifndef   __UNALIGNED_UINT32_READ
  #define __UNALIGNED_UINT32_READ(addr)          (*((const uint32_t *)(addr)))
#endif

#ifndef COM_ASSERT
#define COM_ASSERT(expr) do { if (!(expr)) { io_printf("usb assert: %s:%d\n", __FILE__, __LINE__); } } while (0)
#endif

static inline int u560_usbd_usb_custody_mode(void)
{
    /* AP-local build: custody mode is not used unless a higher layer wires it up. */
    return 0;
}

#ifdef U560_CA7
#ifndef CHIP_ASIC_VERSION
#define CHIP_ASIC_VERSION 1u
#endif

static inline uint32_t PLAT_getChipVersion(void)
{
    return CHIP_ASIC_VERSION;
}

/* No-op stub only when the real recorder (usb_debug_inf.c) is not linked;
 * otherwise usbd_debug_sp_record resolves to the external debug function. */
#ifndef USBD_DRIVER_DEBUG
static inline void usbd_debug_sp_record(uint32_t value)
{
    (void)value;
}
#endif
#endif


#define  DMA_MEM_LLRAM_REMAP_OFFSET  0x80800000


#if defined(CONFIG_PLATFORM_CHIP) && !defined(U560_CA7)
#define TRACE_OCM_LOG_TEST5   __attribute__((section(".ps_phy_ocm_s5"),aligned(64)))
#else
#define TRACE_OCM_LOG_TEST5
#endif


/************************** Function Delare *****************************/

void  usbdResetIntrHandler(struct Usb_DevData * usbdInstance);
void  Usbd_EnterSuspend_State(void);
void Usbd_EnterActive_State(void);
void usbd_vote_per1_sleep(uint8_t ucEnableSleep);


/************************** Variable Definitions *****************************/
TRACE_OCM_LOG_TEST5 struct dwc2_udc g_dwc2_udc;  //dwc2 handle
USB_NOCACHE_RAM_SETUP_PING_SECTION __attribute__((aligned(32))) SetupPacket setupPacket;
USB_NOCACHE_RAM_SETUP_PONG_SECTION __attribute__((aligned(32))) SetupPacket setupPacket0;

//usb hibernation context
USB_NOCACHE_HIBERNATION_SECTION usb_power_context_t usb_pwr_ctx;

/* DMA-visible descriptors live in NC TOPRAM in SG builds; legacy descriptor
 * builds use the NC USB control region. Software bookkeeping stays cached. */
#if U560_USB_RNDIS_TX_SG_ENABLE
__attribute__((section(".usb_sg_desc"), aligned(64)))
#else
USB_NOCACHE_RAM_SECTION __attribute__((aligned(8)))
#endif
usb_xfer_desc_t g_sg_desc_mem[SG_DESC_CONFIG_CNT];

#ifdef USBD_SG_COMPLETION_DEBUG
#define USB_SG_SNAP_DESC_MAX 12
typedef struct {
    volatile uint32_t seq;
    volatile uint32_t total_len;
    volatile uint32_t remain_len;
    volatile uint8_t  valid;
    /* 1 when len[] holds requested buffer lengths (legacy buf_list path).
     * Pipeline requests have no separate length store: the hardware already
     * replaced xfer_size with the residual, so len[] is meaningless there. */
    volatile uint8_t  lens_valid;
    volatile uint8_t  ep_idx;
    volatile uint8_t  num_descs;
    volatile uint8_t  cur;
    volatile uint32_t ctrl[USB_SG_SNAP_DESC_MAX];
    volatile uint32_t len[USB_SG_SNAP_DESC_MAX];
    volatile uint32_t rem[USB_SG_SNAP_DESC_MAX];
    volatile uint32_t buf[USB_SG_SNAP_DESC_MAX];
} usb_sg_snap_t;
static usb_sg_snap_t g_usb_sg_snap_in;
#endif

/* Descriptor memory now lives in the non-cacheable .usb_uncached region,
 * so the per-descriptor cache clean/invalidate helpers are no longer needed.
 * Ordering is enforced with DSB before the endpoint is enabled. */


static  uint8_t g_usb_plat_flag; // platform OS set bit
uint32_t g_usb_monTimer_start;
uint32_t g_usb_monTimer_stop;

/* Keep USB OS-detect timing local to the USB driver instead of coupling to GTime. */
static void usbd_os_detect_timer_start(void)
{
#ifndef U560_CM3
    dw_timer_start(PWM_TIMER1, 0);
    dw_timer_set(PWM_TIMER1, 0xffffffffU);
    dw_timer_start(PWM_TIMER1, 1);
    g_usb_monTimer_start = (uint32_t)dw_timer_current_value(PWM_TIMER1);
#else
    g_usb_monTimer_start = 0U;
#endif
}

static uint32_t usbd_os_detect_timer_elapsed(void)
{
#ifndef U560_CM3
    g_usb_monTimer_stop = (uint32_t)dw_timer_current_value(PWM_TIMER1);
    return g_usb_monTimer_start - g_usb_monTimer_stop;
#else
    return 0U;
#endif
}

Usbd_Config Usb_ConfigInfo ={  0,  USB_BASE, 0, 0 };   //used by unify wrapper api

void * getUsbd_config()
{
	return &Usb_ConfigInfo;
}

#ifdef HIBERNATION_NOOS_TEST

uint32_t g_usb_wakeup_flag;

uint32_t get_pmu_interrupt()
{
	uint32_t regVal;

	/*2- clean PMU interrupt*/
	regVal = USB_OTG_GLB->GPWRDN;
	USB_OTG_GLB->GPWRDN = regVal;

	return regVal;

}
#endif

/************************** Function Definitions *****************************/

static inline int dwc2_reset(void)
{
    //softreset only cost one loop <10us
    uint32_t timeout;

    timeout = 1000;
    while ((USB_OTG_GLB->GRSTCTL & USB_OTG_GRSTCTL_AHBIDL) == 0U) {
        if (--timeout == 0U) {
            io_printf("usb softreset timeout0\n");
            return -1;
        }
        usleep(10);
    }

    /* Core Soft Reset */
    USB_OTG_GLB->GRSTCTL |= USB_OTG_GRSTCTL_CSRST;

    timeout = 1000;
    while ((USB_OTG_GLB->GRSTCTL & USB_OTG_GRSTCTL_CSRSTDONE) != USB_OTG_GRSTCTL_CSRSTDONE) {
        if (--timeout == 0U) {
            USB_OTG_GLB->GRSTCTL &= ~USB_OTG_GRSTCTL_CSRST;
            io_printf("usb softreset timeout1\n");
            return -1;
        }
        usleep(10);
    }

    USB_OTG_GLB->GRSTCTL &= ~USB_OTG_GRSTCTL_CSRST;
    USB_OTG_GLB->GRSTCTL |= USB_OTG_GRSTCTL_CSRSTDONE;

    return 0;
}


static inline void usbd_delay(uint32_t count)
{
    while(count--)
    {
        asm volatile("");
    }
}

static inline int dwc2_core_init(void)
{
    int ret;
    uint32_t  hardChip=0;
#if defined(CONFIG_USB_HS)
    //USB_OTG_GLB->GCCFG &= ~(USB_OTG_GCCFG_PWRDWN);

    hardChip = *(uint32_t *)AON_SCRATCH_VERSION;

#ifdef U560_ROMBOOT
	CM3_ROM_HOOKS(usb_init_hook2,U560_AON_CU_BASE);
#endif
    if (hardChip > 0) { //FPGA PLAT

        /* Init The ULPI Interface */
        USB_OTG_GLB->GUSBCFG &= ~(USB_OTG_GUSBCFG_TSDPS | USB_OTG_GUSBCFG_ULPIFSLS | USB_OTG_GUSBCFG_PHYSEL);
    	USB_OTG_GLB->GUSBCFG |= 0x10;


        /* Select vbus source */
        USB_OTG_GLB->GUSBCFG &= ~(USB_OTG_GUSBCFG_ULPIEVBUSD | USB_OTG_GUSBCFG_ULPIEVBUSI);
    } else {

        /*Bit 6 =0 HighSpeed ，bit 4 = 0 utmi+ , bit3 = 1 16bit if*/
        USB_OTG_GLB->GUSBCFG &= ~(USB_OTG_GUSBCFG_PHYSEL | ((uint32_t)0x1 << 4));
        USB_OTG_GLB->GUSBCFG |=  ((uint32_t)0x1 << 3);
    }


    /* Reset after a PHY select */
    ret = dwc2_reset();
#else
    /* Select FS Embedded PHY */
    USB_OTG_GLB->GUSBCFG |= USB_OTG_GUSBCFG_PHYSEL;

    /* Reset after a PHY select */
    ret = dwc2_reset();
    /* Activate the USB Transceiver */
    USB_OTG_GLB->GCCFG |= USB_OTG_GCCFG_PWRDWN;
#endif
    return ret;
}

static inline void dwc2_set_mode(uint8_t mode)
{
    USB_OTG_GLB->GUSBCFG &= ~(USB_OTG_GUSBCFG_FHMOD | USB_OTG_GUSBCFG_FDMOD);

    if (mode == USB_OTG_MODE_HOST) {
        USB_OTG_GLB->GUSBCFG |= USB_OTG_GUSBCFG_FHMOD;
    } else if (mode == USB_OTG_MODE_DEVICE) {
        USB_OTG_GLB->GUSBCFG |= USB_OTG_GUSBCFG_FDMOD;
    }
}

static inline int dwc2_flush_rxfifo(void)
{
    volatile uint32_t count = 0;

    USB_OTG_GLB->GRSTCTL = USB_OTG_GRSTCTL_RXFFLSH;

    do {
        if (++count > 200000U) {
            return -1;
        }
    } while ((USB_OTG_GLB->GRSTCTL & USB_OTG_GRSTCTL_RXFFLSH) == USB_OTG_GRSTCTL_RXFFLSH);

    return 0;
}

static inline int dwc2_flush_txfifo(uint32_t num)
{
    volatile uint32_t count = 0U;

    USB_OTG_GLB->GRSTCTL = (USB_OTG_GRSTCTL_TXFFLSH | (num << 6));

    do {
        if (++count > 200000U) {
            return -1;
        }
    } while ((USB_OTG_GLB->GRSTCTL & USB_OTG_GRSTCTL_TXFFLSH) == USB_OTG_GRSTCTL_TXFFLSH);

    return 0;
}

static void dwc2_set_turnaroundtime_byspeed(uint8_t speed)
{
	uint32_t UsbTrd;

	if (speed == USB_OTG_SPEED_HIGH)
	{
	   UsbTrd = USBD_HS_TRDT_VALUE;
   	} else {
	   UsbTrd = USBD_DEFAULT_TRDT_VALUE;
    }

	USB_OTG_GLB->GUSBCFG &= ~USB_OTG_GUSBCFG_TRDT;
    USB_OTG_GLB->GUSBCFG |= (uint32_t)((UsbTrd << 10) & USB_OTG_GUSBCFG_TRDT);
}

static void dwc2_set_turnaroundtime(uint32_t hclk, uint8_t speed)
{
    uint32_t UsbTrd;

    /* The USBTRD is configured according to the tables below, depending on AHB frequency
  used by application. In the low AHB frequency range it is used to stretch enough the USB response
  time to IN tokens, the USB turnaround time, so to compensate for the longer AHB read access
  latency to the Data FIFO */
    if (speed == USB_OTG_SPEED_FULL) {
        if ((hclk >= 14200000U) && (hclk < 15000000U)) {
            /* hclk Clock Range between 14.2-15 MHz */
            UsbTrd = 0xFU;
        } else if ((hclk >= 15000000U) && (hclk < 16000000U)) {
            /* hclk Clock Range between 15-16 MHz */
            UsbTrd = 0xEU;
        } else if ((hclk >= 16000000U) && (hclk < 17200000U)) {
            /* hclk Clock Range between 16-17.2 MHz */
            UsbTrd = 0xDU;
        } else if ((hclk >= 17200000U) && (hclk < 18500000U)) {
            /* hclk Clock Range between 17.2-18.5 MHz */
            UsbTrd = 0xCU;
        } else if ((hclk >= 18500000U) && (hclk < 20000000U)) {
            /* hclk Clock Range between 18.5-20 MHz */
            UsbTrd = 0xBU;
        } else if ((hclk >= 20000000U) && (hclk < 21800000U)) {
            /* hclk Clock Range between 20-21.8 MHz */
            UsbTrd = 0xAU;
        } else if ((hclk >= 21800000U) && (hclk < 24000000U)) {
            /* hclk Clock Range between 21.8-24 MHz */
            UsbTrd = 0x9U;
        } else if ((hclk >= 24000000U) && (hclk < 27700000U)) {
            /* hclk Clock Range between 24-27.7 MHz */
            UsbTrd = 0x8U;
        } else if ((hclk >= 27700000U) && (hclk < 32000000U)) {
            /* hclk Clock Range between 27.7-32 MHz */
            UsbTrd = 0x7U;
        } else /* if(hclk >= 32000000) */
        {
            /* hclk Clock Range between 32-200 MHz */
            UsbTrd = 0x6U;
        }
    } else if (speed == USB_OTG_SPEED_HIGH) {
        UsbTrd = USBD_HS_TRDT_VALUE;
    } else {
        UsbTrd = USBD_DEFAULT_TRDT_VALUE;
    }

    USB_OTG_GLB->GUSBCFG &= ~USB_OTG_GUSBCFG_TRDT;
    USB_OTG_GLB->GUSBCFG |= (uint32_t)((UsbTrd << 10) & USB_OTG_GUSBCFG_TRDT);
}

static void dwc2_set_txfifo(uint8_t fifo, uint16_t size)
{
    uint8_t i;
    uint32_t Tx_Offset;

    /*  TXn min size = 16 words. (n  : Transmit FIFO index)
      When a TxFIFO is not used, the Configuration should be as follows:
          case 1 :  n > m    and Txn is not used    (n,m  : Transmit FIFO indexes)
         --> Txm can use the space allocated for Txn.
         case2  :  n < m    and Txn is not used    (n,m  : Transmit FIFO indexes)
         --> Txn should be configured with the minimum space of 16 words
     The FIFO is used optimally when used TxFIFOs are allocated in the top
         of the FIFO.Ex: use EP1 and EP2 as IN instead of EP1 and EP3 as IN ones.
     When DMA is used 3n * FIFO locations should be reserved for internal DMA registers */

    Tx_Offset = USB_OTG_GLB->GRXFSIZ;

    if (fifo == 0U) {
        USB_OTG_GLB->DIEPTXF0_HNPTXFSIZ = ((uint32_t)size << 16) | Tx_Offset;
    } else {
        Tx_Offset += (USB_OTG_GLB->DIEPTXF0_HNPTXFSIZ) >> 16;
        for (i = 0U; i < (fifo - 1U); i++) {
            Tx_Offset += (USB_OTG_GLB->DIEPTXF[i] >> 16);
        }

        /* Multiply Tx_Size by 2 to get higher performance */
        USB_OTG_GLB->DIEPTXF[fifo - 1U] = ((uint32_t)size << 16) | Tx_Offset;
    }
}

static uint8_t dwc2_get_devspeed(void)
{
    uint8_t speed;
    uint32_t DevEnumSpeed = USB_OTG_DEV->DSTS & USB_OTG_DSTS_ENUMSPD;

    if (DevEnumSpeed == DSTS_ENUMSPD_HS_PHY_30MHZ_OR_60MHZ) {
        speed = USB_OTG_SPEED_HIGH;
    } else if ((DevEnumSpeed == DSTS_ENUMSPD_FS_PHY_30MHZ_OR_60MHZ) ||
               (DevEnumSpeed == DSTS_ENUMSPD_FS_PHY_48MHZ)) {
        speed = USB_OTG_SPEED_FULL;
    } else {
        speed = 0xFU;
    }

    return speed;
}

static inline void dwc2_ep0_start_read_setup_descdma(uint8_t *psetup)
{
    ep_sg_transfer_t * out_ep_ts_ptr = &g_dwc2_udc.setup_sg_xfter;
    usb_xfer_desc_t * usb_xfer_desc_ptr = &out_ep_ts_ptr->desc_list[0];
    usb_xfer_buf_t * usb_xfer_buf_ptr = &out_ep_ts_ptr->buf_list[0];

    usb_xfer_desc_ptr->ctrl.ctrl32 = 0;
    usb_xfer_desc_ptr->ctrl.out.bs = 3;

    usb_xfer_desc_ptr->buf_ptr = (uint32_t)(uintptr_t)psetup;
    usb_xfer_desc_ptr->ctrl.out.ioc = 1;
    usb_xfer_desc_ptr->ctrl.out.mtrf = 0;
    usb_xfer_desc_ptr->ctrl.out.xfer_size = 8;
    usb_xfer_desc_ptr->ctrl.out.l = 1;

    usb_xfer_buf_ptr->xfer_buf = (uint8_t *)psetup;
    usb_xfer_buf_ptr->xfer_len = 8;

    usb_xfer_desc_ptr->ctrl.out.bs = 0;
    __asm volatile ( "dsb sy" : : : "memory" );

#ifdef CONFIG_USB_DWC2_DMA_ENABLE

#if  (CONFIG_CPTOP_VERSION==0x1)
    COM_ASSERT(0);
#else
    USB_OTG_OUTEP(0U)->DOEPDMA = (uint32_t)(out_ep_ts_ptr->desc_list);
#endif

    /* EP enable */
    USB_OTG_OUTEP(0U)->DOEPCTL |= USB_OTG_DOEPCTL_EPENA | USB_OTG_DOEPCTL_USBAEP;

#endif
}


static inline void dwc2_ep0_start_read_setup_bufferdma(uint8_t *psetup)
{
    USB_OTG_OUTEP(0U)->DOEPTSIZ = 0U;
    USB_OTG_OUTEP(0U)->DOEPTSIZ |= (USB_OTG_DOEPTSIZ_PKTCNT & (1U << 19));
    USB_OTG_OUTEP(0U)->DOEPTSIZ |= (3U * 8U);
    USB_OTG_OUTEP(0U)->DOEPTSIZ |= USB_OTG_DOEPTSIZ_STUPCNT;

#ifdef CONFIG_USB_DWC2_DMA_ENABLE

#if  (CONFIG_CPTOP_VERSION==0x1)
    if (((uintptr_t)psetup & 0xFFF00000U) == DMA_MEM_LLRAM_REMAP_OFFSET) {
        USB_OTG_OUTEP(0U)->DOEPDMA = (uint32_t)(psetup - DMA_MEM_LLRAM_REMAP_OFFSET); // use llram need sub 0x80800000
    } else  {
        USB_OTG_OUTEP(0U)->DOEPDMA = (uint32_t)(psetup); // use llram need sub 0x80800000
    }
#else

    USB_OTG_OUTEP(0U)->DOEPDMA = (uint32_t)(psetup);

#endif
    /* EP enable */
    USB_OTG_OUTEP(0U)->DOEPCTL |= USB_OTG_DOEPCTL_EPENA | USB_OTG_DOEPCTL_USBAEP;
#endif
}


void dwc2_ep0_start_read_setup(uint8_t *psetup)
{

#ifdef  USBD_DRIVER_DEBUG
	usbd_debug_sp_record(0);
#endif

	if (USING_DESC_DMA)
	{
		dwc2_ep0_start_read_setup_descdma(psetup);
	}
	else
	{
		dwc2_ep0_start_read_setup_bufferdma(psetup);
	}
}

void dwc2_ep_write(uint8_t ep_idx, uint8_t *src, uint16_t len)
{
    uint32_t *pSrc = (uint32_t *)src;
    uint32_t count32b, i;

    count32b = ((uint32_t)len + 3U) / 4U;
    for (i = 0U; i < count32b; i++) {
        USB_OTG_FIFO((uint32_t)ep_idx) = __UNALIGNED_UINT32_READ(pSrc);
        pSrc++;
    }
}

void dwc2_ep_read(uint8_t *dest, uint16_t len)
{
    uint32_t *pDest = (uint32_t *)dest;
    uint32_t i;
    uint32_t count32b = ((uint32_t)len + 3U) / 4U;

    for (i = 0U; i < count32b; i++) {
        __UNALIGNED_UINT32_WRITE(pDest, USB_OTG_FIFO(0U));
        pDest++;
    }
}

static void dwc2_tx_fifo_empty_procecss(uint8_t ep_idx)
{
    uint32_t len;
    uint32_t len32b;
    uint32_t fifoemptymsk;

    len = g_dwc2_udc.in_ep[ep_idx].xfer_len - g_dwc2_udc.in_ep[ep_idx].actual_xfer_len;
    if (len > g_dwc2_udc.in_ep[ep_idx].ep_mps) {
        len = g_dwc2_udc.in_ep[ep_idx].ep_mps;
    }

    len32b = (len + 3U) / 4U;

    while (((USB_OTG_INEP(ep_idx)->DTXFSTS & USB_OTG_DTXFSTS_INEPTFSAV) >= len32b) &&
           (g_dwc2_udc.in_ep[ep_idx].actual_xfer_len < g_dwc2_udc.in_ep[ep_idx].xfer_len) && (g_dwc2_udc.in_ep[ep_idx].xfer_len != 0U)) {
        /* Write the FIFO */
        len = g_dwc2_udc.in_ep[ep_idx].xfer_len - g_dwc2_udc.in_ep[ep_idx].actual_xfer_len;
        if (len > g_dwc2_udc.in_ep[ep_idx].ep_mps) {
            len = g_dwc2_udc.in_ep[ep_idx].ep_mps;
        }

        dwc2_ep_write(ep_idx, g_dwc2_udc.in_ep[ep_idx].xfer_buf, len);
        g_dwc2_udc.in_ep[ep_idx].xfer_buf += len;
        g_dwc2_udc.in_ep[ep_idx].actual_xfer_len += len;
    }

    if (g_dwc2_udc.in_ep[ep_idx].xfer_len <= g_dwc2_udc.in_ep[ep_idx].actual_xfer_len) {
        fifoemptymsk = (uint32_t)(0x1UL << (ep_idx & 0x0f));
        USB_OTG_DEV->DIEPEMPMSK &= ~fifoemptymsk;
    }
}

/**
  * @brief  dwc2_get_glb_intstatus: return the global USB interrupt status
  * @retval status
  */
static inline uint32_t dwc2_get_glb_intstatus(void)
{
    uint32_t tmpreg;

    tmpreg = USB_OTG_GLB->GINTSTS;

#ifdef  USBD_DRIVER_DEBUG
    UsbDDebugDrvCtrl_t *usbDDebugDrvCtrlPtr = usbd_debug_get_ctrl();
    if (usbDDebugDrvCtrlPtr != NULL) {
        usbDDebugDrvCtrlPtr->glb_intReg = tmpreg;
    }
#endif

    tmpreg &= USB_OTG_GLB->GINTMSK;

    return tmpreg;
}

/**
  * @brief  dwc2_get_outeps_intstatus: return the USB device OUT endpoints interrupt status
  * @retval status
  */
static inline uint32_t dwc2_get_outeps_intstatus(void)
{
    uint32_t tmpreg;

    tmpreg = USB_OTG_DEV->DAINT;
    tmpreg &= USB_OTG_DEV->DAINTMSK;

    return ((tmpreg & 0xffff0000U) >> 16);
}

/**
  * @brief  dwc2_get_ineps_intstatus: return the USB device IN endpoints interrupt status
  * @retval status
  */
static inline uint32_t dwc2_get_ineps_intstatus(void)
{
    uint32_t tmpreg;

    tmpreg = USB_OTG_DEV->DAINT;
    tmpreg &= USB_OTG_DEV->DAINTMSK;

    return ((tmpreg & 0xFFFFU));
}

/**
  * @brief  Returns Device OUT EP Interrupt register
  * @param  epnum  endpoint number
  *          This parameter can be a value from 0 to 15
  * @retval Device OUT EP Interrupt register
  */
static inline uint32_t dwc2_get_outep_intstatus(uint8_t epnum)
{
    uint32_t tmpreg,DoepintReg;

    DoepintReg = USB_OTG_OUTEP((uint32_t)epnum)->DOEPINT;
    if (epnum == 0U) {
#ifdef USB_EP0_TRACE
        io_printf("usbd ep0 raw DOEPINT=0x%08x DOEPMSK=0x%08x\r\n",
                DoepintReg, USB_OTG_DEV->DOEPMSK);
#endif
    }
    USB_OTG_OUTEP(epnum)->DOEPINT = DoepintReg;

#ifdef  USBD_DRIVER_DEBUG
    UsbDDebugDrvCtrl_t *usbDDebugDrvCtrlPtr = usbd_debug_get_ctrl();
    if (usbDDebugDrvCtrlPtr != NULL) {
        usbDDebugDrvCtrlPtr->ep_out_intReg = DoepintReg;
    }
#endif


    tmpreg = DoepintReg & USB_OTG_DEV->DOEPMSK;

#ifdef USB_SETUP_INT_WORKAROUND
    /*
     * In buffer DMA mode the controller reports SETUP reception with
     * STPKTRX (bit15) instead of surfacing STUP (bit3) through the
     * endpoint interrupt mask path. Map it back to STUP for EP0 so the
     * existing Chapter9 flow can stay aligned with the original driver.
     */
    if ((epnum == 0U) && (!USING_DESC_DMA) &&
        ((DoepintReg & USB_OTG_DOEPINT_STPKTRX) == USB_OTG_DOEPINT_STPKTRX)) {
        tmpreg |= USB_OTG_DOEPINT_STUP;
    }
#endif

    return tmpreg;
}

/**
  * @brief  Returns Device IN EP Interrupt register
  * @param  epnum  endpoint number
  *          This parameter can be a value from 0 to 15
  * @retval Device IN EP Interrupt register
  */
static inline uint32_t dwc2_get_inep_intstatus(uint8_t epnum)
{
    uint32_t tmpreg, msk, emp , DiepintReg;

    msk = USB_OTG_DEV->DIEPMSK;
    emp = USB_OTG_DEV->DIEPEMPMSK;
    msk |= ((emp >> (epnum & 0x0f)) & 0x1U) << 7;

    DiepintReg = USB_OTG_INEP((uint32_t)epnum)->DIEPINT;
    USB_OTG_INEP(epnum)->DIEPINT = DiepintReg;

#ifdef  USBD_DRIVER_DEBUG
    UsbDDebugDrvCtrl_t *usbDDebugDrvCtrlPtr = usbd_debug_get_ctrl();
    if (usbDDebugDrvCtrlPtr != NULL) {
        usbDDebugDrvCtrlPtr->ep_in_intReg = DiepintReg;
    }
#endif

    tmpreg = DiepintReg & msk;


    return tmpreg;
}


void usb_ep_xfer_desc_malloc(uint8_t desc_number,ep_sg_transfer_t * sg_ep_xfer, void * cb)
{
	uint8_t desc_cnt,remain_cnt,offsetinx;
	uint32_t used_cnt = g_dwc2_udc.sg_phys_addr.used_cnt;

	if (used_cnt >= SG_DESC_CONFIG_CNT)
	{
		/* Pool exhausted: hand out an unusable slice instead of indexing past
		 * the end of g_sg_desc_mem. Callers see cfg_desc_num == 0 and every
		 * append returns -3; the static assert in dw_usb2_hw.h keeps the fixed
		 * allocation schedule from reaching this state. */
		COM_ASSERT(0);
		sg_ep_xfer->buf_list = NULL;
		sg_ep_xfer->desc_list = NULL;
		sg_ep_xfer->cfg_desc_num = 0U;
		sg_ep_xfer->num_descs = 0U;
		sg_ep_xfer->current_desc_idx = 0U;
		sg_ep_xfer->startinx = (uint8_t)SG_DESC_CONFIG_CNT;
		sg_ep_xfer->done_callback = cb;
		return;
	}
	remain_cnt = (uint8_t)(SG_DESC_CONFIG_CNT - used_cnt);
	COM_ASSERT(remain_cnt > 0);

	if (desc_number <= remain_cnt)
	{
		desc_cnt = desc_number;
	}
	else
	{
		desc_cnt = remain_cnt;
	}

	offsetinx = used_cnt;

	sg_ep_xfer->buf_list = &g_dwc2_udc.sg_phys_addr.xfer_buf_mem[offsetinx];
	sg_ep_xfer->desc_list = &g_dwc2_udc.sg_phys_addr.xfer_desc_mem[offsetinx];
	sg_ep_xfer->cfg_desc_num = desc_cnt;
	sg_ep_xfer->num_descs = 0;
	sg_ep_xfer->current_desc_idx = 0;
	sg_ep_xfer->startinx = offsetinx;
	sg_ep_xfer->done_callback=cb;
	g_dwc2_udc.sg_phys_addr.used_cnt += desc_cnt;

	//io_printf("sg xfter offset inx == %d\n",offsetinx);

}

void usb_dc_low_level_init(void)
{
    io_printf("usb dma mode = %s\n", USING_DESC_DMA ? "sg-dma" : "buffer-dma");
#ifdef USBD_DRIVER_DEBUG
    usbd_debug_init();
    io_printf("usb debug ctrl @ 0x%08lx (ep_record[%u])\n",
              (unsigned long)&g_usbd_debug_ctrl_inst, (unsigned int)USB_NUM_BIDIR_ENDPOINTS);
#endif
    USB_LOG_INFO("usb global phy ---\n");
    USB_LOG_INFO("USBCFG:0x%08x\n", USB_OTG_GLB->GUSBCFG);
    USB_LOG_INFO("PCGCCTL:0x%08x\n", USB_OTG_PCGCCTL);

    USB_LOG_INFO("usb device  ---\n");
    USB_LOG_INFO("dcfg:%08x\n", USB_OTG_DEV->DCFG);
    USB_LOG_INFO("dctl:%08x\n", USB_OTG_DEV->DCTL);
    g_dwc2_udc.ResetIntrHandler = usbdResetIntrHandler;

	g_dwc2_udc.sg_phys_addr.used_cnt = 0;
	g_dwc2_udc.sg_phys_addr.xfer_desc_mem = g_sg_desc_mem;
	if (USING_DESC_DMA)
	{
		/*
		 USB_RNDIS_IRQ_EP              1
		 USB_RNDIS_BULK_IN_EP          2
		 USB_RNDIS_BULK_OUT_EP         3
		 USB_VCP_TRC_IRQ_EP            4
		 USB_VCP_TRC_BULK_IN_EP        5
		 USB_VCP_TRC_BULK_OUT_EP       6
		 USB_VCP_DIAG_IRQ_EP           7
		 USB_VCP_DIAG_BULK_IN_EP       8
		 USB_VCP_DIAG_BULK_OUT_EP      9
		 USB_VCP_AT_IRQ_IN_EP   	   10
		 USB_VCP_AT_BULK_IN_EP   	   11
		 USB_VCP_AT_BULK_OUT_EP   	   12
	 	*/
	 	uint8_t inep_inx[8] = {0,1,4,5,7,8,10,11};
		uint8_t outep_inx[5] = {0,3,6,9,12};

		for (int i=0; i<8; i++)
		{
			usb_ep_xfer_desc_malloc(1,&g_dwc2_udc.in_ep[inep_inx[i]].ep_sg_xfter,NULL);
		}

		for (int i=0; i<5; i++)
		{
			usb_ep_xfer_desc_malloc(1,&g_dwc2_udc.out_ep[outep_inx[i]].ep_sg_xfter,NULL);
		}

		/*setup*/
		usb_ep_xfer_desc_malloc(1,&g_dwc2_udc.setup_sg_xfter,NULL);

#if defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1
        if (dc_profile) {
            for (unsigned ep=1; ep<USB_NUM_BIDIR_ENDPOINTS; ++ep) {
                if (dc_profile->extra_in & (1U<<ep))
                    usb_ep_xfer_desc_malloc(1,&g_dwc2_udc.in_ep[ep].ep_sg_xfter,NULL);
                if (dc_profile->extra_out & (1U<<ep))
                    usb_ep_xfer_desc_malloc(1,&g_dwc2_udc.out_ep[ep].ep_sg_xfter,NULL);
            }
        }
#endif
        /* RNDIS legacy single request; pipeline uses independent slabs. */
		usb_ep_xfer_desc_malloc(RNDIS_XFER_DESC_SIZE,&g_dwc2_udc.in_ep[2].ep_sg_xfter,NULL); // USB_RNDIS_BULK_IN_EP = 2

	}
}

void usb_dc_low_level_deinit(void)
{
    if (USING_DESC_DMA)
    {
        uint8_t i;
        uint8_t inep_inx[8] = {0, 1, 4, 5, 7, 8, 10, 11};
        uint8_t outep_inx[5] = {0, 3, 6, 9, 12};

        /* Reset SGDMA descriptor counters */
        for (i = 0; i < 8; i++) {
            g_dwc2_udc.in_ep[inep_inx[i]].ep_sg_xfter.num_descs = 0;
            g_dwc2_udc.in_ep[inep_inx[i]].ep_sg_xfter.current_desc_idx = 0;
        }
        for (i = 0; i < 5; i++) {
            g_dwc2_udc.out_ep[outep_inx[i]].ep_sg_xfter.num_descs = 0;
            g_dwc2_udc.out_ep[outep_inx[i]].ep_sg_xfter.current_desc_idx = 0;
        }
        g_dwc2_udc.setup_sg_xfter.num_descs = 0;
        g_dwc2_udc.setup_sg_xfter.current_desc_idx = 0;

        /* rndis ep: allocated separately in usb_dc_low_level_init() */
        g_dwc2_udc.in_ep[2].ep_sg_xfter.num_descs = 0; // USB_RNDIS_BULK_IN_EP = 2
        g_dwc2_udc.in_ep[2].ep_sg_xfter.current_desc_idx = 0;

#if defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1
        /* Mirror the extra endpoints allocated for the MSC profile */
        if (dc_profile) {
            for (i = 1; i < USB_NUM_BIDIR_ENDPOINTS; i++) {
                if (dc_profile->extra_in & (1U << i)) {
                    g_dwc2_udc.in_ep[i].ep_sg_xfter.num_descs = 0;
                    g_dwc2_udc.in_ep[i].ep_sg_xfter.current_desc_idx = 0;
                }
                if (dc_profile->extra_out & (1U << i)) {
                    g_dwc2_udc.out_ep[i].ep_sg_xfter.num_descs = 0;
                    g_dwc2_udc.out_ep[i].ep_sg_xfter.current_desc_idx = 0;
                }
            }
        }
#endif

        /* Clear the descriptor pool content */
        memset(g_sg_desc_mem, 0, sizeof(g_sg_desc_mem));
        memset(g_dwc2_udc.sg_phys_addr.xfer_buf_mem, 0,
               sizeof(g_dwc2_udc.sg_phys_addr.xfer_buf_mem));
        g_dwc2_udc.sg_phys_addr.used_cnt = 0;

#ifdef USBD_SG_COMPLETION_DEBUG
        /* Drop the last-IN snapshot: it belongs to the session being torn
         * down and must not be printed by a later dump. */
        g_usb_sg_snap_in.seq = 0;
        g_usb_sg_snap_in.valid = 0;
#endif
    }
}



int usb_dc_init(uint8_t ucIsFromTask)
{
    int recovering=dc_stop_failed;
    dc_stop_failed=1;
    int ret;

    //g_dwc2_udc.StartChck = 0;
    usbd_vote_per1_sleep(0);

    usb_dc_low_level_init();
#if (CONFIG_USB_DBG_LEVEL >= USB_DBG_INFO) || (defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1)
    uint32_t hwcfg2 = USB_OTG_GLB->GHWCFG2;
    uint32_t endpoints = ((hwcfg2 >> 10) & 15U) + 1U;
#endif
#if (CONFIG_USB_DBG_LEVEL >= USB_DBG_INFO)
    /*
        Full-Speed PHY Interface Type (FSPhyType)
        2'b00: Full-speed interface not supported
        2'b01: Dedicated full-speed interface
        2'b10: FS pins shared with UTMI+ pins
        2'b11: FS pins shared with ULPI pins

        High-Speed PHY Interface Type (HSPhyType)
        2'b00: High-Speed interface not supported
        2'b01: UTMI+
        2'b10: ULPI
        2'b11: UTMI+ and ULPI

        Architecture (OtgArch)
        2'b00: Slave-Only
        2'b01: External DMA
        2'b10: Internal DMA
        Others: Reserved
    */
    uint32_t fsphy_type = (hwcfg2 >> 8) & 3U;
    uint32_t hsphy_type = (hwcfg2 >> 6) & 3U;
    uint32_t dma_support = (hwcfg2 >> 3) & 3U;

    USB_LOG_INFO("========== dwc2 udc params ==========\r\n");
    USB_LOG_INFO("CID:%08x\r\n", USB_OTG_GLB->CID);
    USB_LOG_INFO("GSNPSID:%08x\r\n", USB_OTG_GLB->GSNPSID);
    USB_LOG_INFO("GHWCFG1:%08x\r\n", USB_OTG_GLB->GHWCFG1);
    USB_LOG_INFO("GHWCFG2:%08x\r\n", USB_OTG_GLB->GHWCFG2);
    USB_LOG_INFO("GHWCFG3:%08x\r\n", USB_OTG_GLB->GHWCFG3);
    USB_LOG_INFO("GHWCFG4:%08x\r\n", USB_OTG_GLB->GHWCFG4);

    USB_LOG_INFO("dwc2 fsphy type:%d, hsphy type:%d, dma support:%d\r\n", fsphy_type, hsphy_type, dma_support);
    USB_LOG_INFO("dwc2 has %d endpoints, default config: %d endpoints\r\n", endpoints, USB_NUM_BIDIR_ENDPOINTS);
    USB_LOG_INFO("=================================\r\n");
#endif

    if (g_dwc2_udc.ResetState == RST_START_REQ)
    {
        USB_OTG_DEV->DCTL |= USB_OTG_DCTL_SDIS;
    }

    USB_OTG_GLB->GAHBCFG &= ~USB_OTG_GAHBCFG_GINT;

    ret = dwc2_core_init();
    if (ret != 0) {
        USB_OTG_DEV->DCTL |= USB_OTG_DCTL_SDIS;
        return ret;
    }
#if defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1
    /* Core reset may clear SDIS. Keep the composite off the bus until the
     * upper layer has installed callbacks and explicitly starts it. */
    if (dc_profile && (dc_profile->flags & USB_DC_DEFER_ATTACH)) USB_OTG_DEV->DCTL |= USB_OTG_DCTL_SDIS;
#endif

    /* Force Device Mode , must wait 25ms after Set by UG*/
    dwc2_set_mode(USB_OTG_MODE_DEVICE);

#ifdef ZYNQ_ARM
    if(ucIsFromTask)
    {
        #ifndef U560_CM3
        #ifndef CR8_NOOS_PROJECT
        if (PLAT_getChipVersion() == CHIP_ASIC_VERSION)
        {
            vTaskDelay(25);
        }
        #endif
        #endif
    }
    else
#endif
    {
	    usleep(25*1000);
    }

    for (uint8_t i = 0U; i < 15U; i++) {
        USB_OTG_GLB->DIEPTXF[i] = 0U;
    }

#if defined(STM32F7) || defined(STM32H7) || defined(STM32L4)
#ifdef CONFIG_DWC2_VBUS_SENSING_ENABLE
    /* Enable HW VBUS sensing */
    USB_OTG_GLB->GCCFG |= USB_OTG_GCCFG_VBDEN;
#else
    /* Deactivate VBUS Sensing B */
    USB_OTG_GLB->GCCFG &= ~USB_OTG_GCCFG_VBDEN;

    /* B-peripheral session valid override enable */
    USB_OTG_GLB->GOTGCTL |= USB_OTG_GOTGCTL_BVALOEN;
    USB_OTG_GLB->GOTGCTL |= USB_OTG_GOTGCTL_BVALOVAL;
#endif
#else
#ifdef CONFIG_DWC2_VBUS_SENSING_ENABLE
    /* Enable HW VBUS sensing */
    USB_OTG_GLB->GCCFG &= ~USB_OTG_GCCFG_NOVBUSSENS;
    USB_OTG_GLB->GCCFG |= USB_OTG_GCCFG_VBUSBSEN;
#else
#ifdef CONFIG_DWC2_GD32
    USB_OTG_GLB->GCCFG |= USB_OTG_GCCFG_VBUSBSEN | USB_OTG_GCCFG_VBUSASEN;
#else
    /*
     * Disable HW VBUS sensing. VBUS is internally considered to be always
     * at VBUS-Valid level (5V).
     */
    //USB_OTG_GLB->GCCFG |= USB_OTG_GCCFG_NOVBUSSENS;
    //USB_OTG_GLB->GCCFG &= ~USB_OTG_GCCFG_VBUSBSEN;
    //USB_OTG_GLB->GCCFG &= ~USB_OTG_GCCFG_VBUSASEN;
#endif
#endif
#endif
    /* Restart the Phy Clock */
    USB_OTG_PCGCCTL = 0U;

    /* Device mode configuration */
    USB_OTG_DEV->DCFG |= DCFG_FRAME_INTERVAL_80;

#if CONFIG_USB_DWC2_PORT == HS_PORT
#if defined(CONFIG_USB_HS)
    /* Set Core speed to High speed mode */
    USB_OTG_DEV->DCFG |= USB_OTG_SPEED_HIGH;
#else

    USB_OTG_DEV->DCFG |= USB_OTG_SPEED_HIGH_IN_FULL;
#endif
#else
    USB_OTG_DEV->DCFG |= USB_OTG_SPEED_FULL;
#endif

	if (USING_DESC_DMA)
	{
		USB_OTG_DEV->DCFG |= DCFG_DESC_DMA_ENABLE;
	}

	//flush all Endpoint tx rx fifo
    ret = dwc2_flush_txfifo(0x10U);
    ret = dwc2_flush_rxfifo();

    /* Clear all pending Device Interrupts */
    USB_OTG_DEV->DIEPMSK = 0U;
    USB_OTG_DEV->DOEPMSK = 0U;
    USB_OTG_DEV->DAINTMSK = 0U;

    /* Disable all interrupts. */
    USB_OTG_GLB->GINTMSK = 0U;
    /* Clear any pending interrupts */
    USB_OTG_GLB->GINTSTS = 0xBFFFFFFFU;

    /* Enable interrupts matching to the Device mode ONLY */
    USB_OTG_GLB->GINTMSK = USB_OTG_GINTMSK_USBRST | USB_OTG_GINTMSK_ENUMDNEM |
                           USB_OTG_GINTMSK_OEPINT | USB_OTG_GINTMSK_IEPINT |
                           USB_OTG_GINTMSK_IISOIXFRM | USB_OTG_GINTMSK_PXFRM_IISOOXFRM;

#ifdef CONFIG_USB_DWC2_DMA_ENABLE
    if ((USB_OTG_GLB->GHWCFG2 & (0x3U << 3)) == 0U) {
        USB_LOG_ERR("This dwc2 version does not support dma, so stop working\r\n");
    }

    USB_OTG_GLB->GAHBCFG |= USB_OTG_GAHBCFG_HBSTLEN_2;
    USB_OTG_GLB->GAHBCFG |= USB_OTG_GAHBCFG_DMAEN;
#else
    USB_OTG_GLB->GINTMSK |= USB_OTG_GINTMSK_RXFLVLM;
#endif

#if CONFIG_DWC2_VBUS_SENSING
    USB_OTG_GLB->GINTMSK |= (USB_OTG_GINTMSK_OTGINT | USB_OTG_GINTMSK_SRQIM);
#endif

#if 0
    USB_OTG_GLB->GINTMSK |= USB_OTG_GINTMSK_SOFM;
#endif

#if defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1
    if (dc_profile) {
        uint32_t tx_bytes[16] = {
            CONFIG_USB_DWC2_TX0_FIFO_SIZE, CONFIG_USB_DWC2_TX1_FIFO_SIZE,
            CONFIG_USB_DWC2_TX2_FIFO_SIZE, CONFIG_USB_DWC2_TX3_FIFO_SIZE,
            CONFIG_USB_DWC2_TX4_FIFO_SIZE, CONFIG_USB_DWC2_TX5_FIFO_SIZE,
            CONFIG_USB_DWC2_TX6_FIFO_SIZE, CONFIG_USB_DWC2_TX7_FIFO_SIZE,
            CONFIG_USB_DWC2_TX8_FIFO_SIZE, CONFIG_USB_DWC2_TX9_FIFO_SIZE,
            CONFIG_USB_DWC2_TX10_FIFO_SIZE, CONFIG_USB_DWC2_TX11_FIFO_SIZE,
            CONFIG_USB_DWC2_TX12_FIFO_SIZE, 0, 0, 0
        };
        uint32_t tx_words=0, rx_words=CONFIG_USB_DWC2_RX_FIFO_SIZE/4;
        uint32_t depth=USB_OTG_GLB->GHWCFG3 >> 16;
        uint32_t fifo_limit;
        uint32_t old_tx_words=0;
        for (uint32_t i=1; i<16; ++i) {
            uint32_t dir=(USB_OTG_GLB->GHWCFG1 >> (i*2)) & 3U;
            if (((dc_profile->extra_in & (1U<<i)) && (i>=endpoints || dir==2 || dir==3)) ||
                ((dc_profile->extra_out & (1U<<i)) && (i>=endpoints || dir==1 || dir==3))) return -1;
            if (dc_profile->tx_fifo_bytes[i]) tx_bytes[i]=dc_profile->tx_fifo_bytes[i];
        }
        for (uint32_t i=0; i<16; ++i) tx_words+=tx_bytes[i]/4;
        /* Keep the original layout's unused tail. It may be reserved by
         * this core for endpoint/DMA information, not available packet RAM. */
        for (uint32_t i=0; i<13; ++i) old_tx_words+=tx_bytes[i]/4;
        fifo_limit=rx_words+old_tx_words;
        if (fifo_limit>depth) fifo_limit=depth;
        if (fifo_limit < tx_words+256U) {
            io_printf("usb: endpoint FIFO resources unavailable\n");
            return -1;
        }
        /* Preserve all existing TX FIFOs. Borrow only the necessary RX space. */
        if (rx_words+tx_words>fifo_limit) rx_words=fifo_limit-tx_words;
        USB_OTG_GLB->GRXFSIZ=rx_words;
        for (uint32_t i=0; i<sizeof(tx_bytes)/sizeof(tx_bytes[0]); ++i) dwc2_set_txfifo(i,tx_bytes[i]/4);
        /* EPINFO must start after the expanded FIFO layout (DWC2 GDFIFOCFG). */
        USB_OTG_GLB->GDFIFOCFG=depth | ((rx_words+tx_words)<<16);
        dwc2_flush_txfifo(0x10U);
        dwc2_flush_rxfifo();
    } else
#endif
    {
    USB_OTG_GLB->GRXFSIZ = (CONFIG_USB_DWC2_RX_FIFO_SIZE / 4);

    dwc2_set_txfifo(0, CONFIG_USB_DWC2_TX0_FIFO_SIZE / 4);
    dwc2_set_txfifo(1, CONFIG_USB_DWC2_TX1_FIFO_SIZE / 4);
    dwc2_set_txfifo(2, CONFIG_USB_DWC2_TX2_FIFO_SIZE / 4);
    dwc2_set_txfifo(3, CONFIG_USB_DWC2_TX3_FIFO_SIZE / 4);
    dwc2_set_txfifo(4, CONFIG_USB_DWC2_TX4_FIFO_SIZE / 4);
    dwc2_set_txfifo(5, CONFIG_USB_DWC2_TX5_FIFO_SIZE / 4);
	dwc2_set_txfifo(6, CONFIG_USB_DWC2_TX6_FIFO_SIZE / 4);
	dwc2_set_txfifo(7, CONFIG_USB_DWC2_TX7_FIFO_SIZE / 4);
	dwc2_set_txfifo(8, CONFIG_USB_DWC2_TX8_FIFO_SIZE / 4);
	dwc2_set_txfifo(9, CONFIG_USB_DWC2_TX9_FIFO_SIZE / 4);
	dwc2_set_txfifo(10, CONFIG_USB_DWC2_TX10_FIFO_SIZE / 4);
	dwc2_set_txfifo(11, CONFIG_USB_DWC2_TX11_FIFO_SIZE / 4);
	dwc2_set_txfifo(12, CONFIG_USB_DWC2_TX12_FIFO_SIZE / 4);

    //dwc2_set_txfifo(13, CONFIG_USB_DWC2_TX13_FIFO_SIZE / 4);
	//dwc2_set_txfifo(14, CONFIG_USB_DWC2_TX14_FIFO_SIZE / 4);
	//dwc2_set_txfifo(15, CONFIG_USB_DWC2_TX15_FIFO_SIZE / 4);

    }

    /* Hardware reset has completed; old DMA ownership is now retired. */
    for (unsigned ep=0; ep<USB_NUM_BIDIR_ENDPOINTS; ++ep) {
        g_dwc2_udc.in_ep[ep].sg_request = NULL;
        g_dwc2_udc.in_ep[ep].ep_sg_xfter.num_descs=0;
        g_dwc2_udc.in_ep[ep].ep_sg_xfter.current_desc_idx=0;
        g_dwc2_udc.out_ep[ep].ep_sg_xfter.num_descs=0;
        g_dwc2_udc.out_ep[ep].ep_sg_xfter.current_desc_idx=0;
    }
    /* Invalidate queued function work while submissions are still blocked.
     * Only now is it safe for the upper layer to release old DMA buffers. */
    if (recovering) usbd_event_recovery_handler(ucIsFromTask==0);
    dc_stop_failed=0;
    USB_OTG_GLB->GAHBCFG |= USB_OTG_GAHBCFG_GINT;
    //USB_OTG_DEV->DCTL &= ~USB_OTG_DCTL_SDIS;

    return ret;
}


int usb_dc_deinit(void)
{
    if (dc_stop_failed) return -1;

    /* Pending/disabled acknowledgements must remain visible until every SG
     * endpoint is confirmed stopped. In particular do not erase EPDISD first. */
    if (!USING_DESC_DMA) {
        for (uint8_t i = 0U; i < USB_NUM_BIDIR_ENDPOINTS; i++) {
            USB_OTG_INEP(i)->DIEPINT = 0xFB7FU;
            USB_OTG_OUTEP(i)->DOEPINT = 0xFB7FU;
        }
    }

    /* Clear interrupt masks */
    USB_OTG_DEV->DIEPMSK = 0U;
    USB_OTG_DEV->DOEPMSK = 0U;
    USB_OTG_DEV->DAINTMSK = 0U;

    /* The device may still have active DMA when the host resets.
     * Stop its endpoints before flushing; the flush is below the loop. */
    if (!USING_DESC_DMA && !(dc_profile && (dc_profile->flags & USB_DC_DMA_STOP))) {
        dwc2_flush_txfifo(0x10U);
        dwc2_flush_rxfifo();
    }

    for (uint8_t i = 0U; i < USB_NUM_BIDIR_ENDPOINTS; i++)
    {
        /* EP0 uses the control SETUP/reset sequence, not the non-control
         * EPDIS/EPDISD handshake. Waiting for EP0 OUT EPDISD can time out
         * on a host reset and permanently soft-disconnect the composite. */
        if (USING_DESC_DMA && i != 0U) {
            if (usbd_ep_close(0x80U | i) != 0 || usbd_ep_close(i) != 0) return -1;
        } else if (i == 0U) {
          USB_OTG_INEP(i)->DIEPCTL = USB_OTG_DIEPCTL_SNAK;
          USB_OTG_OUTEP(i)->DOEPCTL = USB_OTG_DOEPCTL_SNAK;
        }
        else
        {
#if defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1
          if (dc_profile && (dc_profile->flags & USB_DC_DMA_STOP)) {
              /* A host reset can interrupt an armed OUT transfer. Wait for
               * disable completion before the next SET_CONFIGURATION. */
              if (usbd_ep_close(0x80U | i) != 0 || usbd_ep_close(i) != 0) return -1;
          } else
#endif
          {
          if (USB_OTG_INEP(i)->DIEPCTL & USB_OTG_DIEPCTL_EPENA) {
              USB_OTG_INEP(i)->DIEPCTL = (USB_OTG_DIEPCTL_EPDIS | USB_OTG_DIEPCTL_SNAK);
          } else {
              USB_OTG_INEP(i)->DIEPCTL = 0;
          }
          if (USB_OTG_OUTEP(i)->DOEPCTL & USB_OTG_DOEPCTL_EPENA) {
              USB_OTG_OUTEP(i)->DOEPCTL = (USB_OTG_DOEPCTL_EPDIS | USB_OTG_DOEPCTL_SNAK);
          } else {
              USB_OTG_OUTEP(i)->DOEPCTL = 0;
          }
          }
        }
        USB_OTG_INEP(i)->DIEPTSIZ = 0U;
        USB_OTG_INEP(i)->DIEPINT = 0xFBFFU;
        USB_OTG_OUTEP(i)->DOEPTSIZ = 0U;
        USB_OTG_OUTEP(i)->DOEPINT = 0xFBFFU;
#if defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1
        if (dc_profile && (dc_profile->flags & USB_DC_DMA_STOP)) {
            /* An aborted transfer has no completion callback to retire it. */
            g_dwc2_udc.in_ep[i].ep_sg_xfter.num_descs = 0;
            g_dwc2_udc.in_ep[i].ep_sg_xfter.current_desc_idx = 0;
            g_dwc2_udc.out_ep[i].ep_sg_xfter.num_descs = 0;
            g_dwc2_udc.out_ep[i].ep_sg_xfter.current_desc_idx = 0;
        }
#endif
    }

#if defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1
    if (dc_profile && (dc_profile->flags & USB_DC_DMA_STOP)) {
        /* Flush again after DMA endpoints have actually stopped. */
        dwc2_flush_txfifo(0x10U);
        dwc2_flush_rxfifo();
    }
#endif
    if (USING_DESC_DMA) {
        dwc2_flush_txfifo(0x10U);
        dwc2_flush_rxfifo();
    }
    usb_dc_low_level_deinit();

    return 0;
}

int usbd_set_address(const uint8_t addr)
{
	if (addr == 0)
	{
		g_dwc2_udc.SetAddress = USB_SET_ADDRESS_NONE;
	}
	else
	{
		g_dwc2_udc.SetAddress = USB_SET_ADDRESS;
	}
    USB_OTG_DEV->DCFG &= ~(USB_OTG_DCFG_DAD);
    USB_OTG_DEV->DCFG |= ((uint32_t)addr << 4) & USB_OTG_DCFG_DAD;
    return 0;
}

uint8_t usbd_get_port_speed(const uint8_t port)
{
    uint8_t speed;
    uint32_t DevEnumSpeed = USB_OTG_DEV->DSTS & USB_OTG_DSTS_ENUMSPD;

    if (DevEnumSpeed == DSTS_ENUMSPD_HS_PHY_30MHZ_OR_60MHZ) {
        speed = USB_SPEED_HIGH;
    } else if ((DevEnumSpeed == DSTS_ENUMSPD_FS_PHY_30MHZ_OR_60MHZ) ||
               (DevEnumSpeed == DSTS_ENUMSPD_FS_PHY_48MHZ)) {
        speed = USB_SPEED_FULL;
    } else {
        speed = USB_SPEED_FULL;
    }

    return speed;
}

int usbd_ep_open(const struct usbd_endpoint_cfg *ep_cfg)
{
    if (dc_stop_failed) return -1;
    uint8_t ep_idx = USB_EP_GET_IDX(ep_cfg->ep_addr);

    if (ep_idx > (USB_NUM_BIDIR_ENDPOINTS - 1)) {
        USB_LOG_ERR("Ep addr %d overflow\r\n", ep_cfg->ep_addr);
        return -1;
    }

    if (USB_EP_DIR_IS_OUT(ep_cfg->ep_addr)) {
        g_dwc2_udc.out_ep[ep_idx].ep_mps = ep_cfg->ep_mps;
        g_dwc2_udc.out_ep[ep_idx].ep_type = ep_cfg->ep_type;

        USB_OTG_DEV->DAINTMSK |= USB_OTG_DAINTMSK_OEPM & (uint32_t)(1UL << (16 + ep_idx));

        if ((USB_OTG_OUTEP(ep_idx)->DOEPCTL & USB_OTG_DOEPCTL_USBAEP) == 0) {
            USB_OTG_OUTEP(ep_idx)->DOEPCTL |= (ep_cfg->ep_mps & USB_OTG_DOEPCTL_MPSIZ) |
                                              ((uint32_t)ep_cfg->ep_type << 18) |
                                              USB_OTG_DIEPCTL_SD0PID_SEVNFRM |
                                              USB_OTG_DOEPCTL_USBAEP;
        }
    } else {
        g_dwc2_udc.in_ep[ep_idx].ep_mps = ep_cfg->ep_mps;
        g_dwc2_udc.in_ep[ep_idx].ep_type = ep_cfg->ep_type;

        USB_OTG_DEV->DAINTMSK |= USB_OTG_DAINTMSK_IEPM & (uint32_t)(1UL << ep_idx);

        if ((USB_OTG_INEP(ep_idx)->DIEPCTL & USB_OTG_DIEPCTL_USBAEP) == 0) {
            USB_OTG_INEP(ep_idx)->DIEPCTL |= (ep_cfg->ep_mps & USB_OTG_DIEPCTL_MPSIZ) |
                                             ((uint32_t)ep_cfg->ep_type << 18) | (ep_idx << 22) |
                                             USB_OTG_DIEPCTL_SD0PID_SEVNFRM |
                                             USB_OTG_DIEPCTL_USBAEP;
        }
        dwc2_flush_txfifo(ep_idx);
    }
    return 0;
}

int usbd_ep_close(const uint8_t ep)
{
    if (dc_stop_failed) return -1;
    uint8_t ep_idx = USB_EP_GET_IDX(ep);
    volatile uint32_t count = 0U;
    int release_out_nak = 0;

    if (USB_EP_DIR_IS_OUT(ep)) {
        if (USB_OTG_OUTEP(ep_idx)->DOEPCTL & USB_OTG_DOEPCTL_EPENA) {
            if (!(USB_OTG_GLB->GINTSTS & USB_OTG_GINTSTS_BOUTNAKEFF)) {
                /* OUT endpoints share the receive FIFO. Global OUT NAK must
                 * take effect before disabling an active OUT endpoint. */
                USB_OTG_DEV->DCTL |= USB_OTG_DCTL_SGONAK;
                release_out_nak = 1;
                for (count=0; count<50000; ++count) {
                    if (USB_OTG_GLB->GINTSTS & USB_OTG_GINTSTS_BOUTNAKEFF) break;
                }
                if (count==50000) goto stop_timeout;
            }
            USB_OTG_OUTEP(ep_idx)->DOEPCTL |= USB_OTG_DOEPCTL_SNAK;
            USB_OTG_OUTEP(ep_idx)->DOEPCTL |= USB_OTG_DOEPCTL_EPDIS;

            /* Wait for endpoint disabled interrupt */
            count = 0;
            do {
                if (++count > 50000) {
                    goto stop_timeout;
                }
            } while ((USB_OTG_OUTEP(ep_idx)->DOEPINT & USB_OTG_DOEPINT_EPDISD) != USB_OTG_DOEPINT_EPDISD);

            /* Clear and unmask endpoint disabled interrupt */
            USB_OTG_OUTEP(ep_idx)->DOEPINT |= USB_OTG_DOEPINT_EPDISD;
        }

        USB_OTG_DEV->DEACHMSK &= ~(USB_OTG_DAINTMSK_OEPM & ((uint32_t)(1UL << (ep_idx & 0x0f)) << 16));
        USB_OTG_DEV->DAINTMSK &= ~(USB_OTG_DAINTMSK_OEPM & ((uint32_t)(1UL << (ep_idx & 0x0f)) << 16));
        USB_OTG_OUTEP(ep_idx)->DOEPCTL = 0;
        if (release_out_nak) USB_OTG_DEV->DCTL |= USB_OTG_DCTL_CGONAK;
        {
            USB_OTG_OUTEP(ep_idx)->DOEPINT = 0xffffffffU;
            g_dwc2_udc.out_ep[ep_idx].ep_sg_xfter.num_descs = 0;
            g_dwc2_udc.out_ep[ep_idx].ep_sg_xfter.current_desc_idx = 0;
        }
    } else {
        if (USB_OTG_INEP(ep_idx)->DIEPCTL & USB_OTG_DIEPCTL_EPENA) {
            USB_OTG_INEP(ep_idx)->DIEPCTL |= USB_OTG_DIEPCTL_SNAK;
            {
                /* SNAK is a request, not an acknowledgement that DMA has
                 * stopped. Wait for NAK effective before issuing EPDIS. */
                for (count=0; count<50000; ++count) {
                    if (USB_OTG_INEP(ep_idx)->DIEPINT & USB_OTG_DIEPINT_INEPNE) break;
                }
                if (count==50000) goto stop_timeout;
            }
            USB_OTG_INEP(ep_idx)->DIEPCTL |= USB_OTG_DIEPCTL_EPDIS;

            /* Wait for endpoint disabled interrupt */
            count = 0;
            do {
                if (++count > 50000) {
                    goto stop_timeout;
                }
            } while ((USB_OTG_INEP(ep_idx)->DIEPINT & USB_OTG_DIEPINT_EPDISD) != USB_OTG_DIEPINT_EPDISD);

            /* Clear and unmask endpoint disabled interrupt */
            USB_OTG_INEP(ep_idx)->DIEPINT |= USB_OTG_DIEPINT_EPDISD;
        }

        USB_OTG_DEV->DEACHMSK &= ~(USB_OTG_DAINTMSK_IEPM & (uint32_t)(1UL << (ep_idx & 0x0f)));
        USB_OTG_DEV->DAINTMSK &= ~(USB_OTG_DAINTMSK_IEPM & (uint32_t)(1UL << (ep_idx & 0x0f)));
        USB_OTG_INEP(ep_idx)->DIEPCTL = 0;
        {
            USB_OTG_INEP(ep_idx)->DIEPINT = 0xffffffffU;
            g_dwc2_udc.in_ep[ep_idx].sg_request = NULL;
            g_dwc2_udc.in_ep[ep_idx].ep_sg_xfter.num_descs = 0;
            g_dwc2_udc.in_ep[ep_idx].ep_sg_xfter.current_desc_idx = 0;
        }
    }
    return 0;
stop_timeout:
    g_usb_stop_timeout[0] = ep;
    g_usb_stop_timeout[1] = USB_EP_DIR_IS_OUT(ep) ? USB_OTG_OUTEP(ep_idx)->DOEPCTL : USB_OTG_INEP(ep_idx)->DIEPCTL;
    g_usb_stop_timeout[2] = USB_EP_DIR_IS_OUT(ep) ? USB_OTG_OUTEP(ep_idx)->DOEPINT : USB_OTG_INEP(ep_idx)->DIEPINT;
    g_usb_stop_timeout[3] = USB_OTG_GLB->GINTSTS;
    /* Preserve descriptors/buffers: DMA ownership has not been relinquished.
     * No endpoint can be opened/rearmed until a full core reset succeeds. */
    dc_stop_failed=1;
    USB_OTG_DEV->DCTL |= USB_OTG_DCTL_SDIS;
    USB_OTG_GLB->GAHBCFG &= ~USB_OTG_GAHBCFG_GINT;
    if (dc_profile && dc_profile->link_result) dc_profile->link_result(0);
    return -1;
}

int usbd_ep_set_stall(const uint8_t ep)
{
    if (dc_stop_failed) return -1;
    uint8_t ep_idx = USB_EP_GET_IDX(ep);

    if (USB_EP_DIR_IS_OUT(ep)) {
        if (((USB_OTG_OUTEP(ep_idx)->DOEPCTL & USB_OTG_DOEPCTL_EPENA) == 0U) && (ep_idx != 0U)) {
            USB_OTG_OUTEP(ep_idx)->DOEPCTL &= ~(USB_OTG_DOEPCTL_EPDIS);
        }
        USB_OTG_OUTEP(ep_idx)->DOEPCTL |= USB_OTG_DOEPCTL_STALL;
    } else {
        if (((USB_OTG_INEP(ep_idx)->DIEPCTL & USB_OTG_DIEPCTL_EPENA) == 0U) && (ep_idx != 0U)) {
            USB_OTG_INEP(ep_idx)->DIEPCTL &= ~(USB_OTG_DIEPCTL_EPDIS);
        }
        USB_OTG_INEP(ep_idx)->DIEPCTL |= USB_OTG_DIEPCTL_STALL;
    }
#ifdef CONFIG_USB_DWC2_DMA_ENABLE
    if (ep_idx == 0) {
		//g_dwc2_udc.setup = &setupPacket;
        dwc2_ep0_start_read_setup((uint8_t *)g_dwc2_udc.setup);
    }
#endif
    return 0;
}

int usbd_ep_clear_stall(const uint8_t ep)
{
    if (dc_stop_failed) return -1;
    uint8_t ep_idx = USB_EP_GET_IDX(ep);

    if (USB_EP_DIR_IS_OUT(ep)) {
        USB_OTG_OUTEP(ep_idx)->DOEPCTL &= ~USB_OTG_DOEPCTL_STALL;
        if ((g_dwc2_udc.out_ep[ep_idx].ep_type == USB_ENDPOINT_TYPE_INTERRUPT) ||
            (g_dwc2_udc.out_ep[ep_idx].ep_type == USB_ENDPOINT_TYPE_BULK)) {
            USB_OTG_OUTEP(ep_idx)->DOEPCTL |= USB_OTG_DOEPCTL_SD0PID_SEVNFRM; /* DATA0 */
        }
    } else {
        USB_OTG_INEP(ep_idx)->DIEPCTL &= ~USB_OTG_DIEPCTL_STALL;
        if ((g_dwc2_udc.in_ep[ep_idx].ep_type == USB_ENDPOINT_TYPE_INTERRUPT) ||
            (g_dwc2_udc.in_ep[ep_idx].ep_type == USB_ENDPOINT_TYPE_BULK)) {
            USB_OTG_INEP(ep_idx)->DIEPCTL |= USB_OTG_DIEPCTL_SD0PID_SEVNFRM; /* DATA0 */
        }
    }
    return 0;
}

int usbd_ep_is_stalled(struct dwc2_udc *InstancePtr ,const uint8_t ep, uint8_t dir)
{
    uint8_t ep_idx = USB_EP_GET_IDX(ep);
    uint32_t epstate;

    if (USB_EP_DIR_IS_OUT(ep)) {
        epstate = USB_OTG_OUTEP(ep_idx)->DOEPCTL;
        return ((epstate & USB_OTG_DOEPCTL_STALL_Msk) >> USB_OTG_DOEPCTL_STALL_Pos);
    } else {
        epstate = USB_OTG_INEP(ep_idx)->DIEPCTL;
        return ((epstate & USB_OTG_DIEPCTL_STALL_Msk) >> USB_OTG_DIEPCTL_STALL_Pos);
    }

    return 0;
}

#if 0 // cost more time function

int usbd_ep_start_write(const uint8_t ep, const uint8_t *data, uint32_t data_len)
{
    if (dc_stop_failed) return -1;
    uint8_t ep_idx = USB_EP_GET_IDX(ep);
    uint32_t pktcnt = 0;
    uint32_t memaddr = (uint32_t)data;

    if (!data && data_len) {
        return -1;
    }
    if (USB_OTG_INEP(ep_idx)->DIEPCTL & USB_OTG_DIEPCTL_EPENA) {
        return -2;
    }
    if (ep_idx && !(USB_OTG_INEP(ep_idx)->DIEPCTL & USB_OTG_DIEPCTL_MPSIZ)) {
        return -3;
    }
    if ((uint32_t)data & 0x03) {
        return -4;
    }

    g_dwc2_udc.in_ep[ep_idx].xfer_buf = (uint8_t *)data;
    g_dwc2_udc.in_ep[ep_idx].xfer_len = data_len;
    g_dwc2_udc.in_ep[ep_idx].actual_xfer_len = 0;

    USB_OTG_INEP(ep_idx)->DIEPTSIZ &= ~(USB_OTG_DIEPTSIZ_PKTCNT);
    USB_OTG_INEP(ep_idx)->DIEPTSIZ &= ~(USB_OTG_DIEPTSIZ_XFRSIZ);

    if (data_len == 0) {
        USB_OTG_INEP(ep_idx)->DIEPTSIZ |= (USB_OTG_DIEPTSIZ_PKTCNT & (1U << 19));
        USB_OTG_INEP(ep_idx)->DIEPCTL |= (USB_OTG_DIEPCTL_CNAK | USB_OTG_DIEPCTL_EPENA);
        return 0;
    }

    if (ep_idx == 0) {
        if (data_len > g_dwc2_udc.in_ep[ep_idx].ep_mps) {
            data_len = g_dwc2_udc.in_ep[ep_idx].ep_mps;
        }
        g_dwc2_udc.in_ep[ep_idx].xfer_len = data_len;
        USB_OTG_INEP(ep_idx)->DIEPTSIZ |= (USB_OTG_DIEPTSIZ_PKTCNT & (1U << 19));
        USB_OTG_INEP(ep_idx)->DIEPTSIZ |= (USB_OTG_DIEPTSIZ_XFRSIZ & data_len);
    } else {
        pktcnt = (uint16_t)((data_len + g_dwc2_udc.in_ep[ep_idx].ep_mps - 1U) / g_dwc2_udc.in_ep[ep_idx].ep_mps);

        USB_OTG_INEP(ep_idx)->DIEPTSIZ |= (USB_OTG_DIEPTSIZ_PKTCNT & (pktcnt << 19));
        USB_OTG_INEP(ep_idx)->DIEPTSIZ |= (USB_OTG_DIEPTSIZ_XFRSIZ & data_len);
    }

    if (g_dwc2_udc.in_ep[ep_idx].ep_type == USB_ENDPOINT_TYPE_ISOCHRONOUS) {
        if ((USB_OTG_DEV->DSTS & (1U << 8)) == 0U) {
            USB_OTG_INEP(ep_idx)->DIEPCTL &= ~USB_OTG_DIEPCTL_SD0PID_SEVNFRM;
            USB_OTG_INEP(ep_idx)->DIEPCTL |= USB_OTG_DIEPCTL_SODDFRM;
        } else {
            USB_OTG_INEP(ep_idx)->DIEPCTL &= ~USB_OTG_DIEPCTL_SODDFRM;
            USB_OTG_INEP(ep_idx)->DIEPCTL |= USB_OTG_DIEPCTL_SD0PID_SEVNFRM;
        }
        USB_OTG_INEP(ep_idx)->DIEPTSIZ &= ~(USB_OTG_DIEPTSIZ_MULCNT);
        USB_OTG_INEP(ep_idx)->DIEPTSIZ |= (USB_OTG_DIEPTSIZ_MULCNT & (1U << 29));
    }

#ifdef CONFIG_USB_DWC2_DMA_ENABLE
#if  (CONFIG_CPTOP_VERSION==0x1)
    if (((uintptr_t)data & 0xFFF00000U) == DMA_MEM_LLRAM_REMAP_OFFSET) {
        USB_OTG_INEP(ep_idx)->DIEPDMA = (uint32_t)(data - DMA_MEM_LLRAM_REMAP_OFFSET);
    } else {
        USB_OTG_INEP(ep_idx)->DIEPDMA = (uint32_t)(data);
    }
#else
    USB_OTG_INEP(ep_idx)->DIEPDMA = (uint32_t)(data);
#endif
    USB_OTG_INEP(ep_idx)->DIEPCTL |= (USB_OTG_DIEPCTL_CNAK | USB_OTG_DIEPCTL_EPENA);
#else
    USB_OTG_INEP(ep_idx)->DIEPCTL |= (USB_OTG_DIEPCTL_CNAK | USB_OTG_DIEPCTL_EPENA);
    /* Enable the Tx FIFO Empty Interrupt for this EP */
    if (data_len > 0U) {
        USB_OTG_DEV->DIEPEMPMSK |= 1UL << (ep_idx & 0x0f);
    }
#endif
    return 0;
}


int usbd_ep_start_read(const uint8_t ep, uint8_t *data, uint32_t data_len)
{
    if (dc_stop_failed) return -1;
    uint8_t ep_idx = USB_EP_GET_IDX(ep);
    uint32_t pktcnt = 0;
    uint32_t memaddr = (uint32_t)data;

    if (!data && data_len) {
        return -1;
    }
    if (USB_OTG_OUTEP(ep_idx)->DOEPCTL & USB_OTG_DOEPCTL_EPENA) {
        return -2;
    }
    if (ep_idx && !(USB_OTG_OUTEP(ep_idx)->DOEPCTL & USB_OTG_DOEPCTL_MPSIZ)) {
        return -3;
    }
    if (((uint32_t)data) & 0x03) {
        return -4;
    }

    g_dwc2_udc.out_ep[ep_idx].xfer_buf = (uint8_t *)data;
    g_dwc2_udc.out_ep[ep_idx].xfer_len = data_len;
    g_dwc2_udc.out_ep[ep_idx].actual_xfer_len = 0;

    USB_OTG_OUTEP(ep_idx)->DOEPTSIZ &= ~(USB_OTG_DOEPTSIZ_PKTCNT);
    USB_OTG_OUTEP(ep_idx)->DOEPTSIZ &= ~(USB_OTG_DOEPTSIZ_XFRSIZ);
    if (data_len == 0) {
        USB_OTG_OUTEP(ep_idx)->DOEPTSIZ |= (USB_OTG_DOEPTSIZ_PKTCNT & (1 << 19));
        USB_OTG_OUTEP(ep_idx)->DOEPTSIZ |= (USB_OTG_DOEPTSIZ_XFRSIZ & g_dwc2_udc.out_ep[ep_idx].ep_mps);
        USB_OTG_OUTEP(ep_idx)->DOEPCTL |= (USB_OTG_DOEPCTL_CNAK | USB_OTG_DOEPCTL_EPENA);
        return 0;
    }

    if (ep_idx == 0) {
        if (data_len > g_dwc2_udc.out_ep[ep_idx].ep_mps) {
            data_len = g_dwc2_udc.out_ep[ep_idx].ep_mps;
        }
        g_dwc2_udc.out_ep[ep_idx].xfer_len = data_len;
        USB_OTG_OUTEP(ep_idx)->DOEPTSIZ |= (USB_OTG_DOEPTSIZ_PKTCNT & (1U << 19));
        USB_OTG_OUTEP(ep_idx)->DOEPTSIZ |= (USB_OTG_DOEPTSIZ_XFRSIZ & data_len);
    } else {
        pktcnt = (uint16_t)((data_len + g_dwc2_udc.out_ep[ep_idx].ep_mps - 1U) / g_dwc2_udc.out_ep[ep_idx].ep_mps);

        USB_OTG_OUTEP(ep_idx)->DOEPTSIZ |= (USB_OTG_DOEPTSIZ_PKTCNT & (pktcnt << 19));
        USB_OTG_OUTEP(ep_idx)->DOEPTSIZ |= (USB_OTG_DOEPTSIZ_XFRSIZ & data_len);
    }

#ifdef CONFIG_USB_DWC2_DMA_ENABLE
#if  (CONFIG_CPTOP_VERSION==0x1)
    if ((memaddr & 0xFFF00000) == DMA_MEM_LLRAM_REMAP_OFFSET) {
        USB_OTG_OUTEP(ep_idx)->DOEPDMA = (uint32_t)(data - DMA_MEM_LLRAM_REMAP_OFFSET);
    } else {
        USB_OTG_OUTEP(ep_idx)->DOEPDMA = (uint32_t)(data);
    }

#else
    USB_OTG_OUTEP(ep_idx)->DOEPDMA = (uint32_t)(data);
#endif

#endif
    if (g_dwc2_udc.out_ep[ep_idx].ep_type == USB_ENDPOINT_TYPE_ISOCHRONOUS) {
        if ((USB_OTG_DEV->DSTS & (1U << 8)) == 0U) {
            USB_OTG_OUTEP(ep_idx)->DOEPCTL &= ~USB_OTG_DOEPCTL_SD0PID_SEVNFRM;
            USB_OTG_OUTEP(ep_idx)->DOEPCTL |= USB_OTG_DOEPCTL_SODDFRM;
        } else {
            USB_OTG_OUTEP(ep_idx)->DOEPCTL &= ~USB_OTG_DOEPCTL_SODDFRM;
            USB_OTG_OUTEP(ep_idx)->DOEPCTL |= USB_OTG_DOEPCTL_SD0PID_SEVNFRM;
        }
    }
    USB_OTG_OUTEP(ep_idx)->DOEPCTL |= (USB_OTG_DOEPCTL_CNAK | USB_OTG_DOEPCTL_EPENA);
    return 0;
}

#else

int usbd_ep_status(const uint8_t ep)
{
    uint8_t ep_idx = USB_EP_GET_IDX(ep);
    uint32_t DIEPCTL,DIEPTSIZ;
    uint32_t stat=0;

    DIEPCTL = USB_OTG_INEP(ep_idx)->DIEPCTL;
    DIEPTSIZ = USB_OTG_INEP(ep_idx)->DIEPTSIZ;

    stat = (DIEPCTL & USB_OTG_DIEPCTL_EPENA )? 1:0;
    stat |= (DIEPTSIZ & 0xFF) << 16;

    return stat;
}


int usbd_ep_start_write(const uint8_t ep, const uint8_t *data, uint32_t data_len)
{
    if (dc_stop_failed) return -1;
    uint8_t ep_idx = USB_EP_GET_IDX(ep);
    uint32_t pktcnt = 0;

    uint32_t DIEPCTL,DIEPTSIZ;

    DIEPCTL = USB_OTG_INEP(ep_idx)->DIEPCTL;

    if (!data && data_len) {
        return -1;
    }
    if (DIEPCTL & USB_OTG_DIEPCTL_EPENA) {
        return -2;
    }
    if (ep_idx && !(DIEPCTL & USB_OTG_DIEPCTL_MPSIZ)) {
        return -3;
    }
    if ((uint32_t)data & 0x03) {
        return -4;
    }



    g_dwc2_udc.in_ep[ep_idx].xfer_buf = (uint8_t *)data;
    g_dwc2_udc.in_ep[ep_idx].xfer_len = data_len;
    g_dwc2_udc.in_ep[ep_idx].actual_xfer_len = 0;

    DIEPTSIZ = USB_OTG_INEP(ep_idx)->DIEPTSIZ;

    if ((DIEPTSIZ & USB_OTG_DIEPTSIZ_XFRSIZ) != 0U)
    {
        return -5;
    }

    DIEPTSIZ &= ~(USB_OTG_DIEPTSIZ_PKTCNT);
    DIEPTSIZ &= ~(USB_OTG_DIEPTSIZ_XFRSIZ);



    if (data_len == 0) {
        DIEPTSIZ |= (USB_OTG_DIEPTSIZ_PKTCNT & (1U << 19));
        USB_OTG_INEP(ep_idx)->DIEPTSIZ = DIEPTSIZ;
        DIEPCTL |= (USB_OTG_DIEPCTL_CNAK | USB_OTG_DIEPCTL_EPENA);
        USB_OTG_INEP(ep_idx)->DIEPCTL = DIEPCTL;
        return 0;
    }

    if (ep_idx == 0) {
        if (data_len > g_dwc2_udc.in_ep[ep_idx].ep_mps) {
            data_len = g_dwc2_udc.in_ep[ep_idx].ep_mps;
        }
        g_dwc2_udc.in_ep[ep_idx].xfer_len = data_len;
        DIEPTSIZ |= (USB_OTG_DIEPTSIZ_PKTCNT & (1U << 19));
        DIEPTSIZ |= (USB_OTG_DIEPTSIZ_XFRSIZ & data_len);
        USB_OTG_INEP(ep_idx)->DIEPTSIZ = DIEPTSIZ;
    } else {
        pktcnt = (uint16_t)((data_len + g_dwc2_udc.in_ep[ep_idx].ep_mps - 1U) / g_dwc2_udc.in_ep[ep_idx].ep_mps);

        DIEPTSIZ |= (USB_OTG_DIEPTSIZ_PKTCNT & (pktcnt << 19));
        DIEPTSIZ |= (USB_OTG_DIEPTSIZ_XFRSIZ & data_len);
        USB_OTG_INEP(ep_idx)->DIEPTSIZ = DIEPTSIZ;
    }


#ifdef CONFIG_USB_DWC2_DMA_ENABLE
#if  (CONFIG_CPTOP_VERSION==0x1)
    if ((memaddr & 0xFFF00000) == DMA_MEM_LLRAM_REMAP_OFFSET) {
        USB_OTG_INEP(ep_idx)->DIEPDMA = (uint32_t)(data - DMA_MEM_LLRAM_REMAP_OFFSET);
    } else {
        USB_OTG_INEP(ep_idx)->DIEPDMA = (uint32_t)(data);
    }
#else
    USB_OTG_INEP(ep_idx)->DIEPDMA = (uint32_t)(data);
#endif
    DIEPCTL |= (USB_OTG_DIEPCTL_CNAK | USB_OTG_DIEPCTL_EPENA);
    USB_OTG_INEP(ep_idx)->DIEPCTL = DIEPCTL;

#else
    DIEPCTL |= (USB_OTG_DIEPCTL_CNAK | USB_OTG_DIEPCTL_EPENA);
    USB_OTG_INEP(ep_idx)->DIEPCTL = DIEPCTL;

    /* Enable the Tx FIFO Empty Interrupt for this EP */
    if (data_len > 0U) {
        USB_OTG_DEV->DIEPEMPMSK |= 1UL << (ep_idx & 0x0f);
    }
#endif
    return 0;
}

int usbd_ep_start_write_sg(const uint8_t ep, usb_request_cb * urb)
{
    if (dc_stop_failed) return -1;

    uint8_t ep_idx = USB_EP_GET_IDX(ep);
    uint8_t * data = urb->data;
    uint32_t data_len = urb->size;
    uint8_t last_request = urb->last_flag;
    uint32_t DIEPCTL;

    ep_sg_transfer_t * in_ep_ts_ptr = &g_dwc2_udc.in_ep[ep_idx].ep_sg_xfter;
    usb_xfer_desc_t * usb_xfer_desc_ptr;
    usb_xfer_buf_t * usb_xfer_buf_ptr;

    DIEPCTL = USB_OTG_INEP(ep_idx)->DIEPCTL;
    if ((DIEPCTL & USB_OTG_DIEPCTL_EPENA) || g_dwc2_udc.in_ep[ep_idx].sg_request) {
        return -1;
    }

    /* A multi-descriptor transfer (last_flag == 0) is built up call by call;
     * reject the append that would run past the endpoint's descriptor slice. */
    if (in_ep_ts_ptr->num_descs >= in_ep_ts_ptr->cfg_desc_num) {
        return -3;
    }

    usb_xfer_desc_ptr = in_ep_ts_ptr->desc_list + in_ep_ts_ptr->num_descs;
    usb_xfer_buf_ptr = in_ep_ts_ptr->buf_list + in_ep_ts_ptr->num_descs;

    memset(usb_xfer_buf_ptr,0,sizeof(usb_xfer_buf_t));
    usb_xfer_desc_ptr->ctrl.ctrl32 = 0;
    usb_xfer_desc_ptr->ctrl.in.bs = 3;

    if (!data && data_len) {
        COM_ASSERT(0);
    }

    if ((uint32_t)data & 0x03) {
        COM_ASSERT(0);
    }

    in_ep_ts_ptr->current_desc_idx = in_ep_ts_ptr->num_descs;
    in_ep_ts_ptr->num_descs++;
#ifndef WIN32
    COM_ASSERT(in_ep_ts_ptr->num_descs <= in_ep_ts_ptr->cfg_desc_num);
#endif
    usb_xfer_desc_ptr->buf_ptr = (uint32_t)(uintptr_t)data;
    usb_xfer_desc_ptr->ctrl.in.sp = 0;
    usb_xfer_desc_ptr->ctrl.in.xfer_size = data_len;
    usb_xfer_buf_ptr->xfer_buf = data;
    usb_xfer_buf_ptr->xfer_len = data_len;
    usb_xfer_buf_ptr->last_req = last_request;
    usb_xfer_buf_ptr->callback_para = urb->callback_para;

    if (last_request)
    {
        usb_xfer_desc_ptr->ctrl.in.l = 1;
        usb_xfer_desc_ptr->ctrl.in.ioc = 1;
        usb_xfer_desc_ptr->ctrl.in.sp = 1;
    }
    else
    {
        usb_xfer_desc_ptr->ctrl.in.l = 0;
        usb_xfer_desc_ptr->ctrl.in.ioc = 0;
    }

#if defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1
    /* Streaming endpoints suppress automatic ZLP between DMA buffers. */
    if (dc_profile && (dc_profile->no_auto_zlp & (1U << ep_idx))) {
        usb_xfer_desc_ptr->ctrl.in.sp = (data_len == 0U) ||
            ((data_len % g_dwc2_udc.in_ep[ep_idx].ep_mps) != 0U);
    }
#endif

    usb_xfer_desc_ptr->ctrl.in.bs = 0;

    if (!last_request) {
        return 0;
    }

    DIEPCTL = USB_OTG_INEP(ep_idx)->DIEPCTL;
    if (DIEPCTL & USB_OTG_DIEPCTL_EPENA) {
        return -1;
    }
    if (ep_idx && !(DIEPCTL & USB_OTG_DIEPCTL_MPSIZ)) {
        return -2;
    }

    __asm volatile ( "dsb sy" : : : "memory" );

#ifdef CONFIG_USB_DWC2_DMA_ENABLE
#if  (CONFIG_CPTOP_VERSION==0x1)
    if (((uintptr_t)data & 0xFFF00000U) == DMA_MEM_LLRAM_REMAP_OFFSET) {
        USB_OTG_INEP(ep_idx)->DIEPDMA = (uint32_t)(in_ep_ts_ptr->desc_list - DMA_MEM_LLRAM_REMAP_OFFSET);
    } else {
        USB_OTG_INEP(ep_idx)->DIEPDMA = (uint32_t)(in_ep_ts_ptr->desc_list);
    }
#else
    USB_OTG_INEP(ep_idx)->DIEPDMA = (uint32_t)(in_ep_ts_ptr->desc_list);
#endif
    DIEPCTL |= (USB_OTG_DIEPCTL_CNAK | USB_OTG_DIEPCTL_EPENA);
    USB_OTG_INEP(ep_idx)->DIEPCTL = DIEPCTL;

#else
    DIEPCTL |= (USB_OTG_DIEPCTL_CNAK | USB_OTG_DIEPCTL_EPENA);
    USB_OTG_INEP(ep_idx)->DIEPCTL = DIEPCTL;

    /* Enable the Tx FIFO Empty Interrupt for this EP */
    if (data_len > 0U) {
        USB_OTG_DEV->DIEPEMPMSK |= 1UL << (ep_idx & 0x0f);
    }
#endif
    return 0;
}

/* Failure always means the request was not armed. */
int usbd_ep_submit_sg(uint8_t ep, const usbd_sg_request *request)
{
    unsigned index = USB_EP_GET_IDX(ep);
    struct dwc2_ep_state *state;
    uint32_t ctl;
    if (!USING_DESC_DMA || dc_stop_failed || index == 0U ||
        index >= USB_NUM_BIDIR_ENDPOINTS || !request || !request->descs ||
        !request->count || !request->length || ((uintptr_t)request->descs & 7U)) return -1;
    state = &g_dwc2_udc.in_ep[index];
    ctl = USB_OTG_INEP(index)->DIEPCTL;
    if (state->sg_request || state->ep_sg_xfter.num_descs ||
        (ctl & USB_OTG_DIEPCTL_EPENA) || !(ctl & USB_OTG_DIEPCTL_USBAEP) ||
        !(ctl & USB_OTG_DIEPCTL_MPSIZ)) return -1;
    /* Retire the stale transfer-complete/disabled/NakEffective flags before
     * publishing the new active cookie. Do not wipe the whole register: the
     * FIFO-empty and other shared bits belong to the endpoint's normal state. */
    USB_OTG_INEP(index)->DIEPINT = (USB_OTG_DIEPINT_XFRC | USB_OTG_DIEPINT_EPDISD |
                                   USB_OTG_DIEPINT_INEPNE | USB_OTG_DIEPINT_TXFE);
    state->sg_request = request;
    state->xfer_len = request->length;
    state->actual_xfer_len = 0U;
    __asm volatile("dsb sy" : : : "memory");
    USB_OTG_INEP(index)->DIEPDMA = (uintptr_t)request->descs;
    USB_OTG_INEP(index)->DIEPCTL = ctl | USB_OTG_DIEPCTL_CNAK | USB_OTG_DIEPCTL_EPENA;
    return 0;
}

/*
 * Discard a descriptor list that was built but never armed.  Only call this
 * while the endpoint is disabled: once the last_flag == 1 append enabled the
 * endpoint, the hardware owns the list until its completion interrupt.
 *
 * The RNDIS four-slot pipeline does not need this: it builds each request in
 * its own slab and never calls usbd_ep_start_write_sg(). The helper stays for
 * the legacy incremental append path (EpBufferSend_Queue), which has no
 * in-tree caller today.
 */
void usbd_ep_abort_write_sg(const uint8_t ep)
{
    uint8_t ep_idx = USB_EP_GET_IDX(ep);
    ep_sg_transfer_t *in_ep_ts_ptr = &g_dwc2_udc.in_ep[ep_idx].ep_sg_xfter;

    if (USB_OTG_INEP(ep_idx)->DIEPCTL & USB_OTG_DIEPCTL_EPENA) {
        return;
    }
    in_ep_ts_ptr->num_descs = 0U;
    in_ep_ts_ptr->current_desc_idx = 0U;
}

/*
 * Print the SG state of one endpoint: control/DMA/transfer-size registers plus
 * every descriptor still tracked by the transfer context.  Call from task
 * context only (io_printf is not ISR-safe here).
 */
void usbd_ep_sg_dump(const char *tag, const uint8_t ep, const uint8_t dir)
{
#if (USING_DESC_DMA == 1)
    uint8_t ep_idx = USB_EP_GET_IDX(ep);
    ep_sg_transfer_t *ts = dir ? &g_dwc2_udc.in_ep[ep_idx].ep_sg_xfter
                               : &g_dwc2_udc.out_ep[ep_idx].ep_sg_xfter;
    uint32_t ctl  = dir ? USB_OTG_INEP(ep_idx)->DIEPCTL  : USB_OTG_OUTEP(ep_idx)->DOEPCTL;
    uint32_t dma  = dir ? USB_OTG_INEP(ep_idx)->DIEPDMA  : USB_OTG_OUTEP(ep_idx)->DOEPDMA;
    uint32_t tsiz = dir ? USB_OTG_INEP(ep_idx)->DIEPTSIZ : USB_OTG_OUTEP(ep_idx)->DOEPTSIZ;
    uint32_t ena  = ctl & (dir ? USB_OTG_DIEPCTL_EPENA : USB_OTG_DOEPCTL_EPENA);
    uint8_t i;

    io_printf("usb sg[%s] ep%u %s ctl=%08lx ena=%lu dma=%08lx tsiz=%08lx nd=%u/%u cur=%u\r\n",
              tag, (unsigned)ep_idx, dir ? "IN" : "OUT",
              (unsigned long)ctl, (unsigned long)(ena ? 1U : 0U),
              (unsigned long)dma, (unsigned long)tsiz,
              (unsigned)ts->num_descs, (unsigned)ts->cfg_desc_num,
              (unsigned)ts->current_desc_idx);
    for (i = 0U; (i < ts->num_descs) && (i < 24U); i++) {
        io_printf("  d%u ctrl=%08lx buf=%08lx len=%u last=%u done=%u xfersz=%u\r\n",
                  (unsigned)i,
                  (unsigned long)ts->desc_list[i].ctrl.ctrl32,
                  (unsigned long)ts->desc_list[i].buf_ptr,
                  (unsigned)ts->buf_list[i].xfer_len,
                  (unsigned)ts->buf_list[i].last_req,
                  (unsigned)ts->buf_list[i].done,
                  (unsigned)ts->desc_list[i].ctrl.in.xfer_size);
    }

#ifdef USBD_SG_COMPLETION_DEBUG
    /* Residual of the last chained IN completion.  Only the descriptor that
     * ends the chain reports a real residual; a descriptor that ends in the
     * middle of a word is written back as (end offset & 3) because the FIFO
     * finishes that word with the next descriptor's data.  "lastrem" is the
     * value the completion handler uses, the per-descriptor "rem" is shown
     * next to the running stream offset "e" so the two can be told apart. */
    if (dir && (g_usb_sg_snap_in.valid != 0U)) {
        usb_sg_snap_t *snap = &g_usb_sg_snap_in;
        uint8_t n = (snap->num_descs > USB_SG_SNAP_DESC_MAX) ?
                    USB_SG_SNAP_DESC_MAX : snap->num_descs;
        uint32_t off = 0U;

        io_printf("usb sg[%s] last-in seq=%lu ep%u total=%lu lastrem=%lu nd=%u cur=%u\r\n",
                  tag, (unsigned long)snap->seq, (unsigned)snap->ep_idx,
                  (unsigned long)snap->total_len, (unsigned long)snap->remain_len,
                  (unsigned)snap->num_descs, (unsigned)snap->cur);
        for (i = 0U; i < n; i++) {
            if (snap->lens_valid != 0U) {
                /* Legacy path: len[] is the requested buffer length. */
                off += snap->len[i];
                io_printf("  c%u ctrl=%08lx buf=%08lx a=%lu len=%lu e=%lu rem=%lu\r\n",
                          (unsigned)i,
                          (unsigned long)snap->ctrl[i],
                          (unsigned long)snap->buf[i],
                          (unsigned long)(snap->buf[i] & 3U),
                          (unsigned long)snap->len[i],
                          (unsigned long)(off & 3U),
                          (unsigned long)snap->rem[i]);
            } else {
                /* Pipeline path: no requested-length store survives. */
                io_printf("  c%u ctrl=%08lx buf=%08lx a=%lu rem=%lu\r\n",
                          (unsigned)i,
                          (unsigned long)snap->ctrl[i],
                          (unsigned long)snap->buf[i],
                          (unsigned long)(snap->buf[i] & 3U),
                          (unsigned long)snap->rem[i]);
            }
        }
    }
#endif
#else
    (void)tag; (void)ep; (void)dir;
#endif
}

int usbd_ep_start_read_sg(const uint8_t ep, usb_request_cb * urb)
{
    if (dc_stop_failed) return -1;
    uint8_t ep_idx = USB_EP_GET_IDX(ep);
    uint8_t * data = urb->data;
    uint32_t data_len = urb->size;
    uint8_t last_request = urb->last_flag;
    uint32_t DOEPCTL;
    ep_sg_transfer_t * out_ep_ts_ptr = &g_dwc2_udc.out_ep[ep_idx].ep_sg_xfter;
    usb_xfer_desc_t *usb_xfer_desc_ptr;
    usb_xfer_buf_t *usb_xfer_buf_ptr;
    if (out_ep_ts_ptr->num_descs >= out_ep_ts_ptr->cfg_desc_num) return -3;
    usb_xfer_desc_ptr = out_ep_ts_ptr->desc_list + out_ep_ts_ptr->num_descs;
    usb_xfer_buf_ptr = out_ep_ts_ptr->buf_list + out_ep_ts_ptr->num_descs;

    DOEPCTL = USB_OTG_OUTEP(ep_idx)->DOEPCTL;
    if (DOEPCTL & USB_OTG_DOEPCTL_EPENA) {
        return -1;
    }

    memset(usb_xfer_buf_ptr,0,sizeof(usb_xfer_buf_t));
    usb_xfer_desc_ptr->ctrl.ctrl32 = 0;
    usb_xfer_desc_ptr->ctrl.out.bs = 3;

    if (!data && data_len) {
        COM_ASSERT(0);
    }

    if (((uint32_t)data) & 0x03) {
        COM_ASSERT(0);
    }

    out_ep_ts_ptr->current_desc_idx = 0;
    out_ep_ts_ptr->num_descs++;
#ifndef WIN32
    COM_ASSERT(out_ep_ts_ptr->num_descs <= out_ep_ts_ptr->cfg_desc_num);
#endif
    usb_xfer_desc_ptr->buf_ptr = (uint32_t)(uintptr_t)data;
    usb_xfer_desc_ptr->ctrl.out.mtrf = 0;
    usb_xfer_desc_ptr->ctrl.out.xfer_size = data_len;
    usb_xfer_buf_ptr->xfer_buf = (uint8_t *)data;
    usb_xfer_buf_ptr->xfer_len = data_len;
    usb_xfer_buf_ptr->callback_para = urb->callback_para;
    usb_xfer_buf_ptr->last_req = last_request;

    if (last_request)
    {
        usb_xfer_desc_ptr->ctrl.out.l = 1;
        usb_xfer_desc_ptr->ctrl.out.ioc = 1;
    }
    else
    {
        usb_xfer_desc_ptr->ctrl.out.l = 0;
        usb_xfer_desc_ptr->ctrl.out.ioc = 0;
    }

    usb_xfer_desc_ptr->ctrl.out.bs = 0;

    if (!last_request) return 0;

    DOEPCTL = USB_OTG_OUTEP(ep_idx)->DOEPCTL;
    if (DOEPCTL & USB_OTG_DOEPCTL_EPENA) {
        return -1;
    }
    if (ep_idx && !(DOEPCTL & USB_OTG_DOEPCTL_MPSIZ)) {
        return -2;
    }

    __asm volatile ( "dsb sy" : : : "memory" );

#ifdef CONFIG_USB_DWC2_DMA_ENABLE
#if  (CONFIG_CPTOP_VERSION==0x1)
    if (((uintptr_t)data & 0xFFF00000U) == DMA_MEM_LLRAM_REMAP_OFFSET) {
        USB_OTG_OUTEP(ep_idx)->DOEPDMA = (uint32_t)(out_ep_ts_ptr->desc_list - DMA_MEM_LLRAM_REMAP_OFFSET);
    } else {
        USB_OTG_OUTEP(ep_idx)->DOEPDMA = (uint32_t)(out_ep_ts_ptr->desc_list);
    }

#else
    USB_OTG_OUTEP(ep_idx)->DOEPDMA = (uint32_t)(out_ep_ts_ptr->desc_list);
#endif

#endif

    DOEPCTL |= (USB_OTG_DOEPCTL_CNAK | USB_OTG_DOEPCTL_EPENA);
    USB_OTG_OUTEP(ep_idx)->DOEPCTL = DOEPCTL;
    return 0;
}


int usbd_ep_start_read(const uint8_t ep, uint8_t *data, uint32_t data_len)
{
    if (dc_stop_failed) return -1;
    uint8_t ep_idx = USB_EP_GET_IDX(ep);
    uint32_t pktcnt = 0;

    uint32_t DOEPCTL,DOEPTSIZ;


    if (!data && data_len) {
        return -1;
    }

    DOEPCTL = USB_OTG_OUTEP(ep_idx)->DOEPCTL;

    if (DOEPCTL & USB_OTG_DOEPCTL_EPENA) {
        return -2;
    }
    if (ep_idx && !(DOEPCTL & USB_OTG_DOEPCTL_MPSIZ)) {
        return -3;
    }
    if (((uint32_t)data) & 0x03) {
        return -4;
    }

    g_dwc2_udc.out_ep[ep_idx].xfer_buf = (uint8_t *)data;
    g_dwc2_udc.out_ep[ep_idx].xfer_len = data_len;
    g_dwc2_udc.out_ep[ep_idx].actual_xfer_len = 0;

    DOEPTSIZ = USB_OTG_OUTEP(ep_idx)->DOEPTSIZ;
    DOEPTSIZ &= ~(USB_OTG_DOEPTSIZ_PKTCNT);
    DOEPTSIZ &= ~(USB_OTG_DOEPTSIZ_XFRSIZ);

    if (data_len == 0) {
        DOEPTSIZ |= (USB_OTG_DOEPTSIZ_PKTCNT & (1 << 19));
        DOEPTSIZ |= (USB_OTG_DOEPTSIZ_XFRSIZ & g_dwc2_udc.out_ep[ep_idx].ep_mps);
        USB_OTG_OUTEP(ep_idx)->DOEPTSIZ = DOEPTSIZ;
        DOEPCTL |= (USB_OTG_DOEPCTL_CNAK | USB_OTG_DOEPCTL_EPENA);
        USB_OTG_OUTEP(ep_idx)->DOEPCTL = DOEPCTL;
        return 0;
    }

    if (ep_idx == 0) {
        if (data_len > g_dwc2_udc.out_ep[ep_idx].ep_mps) {
            data_len = g_dwc2_udc.out_ep[ep_idx].ep_mps;
        }
        g_dwc2_udc.out_ep[ep_idx].xfer_len = data_len;
        DOEPTSIZ |= (USB_OTG_DOEPTSIZ_PKTCNT & (1U << 19));
        DOEPTSIZ |= (USB_OTG_DOEPTSIZ_XFRSIZ & data_len);
        USB_OTG_OUTEP(ep_idx)->DOEPTSIZ = DOEPTSIZ;
    } else {
        pktcnt = (uint16_t)((data_len + g_dwc2_udc.out_ep[ep_idx].ep_mps - 1U) / g_dwc2_udc.out_ep[ep_idx].ep_mps);

        DOEPTSIZ |= (USB_OTG_DOEPTSIZ_PKTCNT & (pktcnt << 19));
        DOEPTSIZ |= (USB_OTG_DOEPTSIZ_XFRSIZ & data_len);
        USB_OTG_OUTEP(ep_idx)->DOEPTSIZ = DOEPTSIZ;
    }

#ifdef CONFIG_USB_DWC2_DMA_ENABLE
#if  (CONFIG_CPTOP_VERSION==0x1)
    if (((uintptr_t)data & 0xFFF00000U) == DMA_MEM_LLRAM_REMAP_OFFSET) {
        USB_OTG_OUTEP(ep_idx)->DOEPDMA = (uint32_t)(data - DMA_MEM_LLRAM_REMAP_OFFSET);
    } else {
        USB_OTG_OUTEP(ep_idx)->DOEPDMA = (uint32_t)(data);
    }

#else
    USB_OTG_OUTEP(ep_idx)->DOEPDMA = (uint32_t)(data);
#endif

#endif

    DOEPCTL |= (USB_OTG_DOEPCTL_CNAK | USB_OTG_DOEPCTL_EPENA);
    USB_OTG_OUTEP(ep_idx)->DOEPCTL = DOEPCTL;
    return 0;
}


#endif

void usbd_setup_sg_desc_handle()
{
    ep_sg_transfer_t *trans = &g_dwc2_udc.setup_sg_xfter;
    usb_xfer_desc_t *curr_desc = &trans->desc_list[0];
	usb_xfer_buf_t *curr_buffer = &trans->buf_list[0];

	trans->current_desc_idx=0;
	trans->num_descs=0;

	//io_printf("<SETUP> : recv size =%d ,rxstate,bs = %d,%d , ep0state = %d\n",curr_buffer->xfer_len,curr_desc->ctrl.out.rx_sts,curr_desc->ctrl.out.bs,g_dwc2_udc.Ep0State);

	g_dwc2_udc.out_ep[0].xfer_len = curr_buffer->xfer_len;
    g_dwc2_udc.out_ep[0].actual_xfer_len = curr_buffer->xfer_len - curr_desc->ctrl.out.xfer_size;

}


static int usbd_sg_completion_fault(void)
{
    dc_stop_failed = 1;
    USB_OTG_DEV->DCTL |= USB_OTG_DCTL_SDIS;
    USB_OTG_GLB->GAHBCFG &= ~USB_OTG_GAHBCFG_GINT;
    if (dc_profile && dc_profile->link_result) dc_profile->link_result(0);
    return 0; /* No upper completion: ownership has not been returned. */
}

static int usbd_sg_read_done(const usb_xfer_desc_t *desc, hw_desc_ctrl_t *ctrl)
{
    ctrl->ctrl32 = *(volatile const uint32_t *)&desc->ctrl.ctrl32;
    if (ctrl->in.bs != USB_DMA_DONE) return 0;
    __asm volatile("dmb sy" : : : "memory");
    return 1;
}

static int usbd_out_ep_sg_desc_handle(uint8_t ep_idx)
{
    ep_sg_transfer_t *trans = &g_dwc2_udc.out_ep[ep_idx].ep_sg_xfter;
    usb_xfer_buf_t *buffer;
    hw_desc_ctrl_t ctrl;
    if (!trans->num_descs) return 0; /* stale XFRC */
    if (!usbd_sg_read_done(&trans->desc_list[trans->num_descs - 1U], &ctrl) ||
        !ctrl.out.l) return usbd_sg_completion_fault();
    buffer = &trans->buf_list[trans->num_descs - 1U];
    if (ctrl.out.xfer_size > buffer->xfer_len) return usbd_sg_completion_fault();
    buffer->done = 1U;
    g_dwc2_udc.out_ep[ep_idx].xfer_len = buffer->xfer_len;
    g_dwc2_udc.out_ep[ep_idx].actual_xfer_len =
        ctrl.out.rx_sts ? 0U : buffer->xfer_len - ctrl.out.xfer_size;
    trans->num_descs = 0U;
    trans->current_desc_idx = 0U;
    return 1;
}

static int usbd_in_ep_sg_desc_handle(uint8_t ep_idx)
{
    struct dwc2_ep_state *state = &g_dwc2_udc.in_ep[ep_idx];
    const usbd_sg_request *request = state->sg_request;
    ep_sg_transfer_t *trans = &state->ep_sg_xfter;
    hw_desc_ctrl_t ctrl;
    uint32_t total = 0U;
    unsigned count;
    unsigned i;
    if (request) {
        count = request->count;
        if (!usbd_sg_read_done(&request->descs[count - 1U], &ctrl) ||
            !ctrl.in.l || ctrl.in.xfer_size > request->length)
            return usbd_sg_completion_fault();
        total = request->length;
        /* Detach BEFORE callback; ISR may submit another READY immediately. */
        state->sg_request = NULL;
    } else {
        count = trans->num_descs;
        if (!count) return 0;
        if (!usbd_sg_read_done(&trans->desc_list[count - 1U], &ctrl) ||
            !ctrl.in.l) return usbd_sg_completion_fault();
        for (i = 0U; i < count; ++i) {
            total += trans->buf_list[i].xfer_len;
            trans->buf_list[i].done = 1U;
        }
        if (ctrl.in.xfer_size > total) return usbd_sg_completion_fault();
    }
#ifdef USBD_SG_COMPLETION_DEBUG
    /* Record the last chained completion while the descriptors are still
     * reachable; usbd_ep_sg_dump() prints it from task context. A descriptor
     * in the middle of the chain reports (stream offset & 3) in xfer_size,
     * so only the tail value means "bytes the host did not take". */
    if (count > 1U) {
        const usb_xfer_desc_t *list = request ? request->descs : trans->desc_list;
        usb_sg_snap_t *snap = &g_usb_sg_snap_in;
        uint8_t n = (count > USB_SG_SNAP_DESC_MAX) ? USB_SG_SNAP_DESC_MAX : (uint8_t)count;
        snap->seq++;
        snap->total_len = total;
        snap->remain_len = ctrl.in.xfer_size;
        snap->lens_valid = request ? 0U : 1U;
        snap->ep_idx = ep_idx;
        snap->num_descs = (uint8_t)(count > 255U ? 255U : count);
        snap->cur = (uint8_t)trans->current_desc_idx;
        for (i = 0U; i < n; ++i) {
            snap->ctrl[i] = list[i].ctrl.ctrl32;
            /* xfer_size is the residual the engine wrote back, not the
             * requested length; keep both meanings visible to the reader. */
            snap->rem[i] = list[i].ctrl.in.xfer_size;
            snap->len[i] = request ? 0U : trans->buf_list[i].xfer_len;
            snap->buf[i] = list[i].buf_ptr;
        }
        snap->valid = 1U;
    }
#endif
    if (!request) {
        /* Retire the legacy list only after the debug snapshot read it. */
        trans->num_descs = 0U;
        trans->current_desc_idx = 0U;
    }
    state->xfer_len = total;
    /* Only the tail residual represents unsent stream bytes (SG branch).
     * Descriptor errors must never be reported as full successful transfers. */
    state->actual_xfer_len = ctrl.in.tx_sts ? 0U : total - ctrl.in.xfer_size;
    return 1;
}

static INLINE void usbd_out_ep_transc(uint8_t ep_idx)
{
#ifdef USBD_DRIVER_DEBUG
	/* Snapshot before the SG handler zeroes num_descs, so the active descriptor
	 * is still reachable via desc_list[num_descs-1]. */
	usbd_debug_ep_desc_record(ep_idx, 0);
#endif

	if (USING_DESC_DMA)
	{
		if (!usbd_out_ep_sg_desc_handle(ep_idx)) return;
	}
	else
	{
		g_dwc2_udc.out_ep[ep_idx].actual_xfer_len = g_dwc2_udc.out_ep[ep_idx].xfer_len - ((USB_OTG_OUTEP(ep_idx)->DOEPTSIZ) & USB_OTG_DOEPTSIZ_XFRSIZ);
	}

#ifdef  USBD_DRIVER_DEBUG
	usbd_debug_ep_handle_record(ep_idx,0);
#endif

	g_dwc2_udc.out_ep[ep_idx].Handler(g_dwc2_udc.AppData , g_dwc2_udc.out_ep[ep_idx].xfer_len ,g_dwc2_udc.out_ep[ep_idx].actual_xfer_len);

}

static INLINE void usbd_in_ep_transc(uint8_t ep_idx)
{
#ifdef USBD_DRIVER_DEBUG
	usbd_debug_ep_desc_record(ep_idx, 1);
#endif

	if (USING_DESC_DMA)
	{
		if (!usbd_in_ep_sg_desc_handle(ep_idx)) return;
	}
	else
	{
		g_dwc2_udc.in_ep[ep_idx].actual_xfer_len = g_dwc2_udc.in_ep[ep_idx].xfer_len - ((USB_OTG_INEP(ep_idx)->DIEPTSIZ) & USB_OTG_DIEPTSIZ_XFRSIZ);
	}

#ifdef  USBD_DRIVER_DEBUG
	usbd_debug_ep_handle_record(ep_idx,1);
#endif

	g_dwc2_udc.in_ep[ep_idx].Handler(g_dwc2_udc.AppData , g_dwc2_udc.in_ep[ep_idx].xfer_len ,g_dwc2_udc.in_ep[ep_idx].actual_xfer_len);

}

void usbd_send_msg_to_admin(uint32_t ulEvent)
{
#ifndef U560_CM3
#ifndef CR8_NOOS_PROJECT
#ifndef U560_CA7
    ULONGPTR aulSndMsg[4];

    aulSndMsg[0] = (ULONGPTR)PS_MSG_TYPE_USBD_EVENT;
    aulSndMsg[1] = ulEvent;
    aulSndMsg[2] = 0;
    aulSndMsg[3] = 0;

    OmVosSendMsgFromIsr(VOS_MSG_QUEUE_HANDLER_ADMIN, (CHAR *)aulSndMsg, VOS_MSG_QUEUE_LENGTH, VOS_MSG_QUEUE_PRIORITY);
#endif
#endif
#endif
    (void)ulEvent;
}

void usbd_rst_connect(){}
void usbd_rst_disconnect(){}
void usbd_reconnect(void)
{
    /*1. disconnect with host*/
    USB_OTG_DEV->DCTL |= USB_OTG_DCTL_SDIS;

    /*2.clean interrupt*/
    {
        /* Clear all pending Device Interrupts */
        USB_OTG_DEV->DIEPMSK = 0U;
        USB_OTG_DEV->DOEPMSK = 0U;
        USB_OTG_DEV->DAINTMSK = 0U;
        /* Disable all interrupts. */
        USB_OTG_GLB->GINTMSK = 0U;
        /* Clear any pending interrupts */
        USB_OTG_GLB->GINTSTS = 0xBFFFFFFFU;
     }

    /*3. reconnect */
    g_dwc2_udc.ResetUpperCallBack(NULL);
    g_dwc2_udc.ResetDummyTst=0;
    g_dwc2_udc.ResetState = RST_RECONNET;
    if (usb_dc_deinit() != 0) return;
    vTaskDelay(1000);

#ifdef USBD_DRIVER_DEBUG
    /* reset debug counter */
    {
        UsbDDebugDrvCtrl_t *usbDDebugDrvCtrlPtr = usbd_debug_get_ctrl();
        if (usbDDebugDrvCtrlPtr != NULL) {
            memset(usbDDebugDrvCtrlPtr, 0, sizeof(UsbDDebugDrvCtrl_t));
        }
    }
#endif

    if (usb_dc_init(1) != 0) return;
    USB_OTG_DEV->DCTL &= ~USB_OTG_DCTL_SDIS;
}


#if (CONFIG_CPTOP_VERSION==0x1)
void usbd_unplug_reconnect(void)
{
    /*1. disconnect with host*/
    USB_OTG_DEV->DCTL |= USB_OTG_DCTL_SDIS;

    /*2.clean interrupt*/
    {
        /* Clear all pending Device Interrupts */
        USB_OTG_DEV->DIEPMSK = 0U;
        USB_OTG_DEV->DOEPMSK = 0U;
        USB_OTG_DEV->DAINTMSK = 0U;
        /* Disable all interrupts. */
        USB_OTG_GLB->GINTMSK = 0U;
        /* Clear any pending interrupts */
        USB_OTG_GLB->GINTSTS = 0xBFFFFFFFU;
     }

    /*3. reconnect */
    g_dwc2_udc.ResetUpperCallBack(NULL);
    g_dwc2_udc.ResetDummyTst=0;
    g_dwc2_udc.ResetState = RST_USB_RECONNECT;

    if (usb_dc_deinit() != 0) return;
    vTaskDelay(1000);
    if (usb_dc_init(1) != 0) return;
    USB_OTG_DEV->DCTL &= ~USB_OTG_DCTL_SDIS;
}
#endif


#if (CONFIG_CPTOP_VERSION==0x2)
#ifndef U560_CM3
//extern void flush_rndis_tx_queue();
void usbd_unplug_reconnect(void)
{

	/*1.clean interrupt*/
	{
		/* Clear all pending Device Interrupts */
		USB_OTG_DEV->DIEPMSK = 0U;
		USB_OTG_DEV->DOEPMSK = 0U;
		USB_OTG_DEV->DAINTMSK = 0U;
		/* Disable all interrupts. */
		USB_OTG_GLB->GINTMSK = 0U;
		/* Clear any pending interrupts */
		USB_OTG_GLB->GINTSTS = 0xBFFFFFFFU;
	 }

	/*2. close rndis state and close keepalive timer*/
	g_dwc2_udc.ResetUpperCallBack(NULL);
	g_dwc2_udc.ResetDummyTst=0;
	//g_dwc2_udc.ResetState = RST_USB_UNPLUG;
	usbd_send_msg_to_admin(USBD_EVENT_TYPE_RESET_STOP_TIMER);

	/*3.reset all eps*/
	if (usb_dc_deinit() != 0) return;

	vTaskDelay(500);

	/*4.usbd stack init*/
#ifdef  USBD_DRIVER_DEBUG
    {
        UsbDDebugDrvCtrl_t *usbDDebugDrvCtrlPtr = usbd_debug_get_ctrl();
        if (usbDDebugDrvCtrlPtr != NULL) {
            memset(usbDDebugDrvCtrlPtr, 0, sizeof(UsbDDebugDrvCtrl_t));
        }
    }
#endif
	if (usb_dc_init(1) != 0) return;
	//flush_rndis_tx_queue();
	g_dwc2_udc.ResetState = RST_USB_UNPLUG;
}

void usbd_link_isr_handle(void)
{
	if (USB_SET_ADDRESS_NONE == g_dwc2_udc.SetAddress)
	{
		usbd_unplug_reconnect();
		io_printf("usb plug out\n");
	}
	else
	{
		//do nothing
		io_printf("usb plug in <0x%x>\n",g_dwc2_udc.SetAddress);
	}
}

void usbd_link_disconnect(uint8_t ucIsFromTask) 
{
    USB_OTG_DEV->DCTL |= USB_OTG_DCTL_SDIS;
    if (ucIsFromTask)
    {
        vTaskDelay(5);
    }
    else
    {
        usleep(1000*5);
    }

	IRQ_Disable(USB_DEV_INT_ID);
	
	/*2.reset all eps*/
	if (usb_dc_deinit() != 0) return;

}
void usbd_link_connect(uint8_t ucIsFromTask)
{
    int ret;
    IRQ_Disable(USB_DEV_INT_ID);
    ret=usb_dc_init(ucIsFromTask);
    if (dc_profile && dc_profile->link_result) dc_profile->link_result(ret==0);
    if (ret) {
        USB_OTG_DEV->DCTL |= USB_OTG_DCTL_SDIS;
        return;
    }
    IRQ_Enable(USB_DEV_INT_ID);
    USB_OTG_DEV->DCTL &= ~USB_OTG_DCTL_SDIS;
}

#else
void usbd_unplug_reconnect(void) {}
void usbd_link_disconnect(uint8_t ucIsFromTask) {}
void usbd_link_connect(uint8_t ucIsFromTask) {}
#endif
#endif



#if (CONFIG_CPTOP_VERSION==0x1)
static inline void usbdEp0_RecvDelay(uint8_t usdelay)
{
    if (PLAT_getChipVersion() == CHIP_ASIC_VERSION)
    {
        usleep(usdelay);
    }
    else
    {
        //undo
    }
}
#else
static inline  void usbdEp0_RecvDelay(uint8_t usdelay){}
#endif


/*****************************************************************************/
/**
* usbdResetIntrHandler()
*     service for CR8 NO OS PROJECT When USB performance test
*
*
* @param    usbdInstance
*
* @return   None
*
* @note
*
******************************************************************************/

#if (defined(TEST_USB) && defined(CR8_NOOS_PROJECT))
void  usbdResetIntrHandler(struct Usb_DevData * usbdInstance)
{
    io_printf("usbd: reset %d\n",g_dwc2_udc.ResetState);

    /*init all-eps feature*/
    if (usb_dc_deinit() != 0) return;

    USB_OTG_DEV->DAINTMSK |= 0x10001U;

    USB_OTG_DEV->DOEPMSK = USB_OTG_DOEPMSK_STUPM |
                          USB_OTG_DOEPMSK_XFRCM;

    USB_OTG_DEV->DIEPMSK = USB_OTG_DIEPMSK_XFRCM;

    usbd_event_reset_handler();

    /* Start reading setup */
    g_dwc2_udc.Ep0State = USB_CTL_IDLE;
    g_dwc2_udc.pp_setup_sel = 0;
    g_dwc2_udc.pp_setup[0] = &setupPacket;
    g_dwc2_udc.pp_setup[1] = &setupPacket0;
    memset(&setupPacket,0,8);
    memset(&setupPacket0,0,8);
    g_dwc2_udc.setup = g_dwc2_udc.pp_setup[0];
    dwc2_ep0_start_read_setup((uint8_t *)g_dwc2_udc.setup);
}



#else

/*****************************************************************************/
/**
* usbdResetIntrHandler()
*     service for usb reset event by Host
*
*
* @param    usbdInstance
*
* @return   None
*
* @note    NTO - Drop KeepAlive Timer, used to Link State Monitor Timer ， advised by UG
*          MPW - Used KeepAlive Timer monitor usb, Link State monitor by phy register
*
******************************************************************************/
#if (CONFIG_CPTOP_VERSION==0x1) /*MPW*/

void  usbdResetIntrHandler(struct Usb_DevData * usbdInstance)
{
	uint32_t  phyTxStat0 = 0;
	uint32_t  phyTxStat1 = 0;
	uint32_t  end_usbticks = 0;

	io_printf("usbd: reset %d\n",g_dwc2_udc.ResetState);

	if (PLAT_getChipVersion() == CHIP_ASIC_VERSION)
	{
		/*1.set running platform*/
		if (g_usb_plat_flag == 1)
		{
			end_usbticks = usbd_os_detect_timer_elapsed();
			if (end_usbticks <= (USB_OS_PLAT_MONITOR_DELY * 2000U))
			{
				if (g_dwc2_udc.EnumStag == 0xABCD && g_dwc2_udc.ResetState == RST_START_DONE)
				{
					g_dwc2_udc.EnumStag = 0;
					g_dwc2_udc.Os = USBD_OS_LINUX;
					g_dwc2_udc.ResetState = RST_USB_SET_PWRDNE;
					g_usb_plat_flag = 2;
					return;
				}
			}
			else
			{
				g_dwc2_udc.EnumStag = 0;
				g_dwc2_udc.Os = USBD_OS_WIN;
				g_usb_plat_flag = 2;
			}
		}
	}

	if (g_dwc2_udc.ResetState == RST_START_REQ )// first startup
	{
		/* board pwrup*/
		g_usb_plat_flag = 1;
		usbd_os_detect_timer_start();
		g_dwc2_udc.ResetState = RST_START_DONE;
	}
	else if (g_dwc2_udc.Os == USBD_OS_WIN) // follow by platform
	{
		if (g_dwc2_udc.ResetState == RST_RECONNET)
		{
			/* timer timeout usbrst happen*/
			g_dwc2_udc.ResetState = RST_RECONDONE;
			usbd_send_msg_to_admin(USBD_EVENT_TYPE_RESET_STOP_TIMER);
		}
		else if (g_dwc2_udc.ResetState == RST_USB_RECONNECT_DONE)
		{
			g_dwc2_udc.ResetState = RST_USB_PLUG;
			usbd_send_msg_to_admin(USBD_EVENT_TYPE_RESET_STOP_TIMER);
			io_printf("usbd: plug rst int\n");
		}
		else if (g_dwc2_udc.ResetState == RST_USB_RECONNECT)
		{
			/*unplug trigger usb core reset ,do nothing*/
			g_dwc2_udc.ResetState = RST_USB_RECONNECT_DONE;
			return;
		}
		else
		{
			/*	DISCON judge , dont consider when usb stuck , host send usbrst due to the timer exsit*/
			phyTxStat0 = *(int *)0x630C0050;
			phyTxStat1 = *(int *)0x630C0054;
			if (((phyTxStat0 & 0xF0000000) == 0x20000000) || ((phyTxStat1 & 0xF0000000) == 0x20000000 ))
			{
				usbd_send_msg_to_admin(USBD_EVENT_TYPE_RESET_UNPLUG);
				io_printf("usbd: unplug rst int \n");
			}
			return;
		}
	}
	else
	{
		if (g_dwc2_udc.ResetState == RST_USB_RECONNECT)
		{
			/*after unplug trigger usb core reset ,do nothing*/
			g_dwc2_udc.ResetState = RST_USB_RECONNECT_DONE;
			return;
		}
		else if (g_dwc2_udc.ResetState == RST_USB_RECONNECT_DONE)
		{
			/*usb plug*/
			g_dwc2_udc.ResetState = RST_USB_PLUG;
			io_printf("usbd: plug rst int\n");
		}
		else if (g_dwc2_udc.ResetState == RST_USB_PLUG)
		{
			/*set address , do nothing*/
			g_dwc2_udc.ResetState = RST_USB_SET_ADRESS;
			return;
		}
		else if ( g_dwc2_udc.ResetState == RST_USB_BY_HOST)
		{
			g_dwc2_udc.ResetState = RST_USB_SET_ADRESS;
			return;
		}
		else
		{
			/*	DISCON judge , dont consider when usb stuck , host send usbrst due to the timer exsit*/
			phyTxStat0 = *(int *)0x630C0050;
			phyTxStat1 = *(int *)0x630C0054;
			if (((phyTxStat0 & 0xF0000000) == 0x20000000) || ((phyTxStat1 & 0xF0000000) == 0x20000000 ))
			{
				usbd_send_msg_to_admin(USBD_EVENT_TYPE_RESET_UNPLUG);
				io_printf("usbd: unplug rst int \n");
				return;
			}
			else
			{
				/*usb stuck , host reset*/
				g_dwc2_udc.ResetState = RST_USB_BY_HOST;
				io_printf("usbd: HOST rst int \n");
			}
		}
	}

	/*init all-eps feature*/
	if (usb_dc_deinit() != 0) return;

	USB_OTG_DEV->DAINTMSK |= 0x10001U;

	USB_OTG_DEV->DOEPMSK = USB_OTG_DOEPMSK_STUPM |
						  USB_OTG_DOEPMSK_XFRCM;

	USB_OTG_DEV->DIEPMSK = USB_OTG_DIEPMSK_XFRCM;

	usbd_event_reset_handler();

	/* Start reading setup */
	g_dwc2_udc.Ep0State = USB_CTL_IDLE;
	g_dwc2_udc.pp_setup_sel = 0;
	g_dwc2_udc.pp_setup[0] = &setupPacket;
	g_dwc2_udc.pp_setup[1] = &setupPacket0;
	memset(&setupPacket,0,8);
	memset(&setupPacket0,0,8);
	g_dwc2_udc.setup = g_dwc2_udc.pp_setup[0];
	dwc2_ep0_start_read_setup((uint8_t *)g_dwc2_udc.setup);
}


#else  /*NTO*/

void  usbdResetIntrHandler(struct Usb_DevData * usbdInstance)
{

    io_printf("usbd: reset %d\n",g_dwc2_udc.ResetState);
    g_dwc2_udc.Ep0_intflg = 0;

	/*1. frist pwr up and identify OS
	 *   2MHZ PWM TIMER1 default
	 */
    /* The composite profile is fixed by firmware. Do not interpret a host
     * enumeration retry as OS detection and skip the real bus reset. */
    if (!(dc_profile && (dc_profile->flags & USB_DC_FIXED_CONFIG)) && PLAT_getChipVersion() == CHIP_ASIC_VERSION)
    {
        if (g_usb_plat_flag == USB_BOOT_OS_SEQ_SETP1)
        {
            if (usbd_os_detect_timer_elapsed() <= (USB_OS_PLAT_MONITOR_DELY * 2000U))
            {
                if (g_dwc2_udc.EnumStag == 0xABCD && g_dwc2_udc.ResetState == RST_START_DONE)
                {
                    g_dwc2_udc.EnumStag = 0;
                    g_dwc2_udc.Os = USBD_OS_LINUX;
                    g_dwc2_udc.ResetState = RST_USB_SET_PWRDNE;
                    g_usb_plat_flag = USB_BOOT_OS_SEQ_SETP2;
                    return;
                }
            }
            else
            {
                g_dwc2_udc.EnumStag = 0;
#ifdef RNDIS_ENABLE
                if(IPC_USB_ECM_NET==DTD_PEEK_IPC_NET_ID(HW_NET_IX))
                {
                    g_dwc2_udc.Os = USBD_OS_LINUX;
                }
                else
#endif
                {
                    g_dwc2_udc.Os = USBD_OS_WIN;
                }

                g_usb_plat_flag = USB_BOOT_OS_SEQ_SETP2;
            }
        }
    }

    if (g_dwc2_udc.ResetState == RST_START_REQ )
    {
        /* board pwrup*/
        g_usb_plat_flag = USB_BOOT_OS_SEQ_SETP1;

        usbd_os_detect_timer_start();
        g_dwc2_udc.ResetState = RST_START_DONE;

    }
    else
    {

		/* 2. WIN
		 * identify usb plug in or plug out	by softTimer 600ms
		 * if plug in ,  timer isr only set usb state
		 * if plug out , timer isr set usb state ，then notify admin
		 *	  usb plug out -> usb reset intr -> notify admin
		 *    ->usb plug in ->  usb reset intr -> usb setup enumrate
		 */
		/* 2. LINUX
		 * identify usb plug in or plug out	by softTimer 600ms
		 * if plug in ,  timer isr only set usb state
		 * if plug out , timer isr set usb state ，then notify admin
		 *	  usb plug out -> usb reset intr -> notify admin
		 *    ->usb plug in ->  usb reset intr -> 100ms ->usb reset intr -> usb setup enumrate
		 */
		//usbd_send_msg_to_admin(USBD_EVENT_TYPE_RESET_IDENTY_LINK);


	}

	/*init all-eps feature*/
	if (usb_dc_deinit() != 0) return;

    USB_OTG_DEV->DAINTMSK |= 0x10001U;
#ifndef U560_CM3
    USB_OTG_DEV->DOEPMSK = USB_OTG_DOEPMSK_STUPM | USB_OTG_DOEPMSK_XFRCM | USB_OTG_DOEPMSK_OTEPSPRM;
#else
    USB_OTG_DEV->DOEPMSK = USB_OTG_DOEPMSK_STUPM | USB_OTG_DOEPMSK_XFRCM;
#endif
    USB_OTG_DEV->DIEPMSK = USB_OTG_DIEPMSK_XFRCM;

    usbd_event_reset_handler();

    /* Start reading setup */
    g_dwc2_udc.Ep0State = USB_CTL_IDLE;
    g_dwc2_udc.pp_setup_sel = 0;
    g_dwc2_udc.pp_setup[0] = &setupPacket;
    g_dwc2_udc.pp_setup[1] = &setupPacket0;
    memset(&setupPacket,0,8);
    memset(&setupPacket0,0,8);
    g_dwc2_udc.setup = g_dwc2_udc.pp_setup[0];
    dwc2_ep0_start_read_setup((uint8_t *)g_dwc2_udc.setup);
#ifdef  RNDIS_ENABLE
    set_ecm_state(0);
#endif
}

#endif
#endif


#ifndef U560_CM3
#ifndef CR8_NOOS_PROJECT
#ifndef U560_CA7



/*****************************************************************************/
/**
* USBD_IRQHandler_IPC_Kick_Handler()
*    service for DeepSleep work mode （RNDIS OFF）
*
* @param    None
*
* @return   None
*
* @note     adpter IPC kick , CM3 monitor evts to wakeup PS do usb cb.
*
******************************************************************************/
void USBD_IRQHandler_IPC_Kick_Handler(void)
{
    USB_IRQ_MONITOR_IPC_KICK_EVT kickPingEvtStr = {0};
    uint32_t loopInx;
    uint32_t epInt,epInx;
    uint8_t ucNeedSwitchUsbIsr = 0;

    while(!usb_kick_evt_buf_empty_ps())
    {
        memset(&kickPingEvtStr, 0, sizeof(USB_IRQ_MONITOR_IPC_KICK_EVT));

        usb_kick_evt_receive_data(&kickPingEvtStr, sizeof(USB_IRQ_MONITOR_IPC_KICK_EVT));

        /*1. hanlde out ep evt*/
        for (loopInx =0; loopInx < kickPingEvtStr.activeOutCnt;loopInx++)
        {
            epInt = kickPingEvtStr.epOutState[loopInx];
            epInx = kickPingEvtStr.epOutInx[loopInx];

            if((0 == kickPingEvtStr.ulKickFlag) || (0xFF == epInx))
            {
                continue;
            }

            //io_printf("usb evet kick hdlr, out ep: %d, int: 0x%x\n", epInx, epInt);

            if ((epInt & USB_OTG_DOEPINT_XFRC) == USB_OTG_DOEPINT_XFRC)
            {
                usbd_out_ep_transc(epInx);
            }

            if(USB_RNDIS_OUT_EP == epInx)
            {
                //ucNeedSwitchUsbIsr = 1;
            }
        }

        /*2. handle in ep evt*/
        for (loopInx =0; loopInx < kickPingEvtStr.activeInCnt;loopInx++)
        {
            epInt = kickPingEvtStr.epInState[loopInx];
            epInx = kickPingEvtStr.epInInx[loopInx];

            if((0 == kickPingEvtStr.ulKickFlag) || (0xFF == epInx))
            {
                continue;
            }

            //io_printf("[USB IRQ] PING_Handler iep, epInt: 0x%x, epInx: %d\n", epInt, epInx);
            //io_printf("usb evet kick hdlr, in ep: %d, int: 0x%x\n", epInx, epInt);

            if ((epInt & USB_OTG_DIEPINT_XFRC) == USB_OTG_DIEPINT_XFRC)
            {
                usbd_in_ep_transc(epInx);
            }
        }

        /*3. handle no expect ep evt*/
        if (kickPingEvtStr.noExpectEvt)
        {
            io_printf("!!!recv evet kick evt == 0x%x\n",kickPingEvtStr.noExpectEvt);

            if(0 != (kickPingEvtStr.noExpectEvt & KICK_STATUS_USB_RESET))
            {
                ucNeedSwitchUsbIsr = 1;

                g_dwc2_udc.ResetIntrHandler(NULL);
            }
        }

        if(0 < kickPingEvtStr.logCmdSize)
        {
            io_printf("usb evet kick hdlr, log cmd len: %d\n",kickPingEvtStr.logCmdSize);
            logCmdIpcEvt_Handler(&kickPingEvtStr);
        }
    }

    if(0 != ucNeedSwitchUsbIsr)
    {
        PsHal_SendUsbCustodySwitchReq(USB_IRQ_CUSTODY_PS);
    }
}

#endif
#endif
#endif



/*****************************************************************************/
/**
* USBD_IRQHandler()
*     service for normal work mode （RNDIS ON）
*
*
* @param    None
*
* @return   None
*
* @note     ORIGIN interface keep unchange to prevent impact on other module.
*
******************************************************************************/
void USBD_IRQHandler(void)
{
    if (dc_stop_failed) return;
    uint32_t gint_status, temp, ep_idx, ep_intr, epint;
    gint_status = dwc2_get_glb_intstatus();

#ifdef  USBD_DRIVER_DEBUG
    UsbDDebugDrvCtrl_t *usbDDebugDrvCtrlPtr = usbd_debug_get_ctrl();
    uint32_t outStartTime,inStartTime;
#endif

    if ((USB_OTG_GLB->GINTSTS & 0x1U) == USB_OTG_MODE_DEVICE) {
        /* Avoid spurious interrupt */
        if (gint_status == 0) {
            return;
        }

#ifdef  USBD_DRIVER_DEBUG
		usbd_debug_irq_record(usbDDebugDrvCtrlPtr,1,NULL,0);
        outStartTime =  dw_timer_current_value(PWM_TIMER1);
#endif

		/*READ EVT INT*/
        if (gint_status & USB_OTG_GINTSTS_OEPINT) {
            ep_idx = 0;
            ep_intr = dwc2_get_outeps_intstatus();
            while (ep_intr != 0U) {
                if ((ep_intr & 0x1U) != 0U) {

                    epint = dwc2_get_outep_intstatus(ep_idx);

#ifdef  USBD_DRIVER_DEBUG
					usbd_debug_ep_record(usbDDebugDrvCtrlPtr,ep_idx,0,0);
#endif
                    if (ep_idx == 0)
                    {
#ifdef USB_EP0_TRACE
                        io_printf("usbd ep0 out: epint=0x%08x state=%u intflg=0x%x setup=%08x %08x\r\n",
                                  epint,
                                  g_dwc2_udc.Ep0State,
                                  g_dwc2_udc.Ep0_intflg,
                                  *((uint32_t *)g_dwc2_udc.setup),
                                  *(((uint32_t *)g_dwc2_udc.setup) + 1));
#endif
                        if ((epint & USB_OTG_DOEPINT_XFRC) == USB_OTG_DOEPINT_XFRC)
                        {
                            g_dwc2_udc.Ep0_intflg  |= 0x1;
#ifdef USB_EP0_TRACE
                            io_printf("usbd ep0 out: XFRC -> intflg=0x%x\r\n", g_dwc2_udc.Ep0_intflg);
#endif
                        }

                        if ((epint & USB_OTG_DOEPINT_STUP) == USB_OTG_DOEPINT_STUP)
                        {
                            g_dwc2_udc.Ep0_intflg  |= 0x2;
#ifdef USB_EP0_TRACE
                            io_printf("usbd ep0 out: STUP -> intflg=0x%x\r\n", g_dwc2_udc.Ep0_intflg);
#endif
                        }

                        /*if SET UP Stage wait setup&complete bits*/
                        if (g_dwc2_udc.Ep0State == USB_CTL_IDLE)
                        {
                            if (g_dwc2_udc.Ep0_intflg == 0x3)
                            {
                                usbdEp0_RecvDelay(2);
                                g_dwc2_udc.Ep0_intflg = 0;
#ifdef USB_EP0_TRACE
                                io_printf("usbd ep0 out: call Chapter9\r\n");
#endif

								if (USING_DESC_DMA)
								{
									usbd_setup_sg_desc_handle();
								}

                                g_dwc2_udc.Chapter9(g_dwc2_udc.AppData,g_dwc2_udc.setup);

                            }
                        }
                        /* OUT thansfer stage*/
                        else
                        {
                            if (g_dwc2_udc.Ep0_intflg == 0x1)
                            {
                                usbdEp0_RecvDelay(2);
                                g_dwc2_udc.Ep0_intflg = 0;
                                usbd_out_ep_transc(ep_idx);
                            }
                        }

						if (USING_DESC_DMA)
						{
							if ((epint & USB_OTG_DOEPINT_OTEPSPR) == USB_OTG_DOEPINT_OTEPSPR)
							{
#ifdef  USBD_DRIVER_DEBUG
								usbd_debug_ep_record(usbDDebugDrvCtrlPtr,0,0,0);
#endif
								extern void ControlOutStsPhaseRecvDone_DescDma();
								ControlOutStsPhaseRecvDone_DescDma();
							}

						}
                    }
                    else
					{
					    if ((epint & USB_OTG_DOEPINT_XFRC) == USB_OTG_DOEPINT_XFRC)
                        {
                            usbdEp0_RecvDelay(3);
                            usbd_out_ep_transc(ep_idx);
                        }
                    }

                }
                ep_intr >>= 1U;
                ep_idx++;
            }
        }

#ifdef  USBD_DRIVER_DEBUG
		usbd_debug_irq_record(usbDDebugDrvCtrlPtr, 2 , outStartTime,0);
        inStartTime = dw_timer_current_value(PWM_TIMER1);
#endif
		/*SEND EVT INT*/
        if (gint_status & USB_OTG_GINTSTS_IEPINT) {
            ep_idx = 0U;
            ep_intr = dwc2_get_ineps_intstatus();
            while (ep_intr != 0U) {
                if ((ep_intr & 0x1U) != 0U) {

                    epint = dwc2_get_inep_intstatus(ep_idx);

#ifdef  USBD_DRIVER_DEBUG
					usbd_debug_ep_record(usbDDebugDrvCtrlPtr,ep_idx,1,0);
#endif
                    if ((epint & USB_OTG_DIEPINT_XFRC) == USB_OTG_DIEPINT_XFRC)
                    {
                        usbd_in_ep_transc(ep_idx);
                    }

                }
                ep_intr >>= 1U;
                ep_idx++;
            }
        }

#ifdef  USBD_DRIVER_DEBUG
        usbd_debug_irq_record(usbDDebugDrvCtrlPtr, 3 , inStartTime,0);
#endif

		/*DEV Reset INT*/
        if (gint_status & USB_OTG_GINTSTS_USBRST) {
            USB_OTG_GLB->GINTSTS |= USB_OTG_GINTSTS_USBRST;
            USB_OTG_DEV->DCTL &= ~USB_OTG_DCTL_RWUSIG;
            g_dwc2_udc.ResetIntrHandler(NULL);
        }

		/*ENUM DONE INT*/
		if (gint_status & USB_OTG_GINTSTS_ENUMDNE) {
            USB_OTG_GLB->GINTSTS |= USB_OTG_GINTSTS_ENUMDNE;
            dwc2_set_turnaroundtime_byspeed(dwc2_get_devspeed());
            USB_OTG_DEV->DCTL |= USB_OTG_DCTL_CGINAK;
            g_dwc2_udc.StartChck = 1;

			if (u560_usbd_usb_custody_mode() == 1)
			{
				if ((USB_OTG_GLB->GINTSTS & USB_OTG_GINTSTS_USBSUSP) != 0U)
				{
					USB_OTG_GLB->GINTSTS = USB_OTG_GINTMSK_USBSUSPM;
				}
				USB_OTG_GLB->GINTMSK = USB_OTG_GLB->GINTMSK | USB_OTG_GINTMSK_USBSUSPM | USB_OTG_GINTMSK_WUIM;
			}

            io_printf("usbd: enum done int\n");
        }

        if (gint_status & USB_OTG_GINTSTS_PXFR_INCOMPISOOUT) {
            USB_OTG_GLB->GINTSTS |= USB_OTG_GINTSTS_PXFR_INCOMPISOOUT;
        }

        if (gint_status & USB_OTG_GINTSTS_IISOIXFR) {
            USB_OTG_GLB->GINTSTS |= USB_OTG_GINTSTS_IISOIXFR;
        }

        if (gint_status & USB_OTG_GINTSTS_SOF) {
            USB_OTG_GLB->GINTSTS |= USB_OTG_GINTSTS_SOF;
        }
        if (gint_status & USB_OTG_GINTSTS_USBSUSP) {
            USB_OTG_GLB->GINTSTS |= USB_OTG_GINTSTS_USBSUSP;
			io_printf("suspend intr\n");

#ifndef U560_CM3
			if (USB_OTG_DEV->DSTS & 0x1) {

				if (u560_usbd_usb_custody_mode() == 1)
				{
					Usbd_EnterSuspend_State();
				}
			}
#endif
        }
        if (gint_status & USB_OTG_GINTSTS_WKUINT) {
            USB_OTG_GLB->GINTSTS |= USB_OTG_GINTSTS_WKUINT;
			io_printf("wakeup intr\n");
			if (u560_usbd_usb_custody_mode() == 1)
			{
				Usbd_EnterActive_State();
			}
        }
        if (gint_status & USB_OTG_GINTSTS_OTGINT) {
            temp = USB_OTG_GLB->GOTGINT;
            if ((temp & USB_OTG_GOTGINT_SEDET) == USB_OTG_GOTGINT_SEDET) {
            } else {
            }
            USB_OTG_GLB->GOTGINT |= temp;
        }
    }

#ifdef  USBD_DRIVER_DEBUG
	usbd_debug_irq_record(usbDDebugDrvCtrlPtr, 4, 0, 0);
#endif

}


/*************************************event handler*******************************************/
void usbd_event_connect_handler(void)
{
     usbd_event_handler(USBD_EVENT_CONNECTED);
}

void usbd_event_disconnect_handler(void)
{

}

void usbd_event_resume_handler(void)
{

}

void usbd_event_suspend_handler(void)
{

}

void usbd_event_reset_handler(void)
{
    if (dc_stop_failed) return;
    usbd_set_address(0);
    struct usbd_endpoint_cfg ep0_cfg;

    ep0_cfg.ep_mps = USB_CTRL_EP_MPS;
    ep0_cfg.ep_type = USB_ENDPOINT_TYPE_CONTROL;
    ep0_cfg.ep_addr = USB_CONTROL_IN_EP0;
    usbd_ep_open(&ep0_cfg);
    ep0_cfg.ep_addr = USB_CONTROL_OUT_EP0;
    usbd_ep_open(&ep0_cfg);
    usbd_event_handler(USBD_EVENT_RESET);
}



void usbd_vote_per1_sleep(uint8_t ucEnableSleep)
{
#if  (CONFIG_CPTOP_VERSION==0x1)

    if(ucEnableSleep)
    {
        dw_pwr_vote_per1_sleep(PER1_MODULE_USB, PERx_ENABLE_SLEEP);
    }
    else
    {
        dw_pwr_vote_per1_sleep(PER1_MODULE_USB, PERx_DISABLE_SLEEP);
    }
#endif
}

void usbd_vote_per1_sleep_for_ps(void)
{
    if(0 == g_dwc2_udc.StartChck)
    {
        usbd_vote_per1_sleep(1);
    }
    else
    {
        usbd_vote_per1_sleep(0);
    }
}

int usb_is_plugstate(void)
{
	if(g_dwc2_udc.StartChck == 1)
	{
		return (g_dwc2_udc.ResetState == RST_USB_PLUG)||(g_dwc2_udc.ResetState == RST_START_DONE)||(g_dwc2_udc.ResetState == RST_USB_SET_PWRDNE);
	}
	else
	{
		return 0;
	}

}


//=====================================usb hibernation Api==============================================

void print_usb_reg()
{
	io_printf("--------------------\n");

	io_printf("GINTMSK = 0x%x\n",USB_OTG_GLB->GINTMSK);
	io_printf("GOTGCTL = 0x%x\n",USB_OTG_GLB->GOTGCTL);
	io_printf("GUSBCFG = 0x%x\n",USB_OTG_GLB->GUSBCFG);
	io_printf("GRXFSIZ = 0x%x\n",USB_OTG_GLB->GRXFSIZ);
	io_printf("GNPTXFSIZ = 0x%x\n",USB_OTG_GLB->DIEPTXF0_HNPTXFSIZ);
	io_printf("GAHBCFG = 0x%x\n",USB_OTG_GLB->GAHBCFG);
	io_printf("PCGCCTL = 0x%x\n",USB_OTG_PCGCCTL);

	io_printf("DCFG = 0x%x\n",USB_OTG_DEV->DCFG);
	io_printf("DCTL = 0x%x\n",USB_OTG_DEV->DCTL);
	io_printf("DAINTMSK = 0x%x\n",USB_OTG_DEV->DAINTMSK);
	io_printf("DOEPMSK = 0x%x\n",USB_OTG_DEV->DOEPMSK);
	io_printf("DIEPMSK = 0x%x\n",USB_OTG_DEV->DIEPMSK);

	io_printf("DIEPTSIZ0 = 0x%x\n",USB_OTG_INEP(0)->DIEPTSIZ);
	io_printf("DIEPCTL0 = 0x%x\n", USB_OTG_INEP(0)->DIEPCTL);
	io_printf("DIEPDMA0 = 0x%x\n",USB_OTG_INEP(0)->DIEPDMA);
	io_printf("DIEPTXF0 = 0x%x\n",USB_OTG_GLB->DIEPTXF[0]);
	io_printf("DIEPTSIZ0 = 0x%x\n",USB_OTG_OUTEP(0)->DOEPTSIZ);
	io_printf("DIEPCTL0 = 0x%x\n",USB_OTG_OUTEP(0)->DOEPCTL);
	io_printf("DIEPDMA0 = 0x%x\n",USB_OTG_OUTEP(0)->DOEPDMA);
	io_printf("GPWRDN = 0x%x\n",	USB_OTG_GLB->GPWRDN);

}

static inline void Usbd_Reinit_Phy()
{
	uint32_t regcu;

    /* USB PMU Power - ctrl hclk*/
    regcu = io_in32(U560_SOC_GLOBAL_ADDR);
    regcu = regcu | ((uint32_t)1<<27);
    io_out32(U560_SOC_GLOBAL_ADDR, regcu);

	/*USB Phy Power*/
    regcu = io_in32(U560_SOC_PCU_ADDR + 0x20);
    regcu = regcu & (~((uint32_t)1<<29));
    io_out32(U560_SOC_PCU_ADDR + 0x20, regcu);//portreset
    regcu = io_in32(U560_SOC_PCU_ADDR + 0x20);
    regcu = regcu & (~((uint32_t)1<<30));
    io_out32(U560_SOC_PCU_ADDR + 0x20, regcu);//por

    /*USB Func EN*/
    regcu = io_in32(U560_SOC_GLOBAL_ADDR);
    regcu = regcu | 0x2;
    io_out32(U560_SOC_GLOBAL_ADDR, regcu);

	/*USB Hibernation configure-COMMON Bit9 DCDENB0 bit0*/
	regcu = io_in32(U560_SOC_GLOBAL_ADDR + 0x124);
	regcu = (regcu | ((uint32_t)1 << 9)) & (~(uint32_t)1);
	io_out32(U560_SOC_GLOBAL_ADDR + 0x124, regcu);


    /*USB Global Otg configure- IDPULLUP0*/
    regcu = io_in32(U560_SOC_GLOBAL_ADDR + 0x110);
    regcu = regcu | ((uint32_t)1 << 4);
    io_out32(U560_SOC_GLOBAL_ADDR + 0x110, regcu);

	usleep(50);
}


static inline void Usbd_SaveRigster_Context(void)
{

	/*save global registers*/
	usb_pwr_ctx.saved_registers[GINTMSK] = USB_OTG_GLB->GINTMSK;
	usb_pwr_ctx.saved_registers[GOTGCTL] = USB_OTG_GLB->GOTGCTL;
	usb_pwr_ctx.saved_registers[GUSBCFG] = USB_OTG_GLB->GUSBCFG;
	usb_pwr_ctx.saved_registers[GRXFSIZ] =	USB_OTG_GLB->GRXFSIZ;
	usb_pwr_ctx.saved_registers[GNPTXFSIZ] = USB_OTG_GLB->DIEPTXF0_HNPTXFSIZ;
	//usb_pwr_ctx.saved_registers[GREFCLK] = USB_OTG_GLB->GREFCLK;
	usb_pwr_ctx.saved_registers[GAHBCFG] = USB_OTG_GLB->GAHBCFG;

	usb_pwr_ctx.saved_registers[PCGCCTL] = USB_OTG_PCGCCTL;
	usb_pwr_ctx.saved_registers[DCFG] = USB_OTG_DEV->DCFG;
	usb_pwr_ctx.saved_registers[DCTL] = USB_OTG_DEV->DCTL;
	usb_pwr_ctx.saved_registers[DAINTMSK] = USB_OTG_DEV->DAINTMSK;
	usb_pwr_ctx.saved_registers[DOEPMSK] = USB_OTG_DEV->DOEPMSK;
	usb_pwr_ctx.saved_registers[DIEPMSK] = USB_OTG_DEV->DIEPMSK;

	/*save eps registers*/
	usb_pwr_ctx.saved_registers[DIEPTSIZ0] = USB_OTG_INEP(0)->DIEPTSIZ;
	usb_pwr_ctx.saved_registers[DIEPCTL0] = USB_OTG_INEP(0)->DIEPCTL;
	usb_pwr_ctx.saved_registers[DIEPDMA0] = USB_OTG_INEP(0)->DIEPDMA;
	usb_pwr_ctx.saved_registers[DIEPTXF0] = USB_OTG_GLB->DIEPTXF[0];
	usb_pwr_ctx.saved_registers[DOEPTSIZ0] = USB_OTG_OUTEP(0)->DOEPTSIZ;
	usb_pwr_ctx.saved_registers[DOEPCTL0] = USB_OTG_OUTEP(0)->DOEPCTL;
	usb_pwr_ctx.saved_registers[DOEPDMA0] = USB_OTG_OUTEP(0)->DOEPDMA;

	usb_pwr_ctx.saved_registers[DIEPTSIZ1] = USB_OTG_INEP(1)->DIEPTSIZ;
	usb_pwr_ctx.saved_registers[DIEPCTL1] = USB_OTG_INEP(1)->DIEPCTL;
	usb_pwr_ctx.saved_registers[DIEPDMA1] = USB_OTG_INEP(1)->DIEPDMA;
	usb_pwr_ctx.saved_registers[DIEPTXF1] = USB_OTG_GLB->DIEPTXF[1];
	usb_pwr_ctx.saved_registers[DIEPTSIZ2] = USB_OTG_INEP(2)->DIEPTSIZ;
	usb_pwr_ctx.saved_registers[DIEPCTL2] = USB_OTG_INEP(2)->DIEPCTL;
	usb_pwr_ctx.saved_registers[DIEPDMA2] = USB_OTG_INEP(2)->DIEPDMA;
	usb_pwr_ctx.saved_registers[DIEPTXF2] = USB_OTG_GLB->DIEPTXF[2];
	usb_pwr_ctx.saved_registers[DOEPTSIZ3] = USB_OTG_OUTEP(3)->DOEPTSIZ;
	usb_pwr_ctx.saved_registers[DOEPCTL3] = USB_OTG_OUTEP(3)->DOEPCTL;
	usb_pwr_ctx.saved_registers[DOEPDMA3] = USB_OTG_OUTEP(3)->DOEPDMA;

	usb_pwr_ctx.saved_registers[DIEPTSIZ4] = USB_OTG_INEP(4)->DIEPTSIZ;
	usb_pwr_ctx.saved_registers[DIEPCTL4] = USB_OTG_INEP(4)->DIEPCTL;
	usb_pwr_ctx.saved_registers[DIEPDMA4] = USB_OTG_INEP(4)->DIEPDMA;
	usb_pwr_ctx.saved_registers[DIEPTXF4] = USB_OTG_GLB->DIEPTXF[4];
	usb_pwr_ctx.saved_registers[DIEPTSIZ5] = USB_OTG_INEP(5)->DIEPTSIZ;
	usb_pwr_ctx.saved_registers[DIEPCTL5] = USB_OTG_INEP(5)->DIEPCTL;
	usb_pwr_ctx.saved_registers[DIEPDMA5] = USB_OTG_INEP(5)->DIEPDMA;
	usb_pwr_ctx.saved_registers[DIEPTXF5] = USB_OTG_GLB->DIEPTXF[5];
	usb_pwr_ctx.saved_registers[DOEPTSIZ6] = USB_OTG_OUTEP(6)->DOEPTSIZ;
	usb_pwr_ctx.saved_registers[DOEPCTL6] = USB_OTG_OUTEP(6)->DOEPCTL;
	usb_pwr_ctx.saved_registers[DOEPDMA6] = USB_OTG_OUTEP(6)->DOEPDMA;
	usb_pwr_ctx.saved_registers[DIEPTSIZ8] = USB_OTG_INEP(8)->DIEPTSIZ;

	usb_pwr_ctx.saved_registers[DIEPTSIZ7] = USB_OTG_INEP(7)->DIEPTSIZ;
	usb_pwr_ctx.saved_registers[DIEPCTL7] = USB_OTG_INEP(7)->DIEPCTL;
	usb_pwr_ctx.saved_registers[DIEPDMA7] = USB_OTG_INEP(7)->DIEPDMA;
	usb_pwr_ctx.saved_registers[DIEPTXF7] = USB_OTG_GLB->DIEPTXF[7];
	usb_pwr_ctx.saved_registers[DIEPCTL8] = USB_OTG_INEP(8)->DIEPCTL;
	usb_pwr_ctx.saved_registers[DIEPDMA8] = USB_OTG_INEP(8)->DIEPDMA;
	usb_pwr_ctx.saved_registers[DIEPTXF8] = USB_OTG_GLB->DIEPTXF[8];
	usb_pwr_ctx.saved_registers[DOEPTSIZ9] = USB_OTG_OUTEP(9)->DOEPTSIZ;
	usb_pwr_ctx.saved_registers[DOEPCTL9] = USB_OTG_OUTEP(9)->DOEPCTL;
	usb_pwr_ctx.saved_registers[DOEPDMA9] = USB_OTG_OUTEP(9)->DOEPDMA;

	usb_pwr_ctx.saved_registers[DIEPTSIZ10] = USB_OTG_INEP(10)->DIEPTSIZ;
	usb_pwr_ctx.saved_registers[DIEPCTL10] = USB_OTG_INEP(10)->DIEPCTL;
	usb_pwr_ctx.saved_registers[DIEPDMA10] = USB_OTG_INEP(10)->DIEPDMA;
	usb_pwr_ctx.saved_registers[DIEPTXF10] = USB_OTG_GLB->DIEPTXF[10];
	usb_pwr_ctx.saved_registers[DIEPTSIZ11] = USB_OTG_INEP(11)->DIEPTSIZ;
	usb_pwr_ctx.saved_registers[DIEPCTL11] = USB_OTG_INEP(11)->DIEPCTL;
	usb_pwr_ctx.saved_registers[DIEPDMA11] = USB_OTG_INEP(11)->DIEPDMA;
	usb_pwr_ctx.saved_registers[DIEPTXF11] = USB_OTG_GLB->DIEPTXF[11];
	usb_pwr_ctx.saved_registers[DOEPTSIZ12] = USB_OTG_OUTEP(12)->DOEPTSIZ;
	usb_pwr_ctx.saved_registers[DOEPCTL12] = USB_OTG_OUTEP(12)->DOEPCTL;
	usb_pwr_ctx.saved_registers[DOEPDMA12] = USB_OTG_OUTEP(12)->DOEPDMA;
#if defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1
    if (dc_profile) {
        for (unsigned ep=1; ep<16; ++ep) {
            if (dc_profile->extra_in & (1U<<ep)) {
                extra_ep_saved[ep][0] = USB_OTG_INEP(ep)->DIEPTSIZ;
                extra_ep_saved[ep][1] = USB_OTG_INEP(ep)->DIEPCTL;
                extra_ep_saved[ep][2] = USB_OTG_INEP(ep)->DIEPDMA;
            }
            if (dc_profile->extra_out & (1U<<ep)) {
                extra_ep_saved[ep][3] = USB_OTG_OUTEP(ep)->DOEPTSIZ;
                extra_ep_saved[ep][4] = USB_OTG_OUTEP(ep)->DOEPCTL;
                extra_ep_saved[ep][5] = USB_OTG_OUTEP(ep)->DOEPDMA;
            }
            extra_fifo_saved[ep] = USB_OTG_GLB->DIEPTXF[ep-1];
        }
        epinfo_saved = USB_OTG_GLB->GDFIFOCFG;
    }
#endif


}


static inline void Usbd_RestoreRigster_Context(void)
{

	USB_OTG_GLB->GINTMSK = usb_pwr_ctx.saved_registers[GINTMSK];
	USB_OTG_GLB->GOTGCTL = usb_pwr_ctx.saved_registers[GOTGCTL];
	//USB_OTG_GLB->GUSBCFG = usb_pwr_ctx.saved_registers[GUSBCFG];
	USB_OTG_GLB->GRXFSIZ = usb_pwr_ctx.saved_registers[GRXFSIZ];
	USB_OTG_GLB->DIEPTXF0_HNPTXFSIZ = usb_pwr_ctx.saved_registers[GNPTXFSIZ];
	//USB_OTG_GLB->GREFCLK = usb_pwr_ctx.saved_registers[GREFCLK];

	//USB_OTG_DEV->DCFG = usb_pwr_ctx.saved_registers[DCFG];
	USB_OTG_DEV->DCTL = usb_pwr_ctx.saved_registers[DCTL];
	USB_OTG_DEV->DAINTMSK = usb_pwr_ctx.saved_registers[DAINTMSK];
	USB_OTG_DEV->DOEPMSK = usb_pwr_ctx.saved_registers[DOEPMSK];
	USB_OTG_DEV->DIEPMSK = usb_pwr_ctx.saved_registers[DIEPMSK];


	USB_OTG_INEP(0)->DIEPTSIZ = usb_pwr_ctx.saved_registers[DIEPTSIZ0];
	USB_OTG_INEP(0)->DIEPCTL = usb_pwr_ctx.saved_registers[DIEPCTL0];
	USB_OTG_INEP(0)->DIEPDMA = usb_pwr_ctx.saved_registers[DIEPDMA0];
	USB_OTG_GLB->DIEPTXF[0] = usb_pwr_ctx.saved_registers[DIEPTXF0];
	USB_OTG_OUTEP(0)->DOEPTSIZ = usb_pwr_ctx.saved_registers[DOEPTSIZ0];
	USB_OTG_OUTEP(0)->DOEPCTL = usb_pwr_ctx.saved_registers[DOEPCTL0];
	USB_OTG_OUTEP(0)->DOEPDMA = usb_pwr_ctx.saved_registers[DOEPDMA0];

	USB_OTG_INEP(1)->DIEPTSIZ = usb_pwr_ctx.saved_registers[DIEPTSIZ1];
	USB_OTG_INEP(1)->DIEPCTL = usb_pwr_ctx.saved_registers[DIEPCTL1];
	USB_OTG_INEP(1)->DIEPDMA = usb_pwr_ctx.saved_registers[DIEPDMA1];
	USB_OTG_GLB->DIEPTXF[1] = usb_pwr_ctx.saved_registers[DIEPTXF1];
	USB_OTG_INEP(2)->DIEPTSIZ = usb_pwr_ctx.saved_registers[DIEPTSIZ2];
	USB_OTG_INEP(2)->DIEPCTL = usb_pwr_ctx.saved_registers[DIEPCTL2];
	USB_OTG_INEP(2)->DIEPDMA = usb_pwr_ctx.saved_registers[DIEPDMA2];
	USB_OTG_GLB->DIEPTXF[2] = usb_pwr_ctx.saved_registers[DIEPTXF2];
	USB_OTG_OUTEP(3)->DOEPTSIZ = usb_pwr_ctx.saved_registers[DOEPTSIZ3];
	USB_OTG_OUTEP(3)->DOEPCTL = usb_pwr_ctx.saved_registers[DOEPCTL3];
	USB_OTG_OUTEP(3)->DOEPDMA = usb_pwr_ctx.saved_registers[DOEPDMA3];

	USB_OTG_INEP(4)->DIEPTSIZ = usb_pwr_ctx.saved_registers[DIEPTSIZ4];
	USB_OTG_INEP(4)->DIEPCTL = usb_pwr_ctx.saved_registers[DIEPCTL4];
	USB_OTG_INEP(4)->DIEPDMA = usb_pwr_ctx.saved_registers[DIEPDMA4];
	USB_OTG_GLB->DIEPTXF[4] = usb_pwr_ctx.saved_registers[DIEPTXF4];
	USB_OTG_INEP(5)->DIEPTSIZ = usb_pwr_ctx.saved_registers[DIEPTSIZ5];
	USB_OTG_INEP(5)->DIEPCTL = usb_pwr_ctx.saved_registers[DIEPCTL5];
	USB_OTG_INEP(5)->DIEPDMA = usb_pwr_ctx.saved_registers[DIEPDMA5];
	USB_OTG_GLB->DIEPTXF[5] = usb_pwr_ctx.saved_registers[DIEPTXF5];
	USB_OTG_OUTEP(6)->DOEPTSIZ = usb_pwr_ctx.saved_registers[DOEPTSIZ6];
	USB_OTG_OUTEP(6)->DOEPCTL = usb_pwr_ctx.saved_registers[DOEPCTL6];
	USB_OTG_OUTEP(6)->DOEPDMA = usb_pwr_ctx.saved_registers[DOEPDMA6];

	USB_OTG_INEP(7)->DIEPTSIZ = usb_pwr_ctx.saved_registers[DIEPTSIZ7];
	USB_OTG_INEP(7)->DIEPCTL = usb_pwr_ctx.saved_registers[DIEPCTL7];
	USB_OTG_INEP(7)->DIEPDMA = usb_pwr_ctx.saved_registers[DIEPDMA7];
	USB_OTG_GLB->DIEPTXF[7] = usb_pwr_ctx.saved_registers[DIEPTXF7];
	USB_OTG_INEP(8)->DIEPTSIZ = usb_pwr_ctx.saved_registers[DIEPTSIZ8];
	USB_OTG_INEP(8)->DIEPCTL = usb_pwr_ctx.saved_registers[DIEPCTL8];
	USB_OTG_INEP(8)->DIEPDMA = usb_pwr_ctx.saved_registers[DIEPDMA8];
	USB_OTG_GLB->DIEPTXF[8] = usb_pwr_ctx.saved_registers[DIEPTXF8];
	USB_OTG_OUTEP(9)->DOEPTSIZ = usb_pwr_ctx.saved_registers[DOEPTSIZ9];
	USB_OTG_OUTEP(9)->DOEPCTL = usb_pwr_ctx.saved_registers[DOEPCTL9];
	USB_OTG_OUTEP(9)->DOEPDMA = usb_pwr_ctx.saved_registers[DOEPDMA9];

	USB_OTG_INEP(10)->DIEPTSIZ = usb_pwr_ctx.saved_registers[DIEPTSIZ10];
	USB_OTG_INEP(10)->DIEPCTL = usb_pwr_ctx.saved_registers[DIEPCTL10];
	USB_OTG_INEP(10)->DIEPDMA = usb_pwr_ctx.saved_registers[DIEPDMA10];
	USB_OTG_GLB->DIEPTXF[10] = usb_pwr_ctx.saved_registers[DIEPTXF10];
	USB_OTG_INEP(11)->DIEPTSIZ = usb_pwr_ctx.saved_registers[DIEPTSIZ11];
	USB_OTG_INEP(11)->DIEPCTL = usb_pwr_ctx.saved_registers[DIEPCTL11];
	USB_OTG_INEP(11)->DIEPDMA = usb_pwr_ctx.saved_registers[DIEPDMA11];
	USB_OTG_GLB->DIEPTXF[11] = usb_pwr_ctx.saved_registers[DIEPTXF11];
	USB_OTG_OUTEP(12)->DOEPTSIZ = usb_pwr_ctx.saved_registers[DOEPTSIZ12];
	USB_OTG_OUTEP(12)->DOEPCTL = usb_pwr_ctx.saved_registers[DOEPCTL12];
	USB_OTG_OUTEP(12)->DOEPDMA = usb_pwr_ctx.saved_registers[DOEPDMA12];
#if defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1
    if (dc_profile) {
        for (unsigned ep=1; ep<16; ++ep) {
            if (dc_profile->extra_in & (1U<<ep)) {
                USB_OTG_INEP(ep)->DIEPTSIZ = extra_ep_saved[ep][0];
                USB_OTG_INEP(ep)->DIEPCTL = extra_ep_saved[ep][1];
                USB_OTG_INEP(ep)->DIEPDMA = extra_ep_saved[ep][2];
            }
            if (dc_profile->extra_out & (1U<<ep)) {
                USB_OTG_OUTEP(ep)->DOEPTSIZ = extra_ep_saved[ep][3];
                USB_OTG_OUTEP(ep)->DOEPCTL = extra_ep_saved[ep][4];
                USB_OTG_OUTEP(ep)->DOEPDMA = extra_ep_saved[ep][5];
            }
            USB_OTG_GLB->DIEPTXF[ep-1] = extra_fifo_saved[ep];
        }
        USB_OTG_GLB->GDFIFOCFG = epinfo_saved;
    }
#endif

}


void Usbd_EnterSuspend_State(void)
{

	usb_pwr_ctx.power_state = USB_POWER_STATE_SUSPEND;

}

void Usbd_EnterActive_State(void)
{
	usb_pwr_ctx.power_state = USB_POWER_STATE_ACTIVE;
}

void Usbd_EnterHibernation_State(void)
{
	IRQ_DeRegister(USB_DEV_INT_ID);

	Usbd_SaveRigster_Context();

#ifdef HIBERNATION_NOOS_TEST
	io_printf("-------Before Suspend------\n");
	print_usb_reg();
#endif

	/*PMU Act En*/
	USB_OTG_GLB->GPWRDN = USB_OTG_GLB->GPWRDN | USB_OTG_GPWRDN_PMUACT;
	usleep(1);

	/*PHY Clock Stop*/
	USB_OTG_PCGCCTL = USB_OTG_PCGCCTL | USB_OTG_PCGCCTL_STOPCLK;
	usleep(1);

	/*PMU INT Sel External*/
	USB_OTG_GLB->GPWRDN = USB_OTG_GLB->GPWRDN | USB_OTG_GPWRDN_PMUINT;
	usleep(1);


#ifndef HIBERNATION_NOOS_TEST
	/*Mask PMU internal Interrupt*/
	USB_OTG_GLB->GPWRDN = USB_OTG_GLB->GPWRDN | USB_OTG_GPWRDN_LINESC
							| USB_OTG_GPWRDN_RSTDET | USB_OTG_GPWRDN_STSCI | USB_OTG_GPWRDN_DISCONDET;
	usleep(1);
#endif


	/*Power process*/
	USB_OTG_GLB->GPWRDN = USB_OTG_GLB->GPWRDN | USB_OTG_GPWRDN_PWRDNCLMP;
	usleep(1);
	USB_OTG_GLB->GPWRDN = USB_OTG_GLB->GPWRDN | USB_OTG_GPWRDN_PWRDNSWT;
	usleep(1);

	usb_pwr_ctx.power_state = USB_POWER_STATE_HIBERNATION;

#ifdef HIBERNATION_NOOS_TEST
	io_printf("enter hibernation\n");
	print_usb_reg();
#endif

}


/* mode == 0 , resume
   mode == 1 , wakeup */
void Usbd_Resume_WakeUp_Handler(uint32_t mode)
{
	IRQ_DeRegister(USB_DEV_INT_ID);

	uint32_t regVal;
	Usbd_Reinit_Phy();

	/*resume pmu sequence MODE == 1-REMOTE WAKEUP  0-Host wakeup*/
	/*step to 12*/
	USB_OTG_GLB->GPWRDN = USB_OTG_GLB->GPWRDN & (~USB_OTG_GPWRDN_PWRDNSWT);
	usleep(1);
	USB_OTG_GLB->GPWRDN = USB_OTG_GLB->GPWRDN & (~USB_OTG_GPWRDN_RST);
	usleep(1);
	USB_OTG_GLB->GPWRDN = USB_OTG_GLB->GPWRDN | USB_OTG_GPWRDN_RESTORE;
	usleep(1);
	USB_OTG_GLB->GPWRDN = USB_OTG_GLB->GPWRDN & (~USB_OTG_GPWRDN_PWRDNCLMP);
	usleep(1);
	USB_OTG_GLB->GPWRDN = USB_OTG_GLB->GPWRDN | USB_OTG_GPWRDN_RST;
	usleep(1);

	USB_OTG_GLB->GPWRDN = USB_OTG_GLB->GPWRDN & (~USB_OTG_GPWRDN_PMUINT);

	/*c*/
	regVal = usb_pwr_ctx.saved_registers[PCGCCTL];
	regVal = (regVal & 0xFFFFC000) | ((uint32_t)0x1 << 17); // clear bit 13:0 , bit17 set - StsChngInt
	USB_OTG_PCGCCTL = regVal;
	/*d*/
	regVal = usb_pwr_ctx.saved_registers[GAHBCFG];
	regVal = regVal | 0x1;  //GlbIntrMsk =1 bit0
	USB_OTG_GLB->GAHBCFG = regVal;
	/*f*/
	USB_OTG_GLB->GINTSTS = 0xFFFFFFFF;
	USB_OTG_GLB->GINTMSK = 0x10000;//RstDoneIntMsk =1 bit16
	/*g*/
	USB_OTG_GLB->GUSBCFG = usb_pwr_ctx.saved_registers[GUSBCFG];
	USB_OTG_DEV->DCFG = usb_pwr_ctx.saved_registers[DCFG];
	/*h*/
	if (mode == 1)
	{
		regVal = usb_pwr_ctx.saved_registers[PCGCCTL];
		regVal = (regVal & 0xFFFFC000) | ((uint32_t)0x1 << 17); // set bit 13:0 =0
		USB_OTG_PCGCCTL = regVal;
		usleep(1);
		regVal = usb_pwr_ctx.saved_registers[PCGCCTL];
		regVal = (regVal & 0xFFFFC000) | ((uint32_t)0x1 << 17) | 0x2000; // set bit13 -EssRegRestored
		USB_OTG_PCGCCTL = regVal;

	}
	else
	{
		regVal = usb_pwr_ctx.saved_registers[PCGCCTL];
		regVal = (regVal & 0xFFFFC000) | ((uint32_t)0x1 << 17) | 0x208; // set bit 12:0
		USB_OTG_PCGCCTL = regVal;
		usleep(1);
		regVal = usb_pwr_ctx.saved_registers[PCGCCTL];
		regVal = (regVal & 0xFFFFC000) | ((uint32_t)0x1 << 17) | 0x2208; // add set bit13 restore
		USB_OTG_PCGCCTL = regVal;
	}


	/*wait for Restore Done - bit16*/
	while(1)
	{
		if ((USB_OTG_GLB->GINTSTS & (1U << 16)) != 0U)
		{
			USB_OTG_GLB->GINTSTS = 0xFFFFFFFF;
			break;
		}
		usleep(1);
	}


	/*17*/
	USB_OTG_GLB->GPWRDN = USB_OTG_GLB->GPWRDN & (~USB_OTG_GPWRDN_RESTORE);
	usleep(1);

	/*18*/
	if (mode == 0)
	{
		regVal = USB_OTG_PCGCCTL;
		regVal = regVal & (~((uint32_t)0x1 << 3)); //bit3 - rstpddn module
		USB_OTG_PCGCCTL = regVal;
	}

	/*19*/
	USB_OTG_GLB->GUSBCFG = usb_pwr_ctx.saved_registers[GUSBCFG];
	USB_OTG_DEV->DCFG = usb_pwr_ctx.saved_registers[DCFG];
	USB_OTG_DEV->DCTL = usb_pwr_ctx.saved_registers[DCTL];
	USB_OTG_GLB->GPWRDN = USB_OTG_GLB->GPWRDN & (~USB_OTG_GPWRDN_PMUACT);
	usleep(2);

	/*22*/
	if (mode == 0)
	{
		regVal = USB_OTG_DEV->DCTL;
		regVal = regVal | ((uint32_t)0x1 << 11); // bit11 - PWROnPrgODone set
		USB_OTG_DEV->DCTL = regVal;
		usleep(1000);
	}
	else
	{
		regVal = usb_pwr_ctx.saved_registers[DCTL];
		regVal = regVal | 0x1; // bit0 - rmtwakeupflg
		USB_OTG_DEV->DCTL = regVal;
		usleep(1000);
	}


	USB_OTG_GLB->GINTSTS = 0xFFFFFFFF; // clear interrupts
	IRQ_RegisterCallBack(USB_DEV_INT_ID,USBD_IRQHandler);

	/*restore ip registers*/
	USB_OTG_GLB->GAHBCFG = usb_pwr_ctx.saved_registers[GAHBCFG];
	Usbd_RestoreRigster_Context();


	if (mode == 1)
	{
		regVal = USB_OTG_DEV->DCTL;
		regVal = regVal & (~ (uint32_t)0x1);
		USB_OTG_DEV->DCTL = regVal;

	}

	usb_pwr_ctx.power_state = USB_POWER_STATE_ACTIVE;

#ifdef HIBERNATION_NOOS_TEST
	io_printf("exit hibernation\n");
	print_usb_reg();
#endif

}


#ifdef HIBERNATION_NOOS_TEST

void wakeup_isrHandler(void)
{
	io_printf("recv host wakeup interrupt\n");
	Usbd_Resume_WakeUp_Handler(0);

}
#endif


void * get_usbd_device_pointer()
{
	return  &g_dwc2_udc;
}


/*lint -restore*/
