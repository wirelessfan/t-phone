/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : sdio_hal.h
Description : SDIO hardware abstraction interfaces.
History:
***************************************************************************/

/******************************************************************************
* Copyright (C) 2013 - 2022 Xilinx, Inc.  All rights reserved.
* Copyright (c) 2022 - 2023 Advanced Micro Devices, Inc. All Rights Reserved.
* SPDX-License-Identifier: MIT
******************************************************************************/

/*****************************************************************************/
/**
*
* @file sdio_hal.h
* @addtogroup sdio Overview
* @{
* @details
*
* This section explains the implementation of the SdioDrvIns driver.
* See sdio_hal.h for a detailed description of the device and driver.
*
* This driver is used initialize read from and write to the SD card.
* Features such as switching bus width to 4-bit and switching to high speed,
* changing clock frequency, block size etc. are supported.
* SD 2.0 uses 1/4 bus width and speeds of 25/50KHz. Initialization, however
* is done using 1-bit bus width and 400KHz clock frequency.
* SD commands are classified as broadcast and addressed. Commands can be
* those with response only (using only command line) or
* response + data (using command and data lines).
* Only one command can be sent at a time. During a data transfer however,
* when dsta lines are in use, certain commands (which use only the command
* line) can be sent, most often to obtain status.
* This driver does not support multi card slots at present.
*
* <b>Initialization & Configuration</b>
*
* This includes initialization on the host controller side to select
* clock frequency, bus power and default transfer related parameters.
* The default voltage is 3.3V.
* On the SD card side, the initialization and identification state diagram is
* implemented. This resets the card, gives it a unique address/ID and
* identifies key card related specifications.
*
* <b>Data transfer</b>
*
* The SD card is put in transfer state to read from or write to it.
* The default block size is 512 bytes and if supported,
* default bus width is 4-bit and bus speed is High speed.
* The read and write functions are implemented in polled mode using ADMA2.
*
* At any point, when key parameters such as block size or
* clock/speed or bus width are modified, this driver takes care of
* maintaining the same selection on host and card.
* All error bits in host controller are monitored by the driver and in the
* event one of them is set, driver will clear the interrupt status and
* communicate failure to the upper layer.
*
* <b>File system use</b>
*
* This driver can be used with xilffs library to read and write files to SD.
* (Please refer to procedure in diskio.c). The file system read/write example
* in polled mode can used for reference.
*
* There is no example for using SD driver without file system at present.
* However, the driver can be used without the file system. The glue layer
* in filesystem can be used as reference for the same. The block count
* passed to the read/write function in one call is limited by the ADMA2
* descriptor table and hence care will have to be taken to call read/write
* API's in a loop for large file sizes.
*
* Interrupt mode is not supported because it offers no improvement when used
* with file system.
*
* <b>eMMC support</b>
*
* SD driver supports SD and eMMC based on the "enable MMC" parameter in SDK.
* The features of eMMC supported by the driver will depend on those supported
* by the host controller. The current driver supports read/write on eMMC card
* using 4-bit and high speed mode currently.
*
* Features not supported include - card write protect, password setting,
* lock/unlock, interrupts, SDMA mode, programmed I/O mode and
* 64-bit addressed ADMA2, erase/pre-erase commands.
*

*
******************************************************************************/


#ifndef SDIO_HAL_H_
#define SDIO_HAL_H_

#ifdef __cplusplus
extern "C" {
#endif

#ifndef INLINE
#define INLINE inline 
#endif

#define TRUE 1
#define FALSE 0

#include "arm_cache.h"
#include "basic_state.h"
#include "armv7_system.h"
#include "sdio_reg.h"
#include <string.h>

/************************** Constant Definitions *****************************/
#define SDIO_SUCCESS XST_SUCCESS
#define SDIO_FAILURE XST_FAILURE

#define SDIO_CT_ERROR	0x2L	/**< Command timeout flag */
#define MAX_TUNING_COUNT	128U		/**< Maximum Tuning count */
#define MAX_TIMEOUT		0x1FFFFFFFU		/**< Maximum Timeout */
#define SDIO_CMD8_VOL_PATTERN	0x1AAU		/**< CMD8 voltage pattern */
#define SDIO_RESPOCR_READY	0x80000000U	/**< Ready response */
#define SDIO_ACMD41_HCS	0x40000000U	/**< High Capacity Support */
#define SDIO_ACMD41_3V3	0x00300000U	/**< 3.3 voltage support */
#define SDIO_CMD1_HIGH_VOL	0x00FF8000U	/**< CMD1 for High voltage */
#define SDIO_CMD1_DUAL_VOL	0x00FF8010U	/**< CMD1 for Dual voltage */
#define HIGH_SPEED_SUPPORT	0x2U		/**< High Speed support */
#define UHS_SDR12_SUPPORT	0x1U		/**< SDR12 support */
#define UHS_SDR25_SUPPORT	0x2U		/**< SDR25 support */
#define UHS_SDR50_SUPPORT	0x4U		/**< SDR50 support */
#define UHS_SDR104_SUPPORT	0x8U		/**< SDR104 support */
#define UHS_DDR50_SUPPORT	0x10U		/**< DDR50 support */
#define WIDTH_4_BIT_SUPPORT	0x4U		/**< 4-bit width support */



#define SD_CLK_5_MHZ        5000000U

#define SD_CLK_10_MHZ       10000000U

#define SD_CLK_12P5_MHZ     12500000U
#define SD_CLK_15_MHZ		15000000U	/**< 15MHz clock */

#define SD_CLK_19_MHZ		19000000U	/**< 19MHz clock */

#define SD_CLK_20_MHZ		20000000U	/**< 20MHz clock */
#define SD_CLK_25_MHZ		25000000U	/**< 25MHz clock */
#define SD_CLK_26_MHZ		26000000U	/**< 26MHz clock */
#define SD_CLK_30_MHZ		30000000U	/**< 30MHz clock */

#define SD_CLK_40_MHZ		40000000U	/**< 40MHz clock */

#define SD_CLK_50_MHZ		50000000U	/**< 50MHz clock */
#define SD_CLK_100_MHZ      100000000U	/**< 100MHz clock */
#define SD_CLK_200_MHZ      200000000U	/**< 200MHz clock */
#define SD_CLK_600_MHZ      600000000U	/**< 600MHz clock */

#define EXT_CSD_DEVICE_TYPE_BYTE	196U	/**< CSD Device Type byte number */
#define EXT_CSD_SEC_COUNT_BYTE1		212U	/**< CSD Sector count byte 1 */
#define EXT_CSD_SEC_COUNT_BYTE2		213U	/**< CSD Sector count byte 2 */
#define EXT_CSD_SEC_COUNT_BYTE3		214U	/**< CSD Sector count byte 3 */
#define EXT_CSD_SEC_COUNT_BYTE4		215U	/**< CSD Sector count byte 4 */
#define EXT_CSD_DEVICE_TYPE_HIGH_SPEED			0x2U	/**< CSD Device type HS */
#define EXT_CSD_DEVICE_TYPE_DDR_1V8_HIGH_SPEED	0x4U	/**< CSD Dev type DDR 1.8v speed */
#define EXT_CSD_DEVICE_TYPE_DDR_1V2_HIGH_SPEED	0x8U	/**< CSD Dev type DDR 1.2v speed */
#define EXT_CSD_DEVICE_TYPE_SDR_1V8_HS200		0x10U	/**< CSD SDR 1.8v HS200 */
#define EXT_CSD_DEVICE_TYPE_SDR_1V2_HS200		0x20U	/**< CSD SDR 1.2v HS200 */
#define EXT_CSD_DEVICE_TYPE_DDR_1V8_HS400		0x40U	/**< CSD SDR 1.8v HS400 */
#define EXT_CSD_DEVICE_TYPE_DDR_1V2_HS400		0x80U	/**< CSD SDR 1.2v HS400 */
#define CSD_SPEC_VER_3		0x3U		/**< CSD card spec ver 3 */
#define SCR_SPEC_VER_3		0x80U		/**< SCR spec ver 3 */
#define ADDRESS_BEYOND_32BIT	0x100000000U	/**< Macro used for beyond 32-bit addr */


#define SDIO_COMPONENT_IS_READY     0x11111111U  /**< In device drivers, This macro will be
                                                 assigend to "IsReady" member of driver
												 instance to indicate that driver
												 instance is initialized and ready to use. */

#define SDIO_DEVICE_IS_STARTED           5L
#define SDIO_DEVICE_BUSY                 21L	/*!< Device is busy */
#define SDIO_ERR_NO_CARD                 22L	/*!< 总线上无设备响应（CMD1/CMD5/CMD55 全部超时） */
/* Definitions for driver SDIO */
#define U560_SDIO_NUM_INSTANCES 2

#define U560_SYS_CTRL_BASEADDR 0x62011000

/* Definitions for peripheral SDIO_0 */
#define U560_SDIO_0_DEVICE_ID 0
#define U560_SDIO_0_BASEADDR U560_SDIO_0_BASE
#define U560_SDIO_0_HIGHADDR 0xFF17FFFF

#define U560_SDIO_CCLK_LOW_BASE_HZ 20000000


//=============================================================================
// SoC平台相关的硬件定义 (PLATFORM-SPECIFIC DEFINITIONS)
//=============================================================================

// FREQ_SEL 寄存器是8位的，最大值为255
#define MAX_FREQ_SEL_DIVISOR 255

#define U560_SDIO_0_HAS_CD 0
#define U560_SDIO_0_HAS_WP 0
#define U560_SDIO_0_BUS_WIDTH 4
#define U560_SDIO_0_MIO_BANK 1
#define U560_SDIO_0_HAS_EMIO 0
#define U560_SDIO_0_IS_CACHE_COHERENT 0
#define U560_SDIO_0_SLOT_TYPE 3
#define U560_SDIO_0_CLK_50_SDR_ITAP_DLY 0x15
#define U560_SDIO_0_CLK_50_SDR_OTAP_DLY  0x5
#define U560_SDIO_0_CLK_50_DDR_ITAP_DLY  0x3D
#define U560_SDIO_0_CLK_50_DDR_OTAP_DLY 0x4
#define U560_SDIO_0_CLK_100_SDR_OTAP_DLY 0x3
#define U560_SDIO_0_CLK_200_SDR_OTAP_DLY  0x3

#define U560_SDIO_0_REF_CLK 0xff

#define U560_SDIO_0_BASE 0x62011000
#define U560_SDIO_1_BASE 0x62012000

#define AON_LPPMU_AON_TOP_CTRL0_ADDR                  0x60100470

/* Definitions for peripheral SDIO_1 */
#define U560_SDIO_1_DEVICE_ID 1
#define U560_SDIO_1_BASEADDR U560_SDIO_1_BASE
#define U560_SDIO_1_HIGHADDR 0xFF17FFFF

#define U560_SDIO_1_HAS_CD 0
#define U560_SDIO_1_HAS_WP 0
#define U560_SDIO_1_BUS_WIDTH 4
#define U560_SDIO_1_MIO_BANK 1
#define U560_SDIO_1_HAS_EMIO 0
#define U560_SDIO_1_IS_CACHE_COHERENT 0
#define U560_SDIO_1_SLOT_TYPE 3
#define U560_SDIO_1_CLK_50_SDR_ITAP_DLY 0x15
#define U560_SDIO_1_CLK_50_SDR_OTAP_DLY  0x5
#define U560_SDIO_1_CLK_50_DDR_ITAP_DLY  0x3D
#define U560_SDIO_1_CLK_50_DDR_OTAP_DLY 0x4
#define U560_SDIO_1_CLK_100_SDR_OTAP_DLY 0x3
#define U560_SDIO_1_CLK_200_SDR_OTAP_DLY  0x3

#define U560_SDIO_1_REF_CLK 0xff


/** @name Block size mask for 512 bytes
 *
 * Block size mask for 512 bytes - This is the default block size.
 * @{
 */

#define SDIO_BLK_SIZE_512_MASK	0x200U	/**< Blk Size 512 */

/** @} */

/**************************** Type Definitions *******************************/

/**
 * This typedef contains configuration information for the device.
 */
typedef struct {
	uint16_t DeviceId;			/**< Unique ID  of device */
	uint32_t BaseAddress;		/**< Base address of the device */
	uint32_t InputClockHz;		/**< Input clock frequency */
	uint32_t CardDetect;			/**< Card Detect */
	uint32_t WriteProtect;			/**< Write Protect */
	uint32_t BusWidth;			/**< Bus Width */
	uint32_t BankNumber;			/**< MIO Bank selection for SD */
	uint32_t HasEMIO;			/**< If SD is connected to EMIO */
	uint8_t SlotType;			/**< Slot type */
	uint8_t IsCacheCoherent; 		/**< If SD is Cache Coherent or not */
#if defined  (XCLOCKING)
	uint32_t RefClk;			/**< Input clocks */
#endif
	uint32_t ITapDly_SDR_Clk50;	/**< Input Tap delay for HSD/SDR25 modes */
	uint32_t OTapDly_SDR_Clk50;	/**< Output Tap delay for HSD/SDR25 modes */
	uint32_t ITapDly_DDR_Clk50;	/**< Input Tap delay for DDR50 modes */
	uint32_t OTapDly_DDR_Clk50;	/**< Output Tap delay for DDR50 modes */
	uint32_t OTapDly_SDR_Clk100;	/**< Input Tap delay for SDR50 modes */
	uint32_t OTapDly_SDR_Clk200;	/**< Input Tap delay for SDR104/HS200 modes */
} Sd_Dev_Config;

/**
 * ADMA2 32-Bit descriptor table
 */
typedef struct {
	uint16_t Attribute;		/**< Attributes of descriptor */
	uint16_t Length;		/**< Length of current dma transfer */
	uint32_t Address;		/**< Address of current dma transfer */
#ifdef __ICCARM__
#pragma data_alignment = 32
} Sdio_Drv_Adma2Descriptor32;
#else
}  __attribute__((__packed__))Sdio_Drv_Adma2Descriptor32;
#endif

/**
 * ADMA2 64-Bit descriptor table
 */
typedef struct {
	uint16_t Attribute;		/**< Attributes of descriptor */
	uint16_t Length;		/**< Length of current dma transfer */
	uint64_t Address;		/**< Address of current dma transfer */
#ifdef __ICCARM__
#pragma data_alignment = 32
} Sdio_Drv_Adma2Descriptor64;
#else
}  __attribute__((__packed__))Sdio_Drv_Adma2Descriptor64;
#endif

#define SDIO_ADMA_DESC_TABLE_COUNT 136U

/**
 * The SdioDrvIns driver instance data. The user is required to allocate a
 * variable of this type for every SD device in the system. A pointer
 * to a variable of this type is then passed to the driver API functions.
 */
typedef struct {
	Sd_Dev_Config Config;	/**< Configuration structure */
	uint32_t IsReady;		/**< Device is initialized and ready */
	uint32_t Host_Caps;		/**< Capabilities of host controller */
	uint32_t Host_CapsExt;	/**< Extended Capabilities */
	uint32_t HCS;		/**< High capacity support in card */
	uint8_t  CardType;		/**< Type of card - SD/MMC/eMMC */
	uint8_t  Card_Version;	/**< Card version */
	uint8_t  HC_Version;		/**< Host controller version */
	uint8_t  BusWidth;		/**< Current operating bus width */
	uint32_t BusSpeed;		/**< Current operating bus speed */
	uint8_t  Switch1v8;		/**< 1.8V Switch support */
	uint32_t CardID[4];		/**< Card ID Register */
	uint32_t RelCardAddr;	/**< Relative Card Address */
	uint32_t CardSpecData[4];	/**< Card Specific Data Register */
	uint32_t SectorCount;		/**< Sector Count */
	uint32_t SdCardConfig;	/**< Sd Card Configuration Register */
	uint32_t Mode;			/**< Bus Speed Mode */
	uint32_t OTapDelay;		/**< Output Tap Delay */
	uint32_t ITapDelay;		/**< Input Tap Delay */
	uint64_t Dma64BitAddr;	/**< 64 Bit DMA Address */
	uint16_t TransferMode;	/**< Transfer Mode */
	uint32_t SlcrBaseAddr;	/**< SLCR base address*/
	uint8_t  IsBusy;			/**< Busy Flag*/
	uint32_t BlkSize;		/**< Block Size*/
	uint8_t  IsTuningDone;	/**< Flag to indicate HS200 tuning complete */
	uint8_t  logMask;
	uint8_t  expectMhz;
	uint8_t  current_ph_code;
	uint8_t  max_ph_code;
	Sdio_Drv_Adma2Descriptor32 *Adma2_DescrTbl32;
	Sdio_Drv_Adma2Descriptor64 *Adma2_DescrTbl64;
} SdioDrvIns;

/***************** Macros (Inline Functions) Definitions *********************/
/**
 * @name SD High Speed mode configuration options
 * @{
 */
/**
 * User configuration option to enable or disable SD HS mode.
 * By default SD HS mode is disabled for Versal and enabled for
 * other platforms.
 */

#define SD_HS_MODE_ENABLE	1

#ifndef SD_UHS_MODE_ENABLE
#define SD_UHS_MODE_ENABLE     1
#endif

#ifndef SD_UHS_FORCE_SDR25
#define SD_UHS_FORCE_SDR25     1
#endif

#ifndef SD_UHS_SDR50_SKIP_TUNING
#define SD_UHS_SDR50_SKIP_TUNING     0
#endif

#define SD_SW_TUNING_ENABLE	0


/************************** Function Prototypes ******************************/
Sd_Dev_Config *SdioDev_LookupConfig(uint16_t DeviceId);
int32_t Sd_Dev_CfgInitialize(SdioDrvIns *InstancePtr, Sd_Dev_Config *ConfigPtr,
				uint32_t EffectiveAddr);
int32_t Sd_Dev_CardInitialize(SdioDrvIns *InstancePtr);
int32_t Sd_Dev_ReadPolled(SdioDrvIns *InstancePtr, uint32_t Arg, uint32_t BlkCnt, uint8_t *Buff);
int32_t Sd_Dev_WritePolled(SdioDrvIns *InstancePtr, uint32_t Arg, uint32_t BlkCnt, const uint8_t *Buff);
int32_t Sd_Dev_SdioRWByte(SdioDrvIns *InstancePtr, uint8_t Write, uint8_t FnNum,
				uint32_t RegAddr, uint8_t InByte, uint8_t *OutByte);
int32_t Sd_Dev_SdioRWBlock(SdioDrvIns *InstancePtr, uint8_t Write, uint8_t FnNum,
				uint32_t RegAddr, uint8_t AddrAutoIncreate, uint32_t BlkCnt, uint8_t *Buff);
int32_t Sd_Dev_Idle(SdioDrvIns *InstancePtr);

int32_t Sd_Dev_Change_BusSpeed(SdioDrvIns *InstancePtr);
int32_t Sd_Dev_Change_ClkFreq(SdioDrvIns *InstancePtr, uint32_t SelFreq);
int32_t Sd_Dev_Pullup(SdioDrvIns *InstancePtr);
int32_t Sd_Dev_Get_BusWidth(SdioDrvIns *InstancePtr, uint8_t *ReadBuff);
int32_t Sd_Dev_Change_BusWidth(SdioDrvIns *InstancePtr);
int32_t Sd_Dev_Get_BusSpeed(SdioDrvIns *InstancePtr, uint8_t *ReadBuff);
int32_t Sd_Dev_Get_Mmc_ExtCsd(SdioDrvIns *InstancePtr, uint8_t *ReadBuff);
int32_t Sd_Dev_Set_Mmc_ExtCsd(SdioDrvIns *InstancePtr, uint32_t Arg);
int32_t Sd_Dev_SetBlkSize(SdioDrvIns *InstancePtr, uint16_t BlkSize);
int32_t Sd_Dev_Get_Status(SdioDrvIns *InstancePtr, uint8_t *SdStatReg);
int32_t Sd_Dev_Select_Card(SdioDrvIns *InstancePtr);
int32_t Sd_Dev_StartReadTransfer(SdioDrvIns *InstancePtr, uint32_t Arg, uint32_t BlkCnt, uint8_t *Buff);
int32_t Sd_Dev_CheckReadTransfer(SdioDrvIns *InstancePtr);
int32_t Sd_Dev_StartWriteTransfer(SdioDrvIns *InstancePtr, uint32_t Arg, uint32_t BlkCnt, uint8_t *Buff);
int32_t Sd_Dev_CheckWriteTransfer(SdioDrvIns *InstancePtr);
int32_t Sd_Dev_Erase(SdioDrvIns *InstancePtr, uint32_t StartAddr, uint32_t EndAddr);

#ifdef __cplusplus
}
#endif

#endif /* SDIO_HAL_H_ */
