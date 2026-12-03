/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dw_usb2_hw.h
Description : DesignWare USB 2.0 hardware definitions.
History:
***************************************************************************/

#ifndef  __DW_USB_HW_H__
#define __DW_USB_HW_H__

#include "armv7_system.h"
#include "basic_io.h"
#include "platform_config.h"

#define USB_NUM_INSTANCES  1

#ifndef U560_USB_RNDIS_TX_SG_ENABLE
#define U560_USB_RNDIS_TX_SG_ENABLE 0
#endif
#if U560_USB_RNDIS_TX_SG_ENABLE == 1
#ifndef USBD_CFG_USE_DESC
#define USBD_CFG_USE_DESC
#endif
#endif

#ifdef  USBD_CFG_USE_DESC
#define USING_DESC_DMA     1
#else
#define USING_DESC_DMA     0
#endif


/*
 * Per-EP descriptor/register snapshot recorder (usb_debug_inf.c/h).
 * Uncomment to enable: dumps to a fixed non-cacheable block that the
 * tools/debugger dump_ca7 flow captures. Default off (zero runtime cost).
 */
//#define USBD_DRIVER_DEBUG

/*
 * Keep the per-descriptor residual of the last multi-descriptor SG IN
 * completion so a short transfer can be diagnosed from task context.  The
 * ISR only stores numbers; nothing is printed from interrupt.
 */
/* #define USBD_SG_COMPLETION_DEBUG */

/* Legacy per-EP requests need one descriptor. Pipeline requests own separate
 * contiguous slabs and can be prepared while the endpoint is active. */
#define RNDIS_XFER_DESC_SIZE 1
#define SG_DESC_CONFIG_CNT 20

/* usb_ep_xfer_desc_malloc() silently truncates cfg_desc_num when the pool runs
 * short, which would hand an endpoint a zero-descriptor slice and fail every
 * transfer with -3. Keep the fixed allocation below inside the pool. The SD
 * profile adds at most one extra IN and one extra OUT endpoint. */
#define USB_SG_FIXED_DESC_USERS (8U + 5U + 1U + RNDIS_XFER_DESC_SIZE)
#define USB_SG_MAX_EXTRA_DESC_USERS 2U
typedef char usb_sg_desc_pool_has_slack[
    (USB_SG_FIXED_DESC_USERS + USB_SG_MAX_EXTRA_DESC_USERS) <=
    (unsigned)SG_DESC_CONFIG_CNT ? 1 : -1];

/**
 * USB Hardware Core define
 */

#define FS_PORT 0
#define HS_PORT 1

#define USB_BASE    		(U560_USB_BASE)
#define USB_DEV_INT_ID      (USB_IRQn)
#define USB_EP_MAX_NUM      (16)

#ifndef CONFIG_USB_DWC2_PORT
#define CONFIG_USB_DWC2_PORT HS_PORT
#define CONFIG_USB_HS
#endif

#ifndef CONFIG_USB_DWC2_DMA_ENABLE
#define CONFIG_USB_DWC2_DMA_ENABLE
#endif

#ifndef CONFIG_DWC2_VBUS_SENSING_ENABLE
//#error "please pay attention to this property"
#endif

#if CONFIG_USB_DWC2_PORT == FS_PORT

#define USB_RAM_SIZE 1280 /* define with minimum value*/

/*FIFO sizes in bytes (total available memory for FIFOs is 1.25KB )*/
#ifndef CONFIG_USB_DWC2_RX_FIFO_SIZE
#define CONFIG_USB_DWC2_RX_FIFO_SIZE (512)
#endif

#ifndef CONFIG_USB_DWC2_TX0_FIFO_SIZE
#define CONFIG_USB_DWC2_TX0_FIFO_SIZE (64)
#endif

#ifndef CONFIG_USB_DWC2_TX1_FIFO_SIZE
#define CONFIG_USB_DWC2_TX1_FIFO_SIZE (128)
#endif

#ifndef CONFIG_USB_DWC2_TX2_FIFO_SIZE
#define CONFIG_USB_DWC2_TX2_FIFO_SIZE (128)
#endif

#ifndef CONFIG_USB_DWC2_TX3_FIFO_SIZE
#define CONFIG_USB_DWC2_TX3_FIFO_SIZE (128)
#endif

#ifndef CONFIG_USB_DWC2_TX4_FIFO_SIZE
#define CONFIG_USB_DWC2_TX4_FIFO_SIZE (128)
#endif

#ifndef CONFIG_USB_DWC2_TX5_FIFO_SIZE
#define CONFIG_USB_DWC2_TX5_FIFO_SIZE (128)
#endif


#ifndef USB_NUM_BIDIR_ENDPOINTS
#define USB_NUM_BIDIR_ENDPOINTS 4 /* define with minimum value*/
#endif

#else
#define USB_RAM_SIZE 4096 /* define with minimum value*/

/*FIFO sizes in bytes (total available memory for FIFOs is 4KB )*/
#ifndef CONFIG_USB_DWC2_RX_FIFO_SIZE
#define CONFIG_USB_DWC2_RX_FIFO_SIZE (4096)
#endif

#ifndef CONFIG_USB_DWC2_TX0_FIFO_SIZE
#define CONFIG_USB_DWC2_TX0_FIFO_SIZE (256)
#endif

#ifndef CONFIG_USB_DWC2_TX1_FIFO_SIZE
#define CONFIG_USB_DWC2_TX1_FIFO_SIZE (64)
#endif

#ifndef CONFIG_USB_DWC2_TX2_FIFO_SIZE
#define CONFIG_USB_DWC2_TX2_FIFO_SIZE (1024)
#endif

#ifndef CONFIG_USB_DWC2_TX3_FIFO_SIZE
#define CONFIG_USB_DWC2_TX3_FIFO_SIZE (64)
#endif

#ifndef CONFIG_USB_DWC2_TX4_FIFO_SIZE
#define CONFIG_USB_DWC2_TX4_FIFO_SIZE (64)
#endif

#ifndef CONFIG_USB_DWC2_TX5_FIFO_SIZE
#define CONFIG_USB_DWC2_TX5_FIFO_SIZE (1024)
#endif

#ifndef CONFIG_USB_DWC2_TX6_FIFO_SIZE
#define CONFIG_USB_DWC2_TX6_FIFO_SIZE (64)
#endif

#ifndef CONFIG_USB_DWC2_TX7_FIFO_SIZE
#define CONFIG_USB_DWC2_TX7_FIFO_SIZE (64)
#endif

#ifndef CONFIG_USB_DWC2_TX8_FIFO_SIZE
#define CONFIG_USB_DWC2_TX8_FIFO_SIZE (512)
#endif

#ifndef CONFIG_USB_DWC2_TX9_FIFO_SIZE
#define CONFIG_USB_DWC2_TX9_FIFO_SIZE (64)
#endif


#ifndef CONFIG_USB_DWC2_TX10_FIFO_SIZE
#define CONFIG_USB_DWC2_TX10_FIFO_SIZE (64)
#endif

#ifndef CONFIG_USB_DWC2_TX11_FIFO_SIZE
#define CONFIG_USB_DWC2_TX11_FIFO_SIZE (512)
#endif

#ifndef CONFIG_USB_DWC2_TX12_FIFO_SIZE
#define CONFIG_USB_DWC2_TX12_FIFO_SIZE (64)
#endif

#ifndef CONFIG_USB_DWC2_TX13_FIFO_SIZE
#define CONFIG_USB_DWC2_TX13_FIFO_SIZE (64)
#endif

#ifndef CONFIG_USB_DWC2_TX14_FIFO_SIZE
#define CONFIG_USB_DWC2_TX14_FIFO_SIZE (64)
#endif

#ifndef CONFIG_USB_DWC2_TX15_FIFO_SIZE
#define CONFIG_USB_DWC2_TX15_FIFO_SIZE (64)
#endif


#ifndef USB_NUM_BIDIR_ENDPOINTS
#define USB_NUM_BIDIR_ENDPOINTS 16 /* define with minimum value*/
#endif


#endif // #if CONFIG_USB_DWC2_PORT == FS_PORT



/**
 * USB Debug define
 */

#define USB_DBG_NONE     0
#define USB_DBG_ERROR    1
#define USB_DBG_WARNING  2
#define USB_DBG_INFO     3
#define USB_DBG_LOG      4

#define CONFIG_USB_DBG_LEVEL USB_DBG_NONE
#if (CONFIG_USB_DBG_LEVEL >= USB_DBG_LOG)
#define USB_LOG_DBG(fmt, ...) io_dbg_log_line("D", fmt, ##__VA_ARGS__)
#else
#define USB_LOG_DBG(...)  {}
#endif

#if (CONFIG_USB_DBG_LEVEL >= USB_DBG_INFO)
#define USB_LOG_INFO(fmt, ...) io_dbg_log_line("I", fmt, ##__VA_ARGS__)
#else
#define USB_LOG_INFO(...) {}
#endif

#if (CONFIG_USB_DBG_LEVEL >= USB_DBG_WARNING)
#define USB_LOG_WRN(fmt, ...) io_dbg_log_line("W", fmt, ##__VA_ARGS__)
#else
#define USB_LOG_WRN(...) {}
#endif

#if (CONFIG_USB_DBG_LEVEL >= USB_DBG_ERROR)
#define USB_LOG_ERR(fmt, ...) io_dbg_log_line("E", fmt, ##__VA_ARGS__)
#else
#define USB_LOG_ERR(...) {}
#endif

#define USB_LOG_RAW(...) CONFIG_IO_PRINTF(__VA_ARGS__)

#endif  //__DW_USB_HW_H_
