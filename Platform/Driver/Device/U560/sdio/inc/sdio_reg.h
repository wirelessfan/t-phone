/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : sdio_reg.h
Description : SDIO controller register definitions and accessors.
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
* @file sdio_reg.h
* @addtogroup sdio Overview
* @{{
*
* The sdio_reg.h header file contains the identifiers and basic HW access driver
* functions (or  macros) that can be used to access the device. Other driver
* functions are defined in sdio_hal.h.
*
* ----- ---    -------- -----------------------------------------------

******************************************************************************/

/** @cond INTERNAL */
#ifndef SD_HW_H_
#define SD_HW_H_

#ifdef __cplusplus
extern "C" {
#endif

/***************************** Include Files *********************************/

#include "basic_types.h"
#include "basic_io.h"

/************************** Constant Definitions *****************************/

/** @name Register Map
 *
 * Register offsets from the base address of an SD device.
 * @{
 */

#define SDIO_SDMA_SYS_ADDR_OFFSET	0x00U	/**< SDMA System Address Register */
#define SDIO_SDMA_SYS_ADDR_LO_OFFSET	SDIO_SDMA_SYS_ADDR_OFFSET
						/**< SDMA System Address
							Low Register */
#define SDIO_ARGMT2_LO_OFFSET		0x00U	/**< Argument2 Low Register */
#define SDIO_SDMA_SYS_ADDR_HI_OFFSET	0x02U	/**< SDMA System Address High Register */
#define SDIO_ARGMT2_HI_OFFSET		0x02U	/**< Argument2 High Register */

#define SDIO_BLK_SIZE_OFFSET		0x04U	/**< Block Size Register */
#define SDIO_BLK_CNT_OFFSET		0x06U	/**< Block Count Register */
#define SDIO_ARGMT_OFFSET		0x08U	/**< Argument Register */
#define SDIO_ARGMT1_LO_OFFSET		SDIO_ARGMT_OFFSET
						/**< Argument1 Register */
#define SDIO_ARGMT1_HI_OFFSET		0x0AU	/**< Argument1 Register */

#define SDIO_XFER_MODE_OFFSET		0x0CU	/**< Transfer Mode Register */
#define SDIO_CMD_OFFSET		0x0EU	/**< Command Register */
#define SDIO_RESP0_OFFSET		0x10U	/**< Response0 Register */
#define SDIO_RESP1_OFFSET		0x14U	/**< Response1 Register */
#define SDIO_RESP2_OFFSET		0x18U	/**< Response2 Register */
#define SDIO_RESP3_OFFSET		0x1CU	/**< Response3 Register */
#define SDIO_BUF_DAT_PORT_OFFSET	0x20U	/**< Buffer Data Port */
#define SDIO_PRES_STATE_OFFSET		0x24U	/**< Present State */
#define SDIO_HOST_CTRL1_OFFSET		0x28U	/**< Host Control 1 */
#define SDIO_POWER_CTRL_OFFSET		0x29U	/**< Power Control */
#define SDIO_BLK_GAP_CTRL_OFFSET	0x2AU	/**< Block Gap Control */
#define SDIO_WAKE_UP_CTRL_OFFSET	0x2BU	/**< Wake Up Control */
#define SDIO_CLK_CTRL_OFFSET		0x2CU	/**< Clock Control */
#define SDIO_TIMEOUT_CTRL_OFFSET	0x2EU	/**< Timeout Control */
#define SDIO_SW_RST_OFFSET		0x2FU	/**< Software Reset */
#define SDIO_NORM_INTR_STS_OFFSET 	0x30U	/**< Normal Interrupt	Status Register */
#define SDIO_ERR_INTR_STS_OFFSET 	0x32U	/**< Error Interrupt	Status Register */
#define SDIO_NORM_INTR_STS_EN_OFFSET	0x34U	/**< Normal Interrupt	Status Enable Register */
#define SDIO_ERR_INTR_STS_EN_OFFSET	0x36U	/**< Error Interrupt	Status Enable Register */
#define SDIO_NORM_INTR_SIG_EN_OFFSET	0x38U	/**< Normal Interrupt	Signal Enable Register */
#define SDIO_ERR_INTR_SIG_EN_OFFSET	0x3AU	/**< Error Interrupt	Signal Enable Register */

#define SDIO_AUTO_CMD12_ERR_STS_OFFSET	0x3CU	/**< Auto CMD12 Error Status	Register */
#define SDIO_HOST_CTRL2_OFFSET		0x3EU	/**< Host Control2 Register */
#define SDIO_CAPS_OFFSET 		0x40U	/**< Capabilities Register */
#define SDIO_CAPS_EXT_OFFSET 		0x44U	/**< Capabilities Extended */
#define SDIO_MAX_CURR_CAPS_OFFSET	0x48U	/**< Maximum Current	Capabilities Register */
#define SDIO_MAX_CURR_CAPS_EXT_OFFSET	0x4CU	/**< Maximum Current	Capabilities Ext Register */
#define SDIO_FE_ERR_INT_STS_OFFSET	0x52U	/**< Force Event for	Error Interrupt Status */
#define SDIO_FE_AUTO_CMD12_EIS_OFFSET	0x50U	/**< Auto CM12 Error Interrupt	Status Register */
#define SDIO_ADMA_ERR_STS_OFFSET	0x54U	/**< ADMA Error Status	Register */
#define SDIO_ADMA_SAR_OFFSET		0x58U	/**< ADMA System Address	Register */
#define SDIO_ADMA_SAR_EXT_OFFSET	0x5CU	/**< ADMA System Address	Extended Register */
#define SDIO_PRE_VAL_1_OFFSET		0x60U	/**< Preset Value Register */
#define SDIO_PRE_VAL_2_OFFSET		0x64U	/**< Preset Value Register */
#define SDIO_PRE_VAL_3_OFFSET		0x68U	/**< Preset Value Register */
#define SDIO_PRE_VAL_4_OFFSET		0x6CU	/**< Preset Value Register */
#define SDIO_BOOT_TOUT_CTRL_OFFSET	0x70U	/**< Boot timeout control	register */
/* offset 6e fpr Preset_DDR50_R not defined*/
/*all the register for the UHS_II not defined*/
/*from dw mshc spec Ver1.90a, the offset 0xE0 is not for the shared bus ctrl*/
#define SDIO_SHARED_BUS_CTRL_OFFSET	0xE0U	/**< Shared Bus Control	Register */
#define SDIO_BURST_CTRL_OFFSET	    0x510U
#define SDIO_AT_CTRL_R_OFFSET	    0x540U
#define SDIO_AT_START_R_OFFSET	    0x544U
#define SDIO_SLOT_INTR_STS_OFFSET	0xFCU	/**< Slot Interrupt Status	Register */
#define SDIO_HOST_CTRL_VER_OFFSET	0xFEU	/**< Host Controller Version	Register */

/** @} */

/** @name Control Register - Host control, Power control,
 * 			Block Gap control and Wakeup control
 *
 * This register contains bits for various configuration options of
 * the SD host controller. Read/Write apart from the reserved bits.
 * @{
 */

#define SDIO_HC_LED_MASK		0x00000001U /**< LED Control */
#define SDIO_HC_WIDTH_MASK		0x00000002U /**< Bus width */
#define SDIO_HC_BUS_WIDTH_4		0x00000002U
#define SDIO_HC_SPEED_MASK		0x00000004U /**< High Speed */
#define SDIO_HC_DMA_MASK		0x00000018U /**< DMA Mode Select */
#define SDIO_HC_DMA_SDMA_MASK		0x00000000U /**< SDMA Mode */
#define SDIO_HC_DMA_ADMA1_MASK		0x00000008U /**< ADMA1 Mode */
#define SDIO_HC_DMA_ADMA2_32_MASK	0x00000010U /**< ADMA2 Mode - 32 bit */
#define SDIO_HC_DMA_ADMA2_64_MASK	0x00000018U /**< ADMA2 Mode - 64 bit */
#define SDIO_HC_EXT_BUS_WIDTH		0x00000020U /**< Bus width - 8 bit */
#define SDIO_HC_CARD_DET_TL_MASK	0x00000040U /**< Card Detect Tst Lvl */
#define SDIO_HC_CARD_DET_SD_MASK	0x00000080U /**< Card Detect Sig Det */

#define SDIO_PC_BUS_PWR_MASK		0x00000001U /**< Bus Power Control */
#define SDIO_PC_BUS_VSEL_MASK		0x0000000EU /**< Bus Voltage Select */
#define SDIO_PC_BUS_VSEL_3V3_MASK	0x0000000EU /**< Bus Voltage 3.3V */
#define SDIO_PC_BUS_VSEL_3V0_MASK	0x0000000CU /**< Bus Voltage 3.0V */
#define SDIO_PC_BUS_VSEL_1V8_MASK	0x0000000AU /**< Bus Voltage 1.8V */
#define SDIO_PC_EMMC_HW_RST_MASK	0x00000010U /**< HW reset for eMMC */

#define SDIO_BGC_STP_REQ_MASK		0x00000001U /**< Block Gap Stop Req */
#define SDIO_BGC_CNT_REQ_MASK		0x00000002U /**< Block Gap Cont Req */
#define SDIO_BGC_RWC_MASK		0x00000004U /**< Block Gap Rd Wait */
#define SDIO_BGC_INTR_MASK		0x00000008U /**< Block Gap Intr */
#define SDIO_BGC_SPI_MODE_MASK		0x00000010U /**< Block Gap SPI Mode */
#define SDIO_BGC_BOOT_EN_MASK		0x00000020U /**< Block Gap Boot Enb */
#define SDIO_BGC_ALT_BOOT_EN_MASK	0x00000040U /**< Block Gap Alt BootEn */
#define SDIO_BGC_BOOT_ACK_MASK		0x00000080U /**< Block Gap Boot Ack */

#define SDIO_WC_WUP_ON_INTR_MASK	0x00000001U /**< Wakeup Card Intr */
#define SDIO_WC_WUP_ON_INSRT_MASK	0x00000002U /**< Wakeup Card Insert */
#define SDIO_WC_WUP_ON_REM_MASK	0x00000004U /**< Wakeup Card Removal */

/** @} */

/** @name Control Register - Clock control, Timeout control & Software reset
 *
 * This register contains bits for configuration options of clock, timeout and
 * software reset.
 * Read/Write except for Inter_Clock_Stable bit (read only) and reserved bits.
 * @{
 */

#define SDIO_CC_INT_CLK_EN_MASK		0x00000001U /**< INT clk enable */
#define SDIO_CC_INT_CLK_STABLE_MASK	0x00000002U	    /**< INT clk stable */
#define SDIO_CC_SD_CLK_EN_MASK			0x00000004U /**< SD clk enable */
#define SDIO_CC_SD_CLK_GEN_SEL_MASK		0x00000020U /**< SD clk gen selection */
#define SDIO_CC_SDCLK_FREQ_SEL_EXT_MASK	0x00000003U /**< SD clk freq sel upper */
#define SDIO_CC_SDCLK_FREQ_SEL_MASK		0x000000FFU /**< SD clk freq sel */
#define SDIO_CC_SDCLK_FREQ_D256_MASK		0x00008000U /**< Divider 256 */
#define SDIO_CC_SDCLK_FREQ_D128_MASK		0x00004000U /**< Divider 128 */
#define SDIO_CC_SDCLK_FREQ_D64_MASK		0x00002000U /**< Divider 64 */
#define SDIO_CC_SDCLK_FREQ_D32_MASK		0x00001000U /**< Divider 32 */
#define SDIO_CC_SDCLK_FREQ_D16_MASK		0x00000800U /**< Divider 16 */
#define SDIO_CC_SDCLK_FREQ_D8_MASK		0x00000400U /**< Divider 8 */
#define SDIO_CC_SDCLK_FREQ_D4_MASK		0x00000200U /**< Divider 4 */
#define SDIO_CC_SDCLK_FREQ_D2_MASK		0x00000100U /**< Divider 2 */
#define SDIO_CC_SDCLK_FREQ_BASE_MASK	0x00000000U	/**< Base clock */
#define SDIO_CC_MAX_DIV_CNT			256U	/**< Max divider count */
#define SDIO_CC_EXT_MAX_DIV_CNT		2046U	/**< Max extended divider count */
#define SDIO_CC_EXT_DIV_SHIFT			6U	/**< Ext divider shift */

#define SDIO_TC_CNTR_VAL_MASK			0x0000000FU /**< Data timeout counter */

#define SDIO_SWRST_ALL_MASK			0x00000001U /**< Software Reset All */
#define SDIO_SWRST_CMD_LINE_MASK		0x00000002U /**< Software reset for CMD line */
#define SDIO_SWRST_DAT_LINE_MASK		0x00000004U /**< Software reset for DAT line */

#define SDIO_CC_MAX_NUM_OF_DIV		9U	/**< Max number of Clock dividers */
#define SDIO_CC_DIV_SHIFT		8U	/**< Clock Divider shift */

/** @} */

/** @name SD Interrupt Registers
 *
 * <b> Normal and Error Interrupt Status Register </b>
 * This register shows the normal and error interrupt status.
 * Status enable register affects reads of this register.
 * If Signal enable register is set and the corresponding status bit is set,
 * interrupt is generated.
 * Write to clear except
 * Error_interrupt and Card_Interrupt bits - Read only
 *
 * <b> Normal and Error Interrupt Status Enable Register </b>
 * Setting this register bits enables Interrupt status.
 * Read/Write except Fixed_to_0 bit (Read only)
 *
 * <b> Normal and Error Interrupt Signal Enable Register </b>
 * This register is used to select which interrupt status is
 * indicated to the Host System as the interrupt.
 * Read/Write except Fixed_to_0 bit (Read only)
 *
 * All three registers have same bit definitions
 * @{
 */

#define SDIO_INTR_CC_MASK		0x00000001U /**< Command Complete */
#define SDIO_INTR_TC_MASK		0x00000002U /**< Transfer Complete */
#define SDIO_INTR_BGE_MASK		0x00000004U /**< Block Gap Event */
#define SDIO_INTR_DMA_MASK		0x00000008U /**< DMA Interrupt */
#define SDIO_INTR_BWR_MASK		0x00000010U /**< Buffer Write Ready */
#define SDIO_INTR_BRR_MASK		0x00000020U /**< Buffer Read Ready */
#define SDIO_INTR_CARD_INSRT_MASK	0x00000040U /**< Card Insert */
#define SDIO_INTR_CARD_REM_MASK	0x00000080U /**< Card Remove */
#define SDIO_INTR_CARD_MASK		0x00000100U /**< Card Interrupt */
#define SDIO_INTR_INT_A_MASK		0x00000200U /**< INT A Interrupt */
#define SDIO_INTR_INT_B_MASK		0x00000400U /**< INT B Interrupt */
#define SDIO_INTR_INT_C_MASK		0x00000800U /**< INT C Interrupt */
#define SDIO_INTR_RE_TUNING_MASK	0x00001000U /**< Re-Tuning Interrupt */
#define SDIO_INTR_BOOT_ACK_RECV_MASK	0x00002000U /**< Boot Ack Recv	Interrupt */
#define SDIO_INTR_BOOT_TERM_MASK	0x00004000U /**< Boot Terminate	Interrupt */
#define SDIO_INTR_ERR_MASK		0x00008000U /**< Error Interrupt */
#define SDIO_NORM_INTR_ALL_MASK	0x0000FFFFU

#define SDIO_INTR_ERR_CT_MASK		0x00000001U /**< Command Timeout Error */
#define SDIO_INTR_ERR_CCRC_MASK	0x00000002U /**< Command CRC Error */
#define SDIO_INTR_ERR_CEB_MASK		0x00000004U /**< Command End Bit	Error */
#define SDIO_INTR_ERR_CI_MASK		0x00000008U /**< Command Index Error */
#define SDIO_INTR_ERR_DT_MASK		0x00000010U /**< Data Timeout Error */
#define SDIO_INTR_ERR_DCRC_MASK	0x00000020U /**< Data CRC Error */
#define SDIO_INTR_ERR_DEB_MASK		0x00000040U /**< Data End Bit Error */
#define SDIO_INTR_ERR_CUR_LMT_MASK	0x00000080U /**< Current Limit Error */
#define SDIO_INTR_ERR_AUTO_CMD12_MASK	0x00000100U /**< Auto CMD12 Error */
#define SDIO_INTR_ERR_ADMA_MASK	0x00000200U /**< ADMA Error */
#define SDIO_INTR_ERR_TR_MASK		0x00001000U /**< Tuning Error */
#define SDIO_INTR_VEND_SPF_ERR_MASK	0x0000E000U /**< Vendor Specific Error */
#define SDIO_ERROR_INTR_ALL_MASK	0x0000F3FFU /**< Mask for error bits */
/** @} */

/** @name Block Size and Block Count Register
 *
 * This register contains the block count for current transfer,
 * block size and SDMA buffer size.
 * Read/Write except for reserved bits.
 * @{
 */

#define SDIO_BLK_SIZE_MASK		0x00000FFFU /**< Transfer Block Size */
#define SDIO_SDMA_BUFF_SIZE_MASK	0x00007000U /**< Host SDMA Buffer Size */
#define SDIO_BLK_SIZE_1024		0x400U
#define SDIO_BLK_SIZE_2048		0x800U
#define SDIO_BLK_CNT_MASK		0x0000FFFFU /**< Block Count for	Current Transfer */

/** @} */

/** @name Transfer Mode and Command Register
 *
 * The Transfer Mode register is used to control the data transfers and
 * Command register is used for command generation
 * Read/Write except for reserved bits.
 * @{
 */

#define SDIO_TM_DMA_EN_MASK		0x00000001U /**< DMA Enable */
#define SDIO_TM_BLK_CNT_EN_MASK	0x00000002U /**< Block Count Enable */
#define SDIO_TM_AUTO_CMD12_EN_MASK	0x00000004U /**< Auto CMD12 Enable */
#define SDIO_TM_DAT_DIR_SEL_MASK	0x00000010U /**< Data Transfer	Direction Select */
#define SDIO_TM_MUL_SIN_BLK_SEL_MASK	0x00000020U /**< Multi/Single	Block Select */

#define SDIO_CMD_RESP_SEL_MASK		0x00000003U /**< Response Type	Select */
#define SDIO_CMD_RESP_NONE_MASK	0x00000000U /**< No Response */
#define SDIO_CMD_RESP_L136_MASK	0x00000001U /**< Response length 138 */
#define SDIO_CMD_RESP_L48_MASK		0x00000002U /**< Response length 48 */
#define SDIO_CMD_RESP_L48_BSY_CHK_MASK	0x00000003U /**< Response length 48 &check busy afte	response */
#define SDIO_CMD_CRC_CHK_EN_MASK	0x00000008U /**< Command CRC Check	Enable */
#define SDIO_CMD_INX_CHK_EN_MASK	0x00000010U /**< Command Index Check	Enable */
#define SDIO_DAT_PRESENT_SEL_MASK	0x00000020U /**< Data Present Select */
#define SDIO_CMD_TYPE_MASK		0x000000C0U /**< Command Type */
#define SDIO_CMD_TYPE_NORM_MASK	0x00000000U /**< CMD Type - Normal */
#define SDIO_CMD_TYPE_SUSPEND_MASK	0x00000040U /**< CMD Type - Suspend */
#define SDIO_CMD_TYPE_RESUME_MASK	0x00000080U /**< CMD Type - Resume */
#define SDIO_CMD_TYPE_ABORT_MASK	0x000000C0U /**< CMD Type - Abort */
#define SDIO_CMD_MASK			0x00003F00U /**< Command Index Mask -Set to CMD0-63,AMCD0-63 */

/** @} */

/** @name Auto CMD Error Status Register
 *
 * This register is read only register which contains
 * information about the error status of Auto CMD 12 and 23.
 * Read Only
 * @{
 */
#define SDIO_AUTO_CMD12_NT_EX_MASK	0x0001U /**< Auto CMD12 Not	executed */
#define SDIO_AUTO_CMD_TOUT_MASK	0x0002U /**< Auto CMD Timeout	Error */
#define SDIO_AUTO_CMD_CRC_MASK		0x0004U /**< Auto CMD CRC Error */
#define SDIO_AUTO_CMD_EB_MASK		0x0008U /**< Auto CMD End Bit	Error */
#define SDIO_AUTO_CMD_IND_MASK		0x0010U /**< Auto CMD Index Error */
#define SDIO_AUTO_CMD_CNI_ERR_MASK	0x0080U /**< Command not issued by	Auto CMD12 Error */
/** @} */

/** @name Host Control2 Register
 *
 * This register contains extended configuration bits.
 * Read Write
 * @{
 */
#define SDIO_HC2_UHS_MODE_MASK		0x0007U /**< UHS Mode select bits */
#define SDIO_HC2_UHS_MODE_SDR12_MASK	0x0000U /**< SDR12 UHS Mode */
#define SDIO_HC2_UHS_MODE_SDR25_MASK	0x0001U /**< SDR25 UHS Mode */
#define SDIO_HC2_UHS_MODE_SDR50_MASK	0x0002U /**< SDR50 UHS Mode */
#define SDIO_HC2_UHS_MODE_SDR104_MASK	0x0003U /**< SDR104 UHS Mode */
#define SDIO_HC2_UHS_MODE_DDR50_MASK	0x0004U /**< DDR50 UHS Mode */
#define SDIO_HC2_HS400_MASK		0x0005U /**< HS400 Mode */
#define SDIO_HC2_1V8_EN_MASK		0x0008U /**< 1.8V Signal Enable */
#define SDIO_HC2_DRV_STR_SEL_MASK	0x0030U /**< Driver Strength	Selection */
#define SDIO_HC2_DRV_STR_B_MASK	0x0000U /**< Driver Strength B */
#define SDIO_HC2_DRV_STR_A_MASK	0x0010U /**< Driver Strength A */
#define SDIO_HC2_DRV_STR_C_MASK	0x0020U /**< Driver Strength C */
#define SDIO_HC2_DRV_STR_D_MASK	0x0030U /**< Driver Strength D */
#define SDIO_HC2_EXEC_TNG_MASK		0x0040U /**< Execute Tuning */
#define SDIO_HC2_SAMP_CLK_SEL_MASK	0x0080U /**< Sampling Clock	Selection */
#define SDIO_HC2_ASYNC_INTR_EN_MASK	0x4000U /**< Asynchronous Interrupt	Enable */
#define SDIO_HC2_PRE_VAL_EN_MASK	0x8000U /**< Preset Value Enable */

/** @} */

/** @name Capabilities Register
 *
 * Capabilities register is a read only register which contains
 * information about the host controller.
 * Sufficient if read once after power on.
 * Read Only
 * @{
 */
#define SDIO_CAP_TOUT_CLK_FREQ_MASK	0x0000003FU /**< Timeout clock freq	select */
#define SDIO_CAP_TOUT_CLK_UNIT_MASK	0x00000080U /**< Timeout clock unit -	MHz/KHz */
#define SDIO_CAP_MAX_BLK_LEN_MASK	0x00030000U /**< Max block length */
#define SDIO_CAP_MAX_BLK_LEN_512B_MASK	0x00000000U /**< Max block 512 bytes */
#define SDIO_CAP_MAX_BL_LN_1024_MASK	0x00010000U /**< Max block 1024 bytes */
#define SDIO_CAP_MAX_BL_LN_2048_MASK	0x00020000U /**< Max block 2048 bytes */
#define SDIO_CAP_MAX_BL_LN_4096_MASK	0x00030000U /**< Max block 4096 bytes */

#define SDIO_CAP_EXT_MEDIA_BUS_MASK	0x00040000U /**< Extended media bus */
#define SDIO_CAP_ADMA2_MASK		0x00080000U /**< ADMA2 support */
#define SDIO_CAP_HIGH_SPEED_MASK	0x00200000U /**< High speed support */
#define SDIO_CAP_SDMA_MASK		0x00400000U /**< SDMA support */
#define SDIO_CAP_SUSP_RESUME_MASK	0x00800000U /**< Suspend/Resume	support */
#define SDIO_CAP_VOLT_3V3_MASK		0x01000000U /**< 3.3V support */
#define SDIO_CAP_VOLT_3V0_MASK		0x02000000U /**< 3.0V support */
#define SDIO_CAP_VOLT_1V8_MASK		0x04000000U /**< 1.8V support */

#define SDIO_CAP_SYS_BUS_64_MASK	0x10000000U /**< 64 bit system bu	support */
/* Spec 2.0 */
#define SDIO_CAP_INTR_MODE_MASK	0x08000000U /**< Interrupt mode	support */
#define SDIO_CAP_SPI_MODE_MASK		0x20000000U /**< SPI mode */
#define SDIO_CAP_SPI_BLOCK_MODE_MASK	0x40000000U /**< SPI block mode */


/* Spec 3.0 */
#define SDIO_CAPS_ASYNC_INTR_MASK	0x20000000U /**< Async Interrupt	support */
#define SDIO_CAPS_SLOT_TYPE_MASK	0xC0000000U /**< Slot Type */
#define SDIO_CAPS_REM_CARD			0x00000000U /**< Removable Slot */
#define SDIO_CAPS_EMB_SLOT			0x40000000U /**< Embedded Slot */
#define SDIO_CAPS_SHR_BUS			0x80000000U /**< Shared Bus Slot */

#define SDIO_ECAPS_SDR50_MASK		0x00000001U /**< SDR50 Mode support */
#define SDIO_ECAPS_SDR104_MASK		0x00000002U /**< SDR104 Mode support */
#define SDIO_ECAPS_DDR50_MASK		0x00000004U /**< DDR50 Mode support */
#define SDIO_ECAPS_DRV_TYPE_A_MASK	0x00000010U /**< DriverType A support */
#define SDIO_ECAPS_DRV_TYPE_C_MASK	0x00000020U /**< DriverType C support */
#define SDIO_ECAPS_DRV_TYPE_D_MASK	0x00000040U /**< DriverType D support */
#define SDIO_ECAPS_TMR_CNT_MASK	0x00000F00U /**< Timer Count for	Re-tuning */
#define SDIO_ECAPS_USE_TNG_SDR50_MASK	0x00002000U /**< SDR50 Mode needs	tuning */
#define SDIO_ECAPS_RE_TNG_MODES_MASK	0x0000C000U /**< Re-tuning modes support */
#define SDIO_ECAPS_RE_TNG_MODE1_MASK	0x00000000U /**< Re-tuning mode 1 */
#define SDIO_ECAPS_RE_TNG_MODE2_MASK	0x00004000U /**< Re-tuning mode 2 */
#define SDIO_ECAPS_RE_TNG_MODE3_MASK	0x00008000U /**< Re-tuning mode 3 */
#define SDIO_ECAPS_CLK_MULT_MASK	0x00FF0000U /**< Clock Multiplier value for Programmable clock mode */
#define SDIO_ECAPS_SPI_MODE_MASK	0x01000000U /**< SPI mode */
#define SDIO_ECAPS_SPI_BLK_MODE_MASK	0x02000000U /**< SPI block mode */

/** @} */

/** @name Present State Register
 *
 * Gives the current status of the host controller
 * Read Only
 * @{
 */

#define SDIO_PSR_INHIBIT_CMD_MASK	0x00000001U /**< Command inhibit - CMD */
#define SDIO_PSR_INHIBIT_DAT_MASK	0x00000002U /**< Command Inhibit - DAT */
#define SDIO_PSR_DAT_ACTIVE_MASK	0x00000004U /**< DAT line active */
#define SDIO_PSR_RE_TUNING_REQ_MASK	0x00000008U /**< Re-tuning request */
#define SDIO_PSR_WR_ACTIVE_MASK	0x00000100U /**< Write transfer active */
#define SDIO_PSR_RD_ACTIVE_MASK	0x00000200U /**< Read transfer active */
#define SDIO_PSR_BUFF_WR_EN_MASK	0x00000400U /**< Buffer write enable */
#define SDIO_PSR_BUFF_RD_EN_MASK	0x00000800U /**< Buffer read enable */
#define SDIO_PSR_CARD_INSRT_MASK	0x00010000U /**< Card inserted */
#define SDIO_PSR_CARD_STABLE_MASK	0x00020000U /**< Card state stable */
#define SDIO_PSR_CARD_DPL_MASK		0x00040000U /**< Card detect pin level */
#define SDIO_PSR_WPS_PL_MASK		0x00080000U /**< Write protect switch pin level */
#define SDIO_PSR_DAT30_SG_LVL_MASK	0x00F00000U /**< Data 3:0 signal lvl */
#define SDIO_PSR_CMD_SG_LVL_MASK	0x01000000U /**< Cmd Line signal lvl */
#define SDIO_PSR_DAT74_SG_LVL_MASK	0x1E000000U /**< Data 7:4 signal lvl */

/** @} */

/** @name Maximum Current Capabilities Register
 *
 * This register is read only register which contains
 * information about current capabilities at each voltage levels.
 * Read Only
 * @{
 */
#define SDIO_MAX_CUR_CAPS_1V8_MASK	0x00000F00U /**< Maximum Current Capability at 1.8V */
#define SDIO_MAX_CUR_CAPS_3V0_MASK	0x000000F0U /**< Maximum Current Capability at 3.0V */
#define SDIO_MAX_CUR_CAPS_3V3_MASK	0x0000000FU /**< Maximum Current Capability at 3.3V */
/** @} */


/** @name Force Event for Auto CMD Error Status Register
 *
 * This register is write only register which contains
 * control bits to generate events for Auto CMD error status.
 * Write Only
 * @{
 */
#define SDIO_FE_AUTO_CMD12_NT_EX_MASK	0x0001U /**< Auto CMD12 Not executed */
#define SDIO_FE_AUTO_CMD_TOUT_MASK	0x0002U /**< Auto CMD Timeout Error */
#define SDIO_FE_AUTO_CMD_CRC_MASK	0x0004U /**< Auto CMD CRC Error */
#define SDIO_FE_AUTO_CMD_EB_MASK	0x0008U /**< Auto CMD End Bit Error */
#define SDIO_FE_AUTO_CMD_IND_MASK	0x0010U /**< Auto CMD Index Error */
#define SDIO_FE_AUTO_CMD_CNI_ERR_MASK	0x0080U /**< Command not issued by Auto CMD12 Error */
/** @} */



/** @name Force Event for Error Interrupt Status Register
 *
 * This register is write only register which contains
 * control bits to generate events of error interrupt status register.
 * Write Only
 * @{
 */
#define SDIO_FE_INTR_ERR_CT_MASK	0x0001U /**< Command Timeout Error */
#define SDIO_FE_INTR_ERR_CCRC_MASK	0x0002U /**< Command CRC Error */
#define SDIO_FE_INTR_ERR_CEB_MASK	0x0004U /**< Command End Bit Error */
#define SDIO_FE_INTR_ERR_CI_MASK	0x0008U /**< Command Index Error */
#define SDIO_FE_INTR_ERR_DT_MASK	0x0010U /**< Data Timeout Error */
#define SDIO_FE_INTR_ERR_DCRC_MASK	0x0020U /**< Data CRC Error */
#define SDIO_FE_INTR_ERR_DEB_MASK	0x0040U /**< Data End Bit Error */
#define SDIO_FE_INTR_ERR_CUR_LMT_MASK	0x0080U /**< Current Limit Error */
#define SDIO_FE_INTR_ERR_AUTO_CMD_MASK	0x0100U /**< Auto CMD Error */
#define SDIO_FE_INTR_ERR_ADMA_MASK	0x0200U /**< ADMA Error */
#define SDIO_FE_INTR_ERR_TR_MASK	0x1000U /**< Target Response */
#define SDIO_FE_INTR_VEND_SPF_ERR_MASK	0xE000U /**< Vendor Specific Error */

/** @} */

/** @name ADMA Error Status Register
 *
 * This register is read only register which contains
 * status information about ADMA errors.
 * Read Only
 * @{
 */
#define SDIO_ADMA_ERR_MM_LEN_MASK	0x04U /**< ADMA Length Mismatch Error */
#define SDIO_ADMA_ERR_STATE_MASK	0x03U /**< ADMA Error State */
#define SDIO_ADMA_ERR_STATE_STOP_MASK	0x00U /**< ADMA Error State STOP */
#define SDIO_ADMA_ERR_STATE_FDS_MASK	0x01U /**< ADMA Error State FDS */
#define SDIO_ADMA_ERR_STATE_TFR_MASK	0x03U /**< ADMA Error State TFR */
/** @} */

/** @name Preset Values Register
 *
 * This register is read only register which contains
 * preset values for each of speed modes.
 * Read Only
 * @{
 */
#define SDIO_PRE_VAL_SDCLK_FSEL_MASK	0x03FFU /**< SDCLK Frequency Select Value */
#define SDIO_PRE_VAL_CLK_GEN_SEL_MASK	0x0400U /**< Clock Generator Mode Select */
#define SDIO_PRE_VAL_DRV_STR_SEL_MASK	0xC000U /**< Driver Strength Select Value */

/** @} */

/** @name Slot Interrupt Status Register
 *
 * This register is read only register which contains
 * interrupt slot signal for each slot.
 * Read Only
 * @{
 */
#define SDIO_SLOT_INTR_STS_INT_MASK	0x0007U /**< Interrupt Signal mask */

/** @} */

/** @name Host Controller Version Register
 *
 * This register is read only register which contains
 * Host Controller and Vendor Specific version.
 * Read Only
 * @{
 */
#define SDIO_HC_VENDOR_VER		0xFF00U /**< Vendor Specification version mask */
#define SDIO_HC_SPEC_VER_MASK		0x00FFU /**< Host Specification version mask */
#define SDIO_HC_SPEC_V6		0x0005U	/**< HC spec version 6 */
#define SDIO_HC_SPEC_V3		0x0002U	/**< HC spec version 3 */
#define SDIO_HC_SPEC_V2		0x0001U	/**< HC spec version 2 */
#define SDIO_HC_SPEC_V1		0x0000U	/**< HC spec version 1 */
/** @} */

/** @name PHYCTRL Register1 - OTAP, ITAP and SROBE SEL
 *
 * This register contains bits for input tap, output tap and strobe sel.
 * @{
 */

#define SDIO_PHYREG1_STROBE_SEL_MASK		0xFF0000U /**< STROBE Sel Mask */
#define SDIO_PHYREG1_STROBE_SEL_SHIFT		16U /**< STROBE Sel Shift */
#define SDIO_PHYREG1_ITAP_CHGWIN_MASK		0x40U /**< Input Tap Change Window */
#define SDIO_PHYREG1_ITAP_EN_MASK		0x1U /**< Input Tap Enable Mask */
#define SDIO_PHYREG1_ITAP_DLY_MASK		0x2EU /**< Input Tap Delay Mask */
#define SDIO_PHYREG1_ITAP_DLY_SHIFT		1U /**< Input Tap Delay Shift */
#define SDIO_PHYREG1_OTAP_EN_MASK		0x100U /**< Output Tap Enable Mask */
#define SDIO_PHYREG1_OTAP_DLY_MASK		0xF000U /**< Output Tap Delay Mask */
#define SDIO_PHYREG1_OTAP_DLY_SHIFT		12U /**< Output Tap Delay Shift */

/** @} */

/** @name PHYCTRL Register2 - DLL enable, FREQ_SEL, Tx and Rx Dly Chain Sel
 *
 * This register contains bits for cDLL enable, FREQ_SEL, Tx and Rx Dly Chain Sel
 * and DLL Ready.
 * @{
 */

#define SDIO_PHYREG2_DLL_EN_MASK		0x00000001U /**< DLL enable */
#define SDIO_PHYREG2_DLL_RDY_MASK		0x00000002U /**< DLL Ready */
#define SDIO_PHYREG2_FREQ_SEL_MASK		0x00000070U /**< Freq selection */
#define SDIO_PHYREG2_FREQ_SEL_SHIFT	4U		/**< Freq selection shift */
#define SDIO_FREQ_SEL_170MHZ_200MHz	0U	/**< Macro to select between 170MHz to 200MHz */
#define SDIO_FREQ_SEL_140MHZ_169MHz	1U	/**< Macro to select between 140MHz to 169MHz */
#define SDIO_FREQ_SEL_110MHZ_139MHz	2U	/**< Macro to select between 110MHz to 139MHz */
#define SDIO_FREQ_SEL_80MHZ_109MHz		3U	/**< Macro to select between 80MHz to 109MHz */
#define SDIO_FREQ_SEL_50MHZ_79MHz		4U	/**< Macro to select between 50MHz to 79MHz */
#define SDIO_PHYREG2_TRIM_ICP_MASK		0x00000F00U /**< DLL TRIM ICP */
#define SDIO_PHYREG2_TRIM_ICP_DEF_VAL	8U	/**< DLL TRIM ICP default value */
#define SDIO_PHYREG2_TRIM_ICP_SHIFT	8U	/**< DLL TRIM ICP shift */
#define SDIO_PHYREG2_DLYTX_SEL_MASK	0x00010000U /**< Delay Chain based Tx Clk */
#define SDIO_PHYREG2_DLYRX_SEL_MASK	0x00020000U /**< Delay Chain based Rx Clk */
/** @} */

/** @name Commands
 *
 * Constant definitions for commands and response related to SD
 * @{
 */
/**
 * Command/Response related to SD/eMMC
 */

#define SDIO_APP_CMD_PREFIX	 0x8000U
#define CMD0	 0x0000U
#define CMD1	 0x0100U
#define CMD2	 0x0200U
#define CMD3	 0x0300U
#define CMD4	 0x0400U
#define CMD5	 0x0500U
#define CMD6	 0x0600U
#define ACMD6	(SDIO_APP_CMD_PREFIX + 0x0600U)
#define CMD7	 0x0700U
#define CMD8	 0x0800U
#define CMD9	 0x0900U
#define CMD10	 0x0A00U
#define CMD11	 0x0B00U
#define CMD12	 0x0C00U
#define ACMD13	 (SDIO_APP_CMD_PREFIX + 0x0D00U)
#define CMD16	 0x1000U
#define CMD17	 0x1100U
#define CMD18	 0x1200U
#define CMD19	 0x1300U
#define CMD21	 0x1500U
#define CMD23	 0x1700U
#define ACMD23	 (SDIO_APP_CMD_PREFIX + 0x1700U)
#define CMD24	 0x1800U
#define CMD25	 0x1900U
#define CMD32	 0x2000U
#define CMD33	 0x2100U
#define CMD35	 0x2300U
#define CMD36	 0x2400U
#define CMD38	 0x2600U
#define CMD41	 0x2900U
#define ACMD41	 (SDIO_APP_CMD_PREFIX + 0x2900U)
#define ACMD42	 (SDIO_APP_CMD_PREFIX + 0x2A00U)
#define ACMD51	 (SDIO_APP_CMD_PREFIX + 0x3300U)
#define CMD52	 0x3400U
#define CMD53	 0x3500U
#define CMD55	 0x3700U
#define CMD58	 0x3A00U

#define RESP_NONE	(uint32_t)SDIO_CMD_RESP_NONE_MASK
#define RESP_R1		(uint32_t)SDIO_CMD_RESP_L48_MASK | (uint32_t)SDIO_CMD_CRC_CHK_EN_MASK | \
			(uint32_t)SDIO_CMD_INX_CHK_EN_MASK

#define RESP_R1B	(uint32_t)SDIO_CMD_RESP_L48_BSY_CHK_MASK | \
			(uint32_t)SDIO_CMD_CRC_CHK_EN_MASK | (uint32_t)SDIO_CMD_INX_CHK_EN_MASK

#define RESP_R2		(uint32_t)SDIO_CMD_RESP_L136_MASK | (uint32_t)SDIO_CMD_CRC_CHK_EN_MASK
#define RESP_R3		(uint32_t)SDIO_CMD_RESP_L48_MASK

#define RESP_R4		(uint32_t)SDIO_CMD_RESP_L48_MASK
#define RESP_R5		(uint32_t)SDIO_CMD_RESP_L48_MASK

#define RESP_R6		(uint32_t)SDIO_CMD_RESP_L48_BSY_CHK_MASK | \
			(uint32_t)SDIO_CMD_CRC_CHK_EN_MASK | (uint32_t)SDIO_CMD_INX_CHK_EN_MASK

/** @} */

/**
 * @name Card Interface
 * @{
 */
/**
 * Card Interface Conditions Definitions
 */
#define SDIO_CIC_CHK_PATTERN	0xAAU
#define SDIO_CIC_VOLT_MASK	(0xFU<<8)
#define SDIO_CIC_VOLT_2V7_3V6	(1U<<8)
#define SDIO_CIC_VOLT_LOW	(1U<<9)
/** @} */

/**
 * @name OCR
 * @{
 */
/**
 * Operation Conditions Register Definitions
 */
#define SDIO_OCR_PWRUP_STS	(0x00000001U << 31)
#define SDIO_OCR_CC_STS	(0x00000001U << 30)
#define SDIO_OCR_S18		(0x00000001U << 24)
#define SDIO_OCR_3V5_3V6	(0x00000001U << 23)
#define SDIO_OCR_3V4_3V5	(0x00000001U << 22)
#define SDIO_OCR_3V3_3V4	(0x00000001U << 21)
#define SDIO_OCR_3V2_3V3	(0x00000001U << 20)
#define SDIO_OCR_3V1_3V2	(0x00000001U << 19)
#define SDIO_OCR_3V0_3V1	(0x00000001U << 18)
#define SDIO_OCR_2V9_3V0	(0x00000001U << 17)
#define SDIO_OCR_2V8_2V9	(0x00000001U << 16)
#define SDIO_OCR_2V7_2V8	(0x00000001U << 15)
#define SDIO_OCR_1V7_1V95	(0x00000001U << 7)
#define SDIO_OCR_HIGH_VOL	0x00FF8000U
#define SDIO_OCR_LOW_VOL	0x00000080U
/** @} */

/**
 * @name SDIO OCR
 * @{
 */
/**
 * Operation Conditions Register Definitions
 */
#define SDIO_SDIO_CARD_READY	(0x00000001U << 31)
#define SDIO_SDIO_NUM_OF_FN 	(0x00000007U << 28)
#define SDIO_SDIO_MEM_PRESET	(0x00000001U << 27)
#define SDIO_SDIO_OCR_S18	(0x00000001U << 24)
#define SDIO_SDIO_OCR_3V5_3V6	(0x00000001U << 23)
#define SDIO_SDIO_OCR_3V4_3V5	(0x00000001U << 22)
#define SDIO_SDIO_OCR_3V3_3V4	(0x00000001U << 21)
#define SDIO_SDIO_OCR_3V2_3V3	(0x00000001U << 20)
#define SDIO_SDIO_OCR_3V1_3V2	(0x00000001U << 19)
#define SDIO_SDIO_OCR_3V0_3V1	(0x00000001U << 18)
#define SDIO_SDIO_OCR_2V9_3V0	(0x00000001U << 17)
#define SDIO_SDIO_OCR_2V8_2V9	(0x00000001U << 16)
#define SDIO_SDIO_OCR_2V7_2V8	(0x00000001U << 15)
#define SDIO_SDIO_OCR_2V6_3V7	(0x00000001U << 14)
#define SDIO_SDIO_OCR_2V5_2V6	(0x00000001U << 13)
#define SDIO_SDIO_OCR_2V4_2V5	(0x00000001U << 12)
#define SDIO_SDIO_OCR_2V3_3V4	(0x00000001U << 11)
#define SDIO_SDIO_OCR_2V2_2V3	(0x00000001U << 10)
#define SDIO_SDIO_OCR_2V1_2V2	(0x00000001U <<  9)
#define SDIO_SDIO_OCR_2V0_2V1	(0x00000001U <<  8)
#define SDIO_SDIO_OCR_VOL_PAT	0x00FFFF00U

#define SDIO_SDIO_CARD_READY_SHIFT	31
#define SDIO_SDIO_NUM_OF_FN_SHIFT	28
#define SDIO_SDIO_MEM_PRESET_SHIFT	27
#define SDIO_SDIO_OCR_S18_SHIFT		24
/** @} */

/**
 * @name SDIO CMD52
 * @{
 */
/**
 * Argument Position Definitions
 */
#define SDIO_SDIO_RWBYTE_RWFLAG		(0x00000001U << 31)
#define SDIO_SDIO_RWBYTE_FNNUM		(0x00000007U << 28)
#define SDIO_SDIO_RWBYTE_RAWFLAG	(0x00000001U << 27)
#define SDIO_SDIO_RWBYTE_REGADDR	(0x0001FFFFU <<  9)
#define SDIO_SDIO_RWBYTE_WRBYTE		(0x000000FFU <<  0)

#define SDIO_SDIO_RWBYTE_RWFLAG_SHIFT	31
#define SDIO_SDIO_RWBYTE_FNNUM_SHIFT	28
#define SDIO_SDIO_RWBYTE_RAWFLAG_SHIFT	27
#define SDIO_SDIO_RWBYTE_REGADDR_SHIFT	 9
#define SDIO_SDIO_RWBYTE_WRBYTE_SHIFT	 0
/** @} */

/**
 * @name SDIO CMD53
 * @{
 */
/**
 * Argument Position Definitions
 */
#define SDIO_SDIO_RWBLOCK_RWFLAG	(0x00000001U << 31)
#define SDIO_SDIO_RWBLOCK_FNNUM		(0x00000007U << 28)
#define SDIO_SDIO_RWBLOCK_BLKMODE	(0x00000001U << 27)
#define SDIO_SDIO_RWBLOCK_OPCODE	(0x00000001U << 26)
#define SDIO_SDIO_RWBLOCK_REGADDR	(0x0001FFFFU <<  9)
#define SDIO_SDIO_RWBLOCK_BLKCNT	(0x000000FFU <<  0)

#define SDIO_SDIO_RWBLOCK_RWFLAG_SHIFT	31
#define SDIO_SDIO_RWBLOCK_FNNUM_SHIFT	28
#define SDIO_SDIO_RWBLOCK_BLKMODE_SHIFT	27
#define SDIO_SDIO_RWBLOCK_OPCODE_SHIFT	26
#define SDIO_SDIO_RWBLOCK_REGADDR_SHIFT	 9
#define SDIO_SDIO_RWBLOCK_BLKCNT_SHIFT	 0
/** @} */

/**
 * @name Card Configuration
 * @{
 */
/**
 * SD Card Configuration Register Definitions
 */
#define SDIO_SCR_REG_LEN		8U
#define SDIO_SCR_STRUCT_MASK		(0xFU<<28)
#define SDIO_SCR_SPEC_MASK		(0xFU<<24)
#define SDIO_SCR_SPEC_1V0		0U
#define SDIO_SCR_SPEC_1V1		(1U<<24)
#define SDIO_SCR_SPEC_2V0_3V0		(2U<<24)
#define SDIO_SCR_MEM_VAL_AF_ERASE	(1U<<23)
#define SDIO_SCR_SEC_SUPP_MASK		(7U<<20)
#define SDIO_SCR_SEC_SUPP_NONE		0U
#define SDIO_SCR_SEC_SUPP_1V1		(2U<<20)
#define SDIO_SCR_SEC_SUPP_2V0		(3U<<20)
#define SDIO_SCR_SEC_SUPP_3V0		(4U<<20)
#define SDIO_SCR_BUS_WIDTH_MASK	(0xFU<<16)
#define SDIO_SCR_BUS_WIDTH_1		(1U<<16)
#define SDIO_SCR_BUS_WIDTH_4		(4U<<16)
#define SDIO_SCR_SPEC3_MASK		(1U<<12)
#define SDIO_SCR_SPEC3_2V0		0U
#define SDIO_SCR_SPEC3_3V0		(1U<<12)
#define SDIO_SCR_CMD_SUPP_MASK		0x3U
#define SDIO_SCR_CMD23_SUPP		(1U<<1)
#define SDIO_SCR_CMD20_SUPP		(1U<<0)
/** @} */

/**
 * @name Card Status
 * @{
 */
/**
 * Card Status Register Definitions
 */
#define SDIO_CD_STS_OUT_OF_RANGE	(1U<<31)
#define SDIO_CD_STS_ADDR_ERR		(1U<<30)
#define SDIO_CD_STS_BLK_LEN_ERR	(1U<<29)
#define SDIO_CD_STS_ER_SEQ_ERR		(1U<<28)
#define SDIO_CD_STS_ER_PRM_ERR		(1U<<27)
#define SDIO_CD_STS_WP_VIO		(1U<<26)
#define SDIO_CD_STS_IS_LOCKED		(1U<<25)
#define SDIO_CD_STS_LOCK_UNLOCK_FAIL	(1U<<24)
#define SDIO_CD_STS_CMD_CRC_ERR	(1U<<23)
#define SDIO_CD_STS_ILGL_CMD		(1U<<22)
#define SDIO_CD_STS_CARD_ECC_FAIL	(1U<<21)
#define SDIO_CD_STS_CC_ERR		(1U<<20)
#define SDIO_CD_STS_ERR		(1U<<19)
#define SDIO_CD_STS_CSD_OVRWR		(1U<<16)
#define SDIO_CD_STS_WP_ER_SKIP		(1U<<15)
#define SDIO_CD_STS_CARD_ECC_DIS	(1U<<14)
#define SDIO_CD_STS_ER_RST		(1U<<13)
#define SDIO_CD_STS_CUR_STATE		(0xFU<<9)
#define SDIO_CD_STS_RDY_FOR_DATA	(1U<<8)
#define SDIO_CD_STS_APP_CMD		(1U<<5)
#define SDIO_CD_STS_AKE_SEQ_ERR	(1U<<2)
/** @} */

/**
 * @name Switch function
 * @{
 */
/**
 * Switch Function Definitions CMD6
 */
#define SDIO_SWITCH_SD_RESP_LEN	64U

#define SDIO_SWITCH_FUNC_SWITCH	(1U<<31)
#define SDIO_SWITCH_FUNC_CHECK		0U
/** @} */

/**
 * @name Mode Function
 * @{
 */
/**
 * Mode function groups definitions.
 */
#define SDIO_MODE_FUNC_GRP1		1U
#define SDIO_MODE_FUNC_GRP2		2U
#define SDIO_MODE_FUNC_GRP3		3U
#define SDIO_MODE_FUNC_GRP4		4U
#define SDIO_MODE_FUNC_GRP5		5U
#define SDIO_MODE_FUNC_GRP6		6U

#define SDIO_FUNC_GRP_DEF_VAL		0xFU
#define SDIO_FUNC_ALL_GRP_DEF_VAL	0xFFFFFFU
/** @} */

/**
 * @name Operating modes
 * @{
 */
/**
 * SD operating modes in UHS.
 */
#define SDIO_ACC_MODE_DEF_SDR12	0U
#define SDIO_ACC_MODE_HS_SDR25		1U
#define SDIO_ACC_MODE_SDR50		2U
#define SDIO_ACC_MODE_SDR104		3U
#define SDIO_ACC_MODE_DDR50		4U
/** @} */

/**
 * @name General definitions
 * @{
 */
/**
 * Definitions related to Driver strength, Current limit and
 * CSD specific data.
 */
#define SDIO_CMD_SYS_ARG_SHIFT		4U
#define SDIO_CMD_SYS_DEF		0U
#define SDIO_CMD_SYS_eC		1U
#define SDIO_CMD_SYS_OTP		3U
#define SDIO_CMD_SYS_ASSD		4U
#define SDIO_CMD_SYS_VEND		5U

#define SDIO_DRV_TYPE_ARG_SHIFT	8U
#define SDIO_DRV_TYPE_B		0U
#define SDIO_DRV_TYPE_A		1U
#define SDIO_DRV_TYPE_C		2U
#define SDIO_DRV_TYPE_D		3U

#define SDIO_CUR_LIM_ARG_SHIFT		12U
#define SDIO_CUR_LIM_200		0U
#define SDIO_CUR_LIM_400		1U
#define SDIO_CUR_LIM_600		2U
#define SDIO_CUR_LIM_800		3U

#define CSD_SPEC_VER_MASK		0x3C0000U
#define READ_BLK_LEN_MASK		0x00000F00U
#define C_SIZE_MULT_MASK		0x00000380U
#define C_SIZE_LOWER_MASK		0xFFC00000U
#define C_SIZE_UPPER_MASK		0x00000003U
#define CSD_STRUCT_MASK			0x00C00000U
#define CSD_V2_C_SIZE_MASK		0x3FFFFF00U
#define CSD_CCC_MASK			0xFFF00000U
#define CSD_CCC_SHIFT			20U
#define CSD_CCC_CLASS5_MASK		0x20U
/** @} */

/**
 * @name Extended Card Specific Data
 * @{
 */
/**
 * EXT_CSD field definitions
 */
#define SDIO_EXT_CSD_SIZE		512U

#define EXT_CSD_WR_REL_PARAM_EN		(1U<<2)

#define EXT_CSD_BOOT_WP_B_PWR_WP_DIS    (0x40U)
#define EXT_CSD_BOOT_WP_B_PERM_WP_DIS   (0x10U)
#define EXT_CSD_BOOT_WP_B_PERM_WP_EN    (0x04U)
#define EXT_CSD_BOOT_WP_B_PWR_WP_EN     (0x01U)

#define EXT_CSD_PART_CONFIG_ACC_MASK    (0x7U)
#define EXT_CSD_PART_CONFIG_ACC_BOOT0   (0x1U)
#define EXT_CSD_PART_CONFIG_ACC_BOOT1   (0x2U)
#define EXT_CSD_PART_CONFIG_ACC_RPMB    (0x3U)
#define EXT_CSD_PART_CONFIG_ACC_GP0     (0x4U)
#define EXT_CSD_PART_CONFIG_BYTE	(179U)
#define SDIO_MMC_PART_CFG_0_ARG		(((uint32_t)SDIO_EXT_CSD_WRITE_BYTE << 24U) \
					 | ((uint32_t)EXT_CSD_PART_CONFIG_BYTE << 16U) \
					 | ((uint32_t)(0U) << 8U))

#define SDIO_MMC_PART_CFG_1_ARG		(((uint32_t)SDIO_EXT_CSD_WRITE_BYTE << 24U) \
					 | ((uint32_t)EXT_CSD_PART_CONFIG_BYTE << 16U) \
					 | ((uint32_t)EXT_CSD_PART_CONFIG_ACC_BOOT0 << 8U))

#define SDIO_MMC_PART_CFG_2_ARG		(((uint32_t)SDIO_EXT_CSD_WRITE_BYTE << 24U) \
					 | ((uint32_t)EXT_CSD_PART_CONFIG_BYTE << 16U) \
					 | ((uint32_t)EXT_CSD_PART_CONFIG_ACC_BOOT1 << 8U))

#define EXT_CSD_PART_SUPPORT_PART_EN    (0x1U)

#define EXT_CSD_CMD_SET_NORMAL          (1U<<0)
#define EXT_CSD_CMD_SET_SECURE          (1U<<1)
#define EXT_CSD_CMD_SET_CPSECURE        (1U<<2)

#define EXT_CSD_CARD_TYPE_26    	(1U<<0)  /* Card can run at 26MHz */
#define EXT_CSD_CARD_TYPE_52    	(1U<<1)  /* Card can run at 52MHz */
#define EXT_CSD_CARD_TYPE_MASK  	0x3FU    /* Mask out reserved bits */
#define EXT_CSD_CARD_TYPE_DDR_1_8V	(1U<<2)   /* Card can run at 52MHz */
                                             /* DDR mode @1.8V or 3V I/O */
#define EXT_CSD_CARD_TYPE_DDR_1_2V	(1U<<3)   /* Card can run at 52MHz */
                                             /* DDR mode @1.2V I/O */
#define EXT_CSD_CARD_TYPE_DDR_52	(EXT_CSD_CARD_TYPE_DDR_1_8V  \
                                        | EXT_CSD_CARD_TYPE_DDR_1_2V)
#define EXT_CSD_CARD_TYPE_SDR_1_8V      (1U<<4)  /* Card can run at 200MHz */
#define EXT_CSD_CARD_TYPE_SDR_1_2V      (1U<<5)  /* Card can run at 200MHz */
                                                /* SDR mode @1.2V I/O */
#define EXT_CSD_BUS_WIDTH_BYTE			183U
#define EXT_CSD_BUS_WIDTH_1_BIT			0U	/* Card is in 1 bit mode */
#define EXT_CSD_BUS_WIDTH_4_BIT			1U	/* Card is in 4 bit mode */
#define EXT_CSD_BUS_WIDTH_8_BIT			2U	/* Card is in 8 bit mode */
#define EXT_CSD_BUS_WIDTH_DDR_4_BIT		5U	/* Card is in 4 bit DDR mode */
#define EXT_CSD_BUS_WIDTH_DDR_8_BIT		6U	/* Card is in 8 bit DDR mode */

#define EXT_CSD_HS_TIMING_BYTE		185U
#define EXT_CSD_HS_TIMING_DEF		0U
#define EXT_CSD_HS_TIMING_HIGH		1U	/* Card is in high speed mode */
#define EXT_CSD_HS_TIMING_HS200		2U	/* Card is in HS200 mode */
#define EXT_CSD_HS_TIMING_HS400		3U	/* Card is in HS200 mode */

#define EXT_CSD_RST_N_FUN_BYTE		162U
#define EXT_CSD_RST_N_FUN_TEMP_DIS	0U	/* RST_n signal is temporarily disabled */
#define EXT_CSD_RST_N_FUN_PERM_EN	1U	/* RST_n signal is permanently enabled */
#define EXT_CSD_RST_N_FUN_PERM_DIS	2U	/* RST_n signal is permanently disabled */

#define SDIO_EXT_CSD_CMD_SET		0U
#define SDIO_EXT_CSD_SET_BITS		1U
#define SDIO_EXT_CSD_CLR_BITS		2U
#define SDIO_EXT_CSD_WRITE_BYTE	3U
/** @} */

/**
 * @name SD/eMMC Bus Speed and Bus Width Arguments
 * @{
 */
/**
 * SD/MMC Arguments for Bus Speed and Bus Width.
 */
#define SDIO_MMC_DEF_SPEED_ARG		(((uint32_t)SDIO_EXT_CSD_WRITE_BYTE << 24) \
					| ((uint32_t)EXT_CSD_HS_TIMING_BYTE << 16) \
					| ((uint32_t)EXT_CSD_HS_TIMING_DEF << 8))

#define SDIO_MMC_HIGH_SPEED_ARG	(((uint32_t)SDIO_EXT_CSD_WRITE_BYTE << 24) \
					 | ((uint32_t)EXT_CSD_HS_TIMING_BYTE << 16) \
					 | ((uint32_t)EXT_CSD_HS_TIMING_HIGH << 8))

#define SDIO_MMC_HS200_ARG		(((uint32_t)SDIO_EXT_CSD_WRITE_BYTE << 24) \
					 | ((uint32_t)EXT_CSD_HS_TIMING_BYTE << 16) \
					 | ((uint32_t)EXT_CSD_HS_TIMING_HS200 << 8))

#define SDIO_MMC_HS400_ARG		(((uint32_t)SDIO_EXT_CSD_WRITE_BYTE << 24) \
					 | ((uint32_t)EXT_CSD_HS_TIMING_BYTE << 16) \
					 | ((uint32_t)EXT_CSD_HS_TIMING_HS400 << 8))

#define SDIO_MMC_1_BIT_BUS_ARG		(((uint32_t)SDIO_EXT_CSD_WRITE_BYTE << 24) \
					 | ((uint32_t)EXT_CSD_BUS_WIDTH_BYTE << 16) \
					 | ((uint32_t)EXT_CSD_BUS_WIDTH_1_BIT << 8))

#define SDIO_MMC_4_BIT_BUS_ARG		(((uint32_t)SDIO_EXT_CSD_WRITE_BYTE << 24) \
					 | ((uint32_t)EXT_CSD_BUS_WIDTH_BYTE << 16) \
					 | ((uint32_t)EXT_CSD_BUS_WIDTH_4_BIT << 8))

#define SDIO_MMC_8_BIT_BUS_ARG		(((uint32_t)SDIO_EXT_CSD_WRITE_BYTE << 24) \
					 | ((uint32_t)EXT_CSD_BUS_WIDTH_BYTE << 16) \
					 | ((uint32_t)EXT_CSD_BUS_WIDTH_8_BIT << 8))

#define SDIO_MMC_DDR_4_BIT_BUS_ARG		(((uint32_t)SDIO_EXT_CSD_WRITE_BYTE << 24) \
					 | ((uint32_t)EXT_CSD_BUS_WIDTH_BYTE << 16) \
					 | ((uint32_t)EXT_CSD_BUS_WIDTH_DDR_4_BIT << 8))

#define SDIO_MMC_DDR_8_BIT_BUS_ARG		(((uint32_t)SDIO_EXT_CSD_WRITE_BYTE << 24) \
					 | ((uint32_t)EXT_CSD_BUS_WIDTH_BYTE << 16) \
					 | ((uint32_t)EXT_CSD_BUS_WIDTH_DDR_8_BIT << 8))

#define SDIO_MMC_RST_FUN_EN_ARG		(((uint32_t)SDIO_EXT_CSD_WRITE_BYTE << 24) \
					 | ((uint32_t)EXT_CSD_RST_N_FUN_BYTE << 16) \
					 | ((uint32_t)EXT_CSD_RST_N_FUN_PERM_EN << 8))

#define SDIO_MMC_DELAY_FOR_SWITCH	1000U

/** @} */

/**
 * @name General Delay definitions
 * @{
 */
/**
 * @400KHz, in usec
 */
#define SDIO_74CLK_DELAY	2960U
#define SDIO_100CLK_DELAY	4000U
#define SDIO_INIT_DELAY	10000U
/** @} */

#define SDIO_DEF_VOLT_LVL	SDIO_PC_BUS_VSEL_3V0_MASK /**< Default voltage level */
#define SDIO_CARD_DEF_ADDR	0x1234U	/**< Card Default address */

#define SDIO_CARD_SD		1U	/**< SD card */
#define SDIO_CARD_MMC		2U	/**< MMC card */
#define SDIO_CARD_SDIO		3U	/**< SDIO card */
#define SDIO_CARD_SDCOMBO	4U	/**< SDCOMBO card */
#define SDIO_CHIP_EMMC		5U	/**< EMMC chip */


/**
 *@name ADMA2 Descriptor related definitions
 * @{
 */
/**
 * ADMA2 Descriptor related definitions
 */
#define SDIO_DESC_MAX_LENGTH 65536U

#define SDIO_DESC_VALID     	(0x1U << 0)
#define SDIO_DESC_END       	(0x1U << 1)
#define SDIO_DESC_INT       	(0x1U << 2)
#define SDIO_DESC_TRAN  	(0x2U << 4)

/** @} */

/* For changing clock frequencies */
#define SDIO_CLK_400_KHZ		400000U		/**< 400 KHZ */
#define SDIO_CLK_10_MHZ		10000000U	/**< 10 MHZ */
#define SDIO_CLK_50_MHZ		50000000U	/**< 50 MHZ */
#define SDIO_CLK_52_MHZ		52000000U	/**< 52 MHZ */
#define SDIO_SD_VER_1_0		0x1U		/**< SD ver 1 */
#define SDIO_SD_VER_2_0		0x2U		/**< SD ver 2 */
#define SDIO_SCR_BLKCNT	1U	/**< SCR Block Count */
#define SDIO_SCR_BLKSIZE	8U	/**< SCR Block Size */
#define SDIO_1_BIT_WIDTH	0x1U	/**< Bus Width 1 */
#define SDIO_4_BIT_WIDTH	0x2U	/**< Bus Width 4 */
#define SDIO_8_BIT_WIDTH	0x3U	/**< Bus Width 8 */
#define SDIO_UHS_SPEED_MODE_SDR12	0x0U	/**< SDR12 mode */
#define SDIO_UHS_SPEED_MODE_SDR25	0x1U	/**< SDR25 mode */
#define SDIO_UHS_SPEED_MODE_SDR50	0x2U	/**< SDR50 mode */
#define SDIO_UHS_SPEED_MODE_SDR104	0x3U	/**< SDR104 mode */
#define SDIO_UHS_SPEED_MODE_DDR50	0x4U	/**< DDR50 mode */
#define SDIO_HIGH_SPEED_MODE		0x5U	/**< High Speed mode */
#define SDIO_DEFAULT_SPEED_MODE	0x6U	/**< Default speed mode */
#define SDIO_HS200_MODE			0x7U	/**< eMMC HS200 mode */
#define SDIO_HS400_MODE			0x8U	/**< eMMC HS400 mode */
#define SDIO_DDR52_MODE			0x4U	/**< eMMC DDR52 mode */
#define SDIO_SWITCH_CMD_BLKCNT		1U	/**< Blk cnt for SWITCH cmd */
#define SDIO_SWITCH_CMD_BLKSIZE	64U	/**< Blk sz for SWITCH cmd */
#define SDIO_SWITCH_CMD_HS_GET		0x00FFFFF0U /**< SWITCH cmd to Get HS */
#define SDIO_SWITCH_CMD_HS_SET		0x80FFFFF1U /**< SWITCH cmd to Set HS */
#define SDIO_SWITCH_CMD_SDR12_SET		0x80FFFFF0U /**< SWITCH cmd to Set SDR12 */
#define SDIO_SWITCH_CMD_SDR25_SET		0x80FFFFF1U /**< SWITCH cmd to Set SDR25 */
#define SDIO_SWITCH_CMD_SDR50_SET		0x80FFFFF2U /**< SWITCH cmd to Set SDR50 */
#define SDIO_SWITCH_CMD_SDR104_SET		0x80FFFFF3U /**< SWITCH cmd to Set SDR104 */
#define SDIO_SWITCH_CMD_DDR50_SET		0x80FFFFF4U /**< SWITCH cmd to Set DDR50 */
#define SDIO_EXT_CSD_CMD_BLKCNT	1U	/**< Blk Cnt for EXT CSD */
#define SDIO_EXT_CSD_CMD_BLKSIZE	512U	/**< Blk Sz for EXT CSD */
#define SDIO_TUNING_CMD_BLKCNT		1U	/**< Blk Cnt for Tuning cmd */
#define SDIO_TUNING_CMD_BLKSIZE	64U	/**< Blk Sz for Tuning cmd */
#define SDIO_SD_STATUS_BLKCNT		1U	/**< Blk Cnt for SD status */
#define SDIO_SD_STATUS_BLKSIZE		64U	/**< Blk Sz for SD status */

#define SDIO_HIGH_SPEED_MAX_CLK	50000000U /**< Max clk for HS mode */
#define SDIO_UHS_SDR104_MAX_CLK	208000000U /**< Max clk for SDR104 mode */
#define SDIO_UHS_SDR50_MAX_CLK		100000000U /**< Max clk for SDR50 mode */
#define SDIO_UHS_DDR50_MAX_CLK		50000000U /**< Max clk for DDR50 mode */
#define SDIO_UHS_SDR25_MAX_CLK		50000000U /**< Max clk for SDR25 mode */
#define SDIO_UHS_SDR12_MAX_CLK		25000000U /**< Max clk for SDR12 mode */

#define SD_SET_COMMAND_DEFAULT	    0xFFFFFF0FU 
#define SD_SET_COMMAND_EC	        0xFFFFFF1FU 
#define SD_SET_COMMAND_RESERVED	    0xFFFFFF2FU 
#define SD_SET_COMMAND_OPT	        0xFFFFFF3FU 
#define SD_DRIVER_TYPE_B	0xFFFFF0FFU	/**< Driver Type B */
#define SD_DRIVER_TYPE_A	0xFFFFF1FFU	/**< Driver Type A */
#define SD_DRIVER_TYPE_C	0xFFFFF2FFU	/**< Driver Type C */
#define SD_DRIVER_TYPE_D	0xFFFFF3FFU	/**< Driver Type D */
#define SD_SET_CURRENT_LIMIT_200	0xFFFF0FFFU /**< Current limit 200mA */
#define SD_SET_CURRENT_LIMIT_400	0xFFFF1FFFU /**< Current limit 400mA */
#define SD_SET_CURRENT_LIMIT_600	0xFFFF2FFFU /**< Current limit 600mA */
#define SD_SET_CURRENT_LIMIT_800	0xFFFF3FFFU /**< Current limit 800mA */




#define SD_MAX_CURRENT_200	(1U << SD_SET_CURRENT_LIMIT_200) /**< Current limit 200mA Arg */
#define SD_MAX_CURRENT_400	(1U << SD_SET_CURRENT_LIMIT_400) /**< Current limit 400mA Arg */
#define SD_MAX_CURRENT_600	(1U << SD_SET_CURRENT_LIMIT_600) /**< Current limit 600mA Arg */
#define SD_MAX_CURRENT_800	(1U << SD_SET_CURRENT_LIMIT_800) /**< Current limit 800mA Arg */

#define SDIO_SD_SDR12_MAX_CLK	25000000U /**< Max clk for SDR12 mode */
#define SDIO_SD_SDR25_MAX_CLK	50000000U /**< Max clk for SDR25 mode */
#define SDIO_SD_SDR50_MAX_CLK	100000000U /**< Max clk for SDR50 mode */
#define SDIO_SD_DDR50_MAX_CLK	50000000U /**< Max clk for DDR50 mode */
#define SDIO_SD_SDR104_MAX_CLK	208000000U /**< Max clk for SDR104 mode */
/**
 * SDIO_SD_INPUT_MAX_CLK is set to 175000000 in order to keep it smaller
 * than the clock value coming from the core. This value is kept to safely
 * switch to SDR104 mode if the SD card supports it.
 */
#define SDIO_SD_INPUT_MAX_CLK	175000000U

#define SDIO_MMC_HS200_MAX_CLK	200000000U /**< Max clk for MMC HS200 mode */
#define SDIO_MMC_HSD_MAX_CLK	52000000U /**< Max clk for MMC HSD mode */
#define SDIO_MMC_DDR_MAX_CLK	52000000U /**< Max clk for MMC DDR52 mode */

#define XSDPD_MIN_DLL_MODE_CLK	50000000U	/**< Min clk for DLL mode */

/**
 * @name Card states
 * @{
 */
/**
 * Definition for Card state.
 */
#define SDIO_CARD_STATE_IDLE		0U
#define SDIO_CARD_STATE_RDY		1U
#define SDIO_CARD_STATE_IDEN		2U
#define SDIO_CARD_STATE_STBY		3U
#define SDIO_CARD_STATE_TRAN		4U
#define SDIO_CARD_STATE_DATA		5U
#define SDIO_CARD_STATE_RCV		6U
#define SDIO_CARD_STATE_PROG		7U
#define SDIO_CARD_STATE_DIS		8U
#define SDIO_CARD_STATE_BTST		9U
#define SDIO_CARD_STATE_SLP		10U
/** @} */

#define SDIO_SLOT_REM			0U	/**< Removable slot */
#define SDIO_SLOT_EMB			1U	/**< Embedded slot */

#define SDIO_WIDTH_8		8U	/**< Bus width 8 */
#define SDIO_WIDTH_4		4U	/**< Bus width 4 */

#define SDIO_SLOTTYPE_SDADIR		4U	/**< SD3.0 Auto Direction */

/**
 * @name Tap delays
 * @{
 */
/**
 * SD/eMMC ITAP and OTAP delays for different operating modes
 * for both Versal and ZynqMP platforms.
 */
#ifdef VERSAL_NET
#define SD_ITAPDLY_SEL_MASK		0x000000FFU
#define SD_OTAPDLY_SEL_MASK		0x0000003FU
#define SD_ITAPDLY			0x0000F0F8U
#define SD_OTAPDLY			0x0000F0FCU
#define SD0_DLL_CTRL 			0x00000448U
#define SD1_DLL_CTRL 			0x000004C8U
#define SD_DLL_RST			0x00000004U
#define SD_ITAPCHGWIN			0x00000200U
#define SD_ITAPDLYENA			0x00000100U
#define SD_OTAPDLYENA			0x00000040U
#define SD_OTAPDLYSEL_HS200_B0		0x00000007U
#define SD_OTAPDLYSEL_HS200_B2		0x00000007U
#define SD_OTAPDLYSEL_HS400		0x00000004U
#define SD_ITAPDLYSEL_SD50		0x0000000EU
#define SD_OTAPDLYSEL_SD50		0x00000003U
#define SD_ITAPDLYSEL_SD_DDR50		0x00000036U
#define SD_ITAPDLYSEL_EMMC_DDR50	0x00000003U
#define SD_OTAPDLYSEL_SD_DDR50		0x00000003U
#define SD_OTAPDLYSEL_EMMC_DDR50	0x00000005U
#define SD_ITAPDLYSEL_HSD		0x0000002CU
#define SD_ITAPDLYSEL_EMMC_HSD		0x00000000U
#define SD_OTAPDLYSEL_SD_HSD		0x00000004U
#define SD_OTAPDLYSEL_EMMC_HSD		0x00000005U
#define SD_AUTODIR_ITAPDLYSEL_HSD	0x00000025U
#define SD_AUTODIR_ITAPDLYSEL_SDR25	0x00000026U
#define SD_AUTODIR_ITAPDLYSEL_DDR50	0x0000002AU
#define PHY_STRB_SEL_SIG			0x00000077U
#elif defined (versal)
#define SD_ITAPDLY_SEL_MASK			0x000000FFU
#define SD_OTAPDLY_SEL_MASK			0x0000003FU
#define SD_ITAPDLY					0x0000F0F8U
#define SD_OTAPDLY					0x0000F0FCU
#define SD0_DLL_CTRL 				0x00000448U
#define SD1_DLL_CTRL 				0x000004C8U
#define SD_DLL_RST					0x00000004U
#define SD_ITAPCHGWIN				0x00000200U
#define SD_ITAPDLYENA				0x00000100U
#define SD_OTAPDLYENA				0x00000040U
#define SD_OTAPDLYSEL_HS200_B0		0x00000002U
#define SD_OTAPDLYSEL_HS200_B2		0x00000002U
#define SD_ITAPDLYSEL_SD50			0x0000000EU
#define SD_OTAPDLYSEL_SD50			0x00000003U
#define SD_ITAPDLYSEL_SD_DDR50		0x00000036U
#define SD_ITAPDLYSEL_EMMC_DDR50	0x0000001EU
#define SD_OTAPDLYSEL_SD_DDR50		0x00000003U
#define SD_OTAPDLYSEL_EMMC_DDR50	0x00000005U
#define SD_ITAPDLYSEL_HSD			0x0000002CU
#define SD_ITAPDLYSEL_EMMC_HSD		0x0000002CU
#define SD_OTAPDLYSEL_SD_HSD		0x00000004U
#define SD_OTAPDLYSEL_EMMC_HSD		0x00000005U
#define SD_AUTODIR_ITAPDLYSEL_HSD	0x00000025U
#define SD_AUTODIR_ITAPDLYSEL_SDR25	0x00000026U
#define SD_AUTODIR_ITAPDLYSEL_DDR50	0x0000002AU
#else
#define SD0_ITAPDLY_SEL_MASK		0x000000FFU
#define SD0_OTAPDLY_SEL_MASK		0x0000003FU
#define SD1_ITAPDLY_SEL_MASK		0x00FF0000U
#define SD1_OTAPDLY_SEL_MASK		0x003F0000U
#define SD_DLL_CTRL 				0x00000358U
#define SD_ITAPDLY					0x00000314U
#define SD_OTAPDLY					0x00000318U
#define SD0_DLL_RST					0x00000004U
#define SD1_DLL_RST					0x00040000U
#define SD0_ITAPCHGWIN				0x00000200U
#define SD0_ITAPDLYENA				0x00000100U
#define SD0_OTAPDLYENA				0x00000040U
#define SD1_ITAPCHGWIN				0x02000000U
#define SD1_ITAPDLYENA				0x01000000U
#define SD1_OTAPDLYENA				0x00400000U
#define SD_OTAPDLYSEL_HS200_B0		0x00000003U
#define SD_OTAPDLYSEL_HS200_B2		0x00000002U
#define SD_ITAPDLYSEL_SD50			0x00000014U
#define SD_OTAPDLYSEL_SD50			0x00000003U
#define SD_ITAPDLYSEL_SD_DDR50		0x0000003DU
#define SD_ITAPDLYSEL_EMMC_DDR50	0x00000012U
#define SD_OTAPDLYSEL_SD_DDR50		0x00000004U
#define SD_OTAPDLYSEL_EMMC_DDR50	0x00000006U
#define SD_ITAPDLYSEL_HSD			0x00000015U
#define SD_ITAPDLYSEL_EMMC_HSD		0x00000015U
#define SD_OTAPDLYSEL_SD_HSD		0x00000005U
#define SD_OTAPDLYSEL_EMMC_HSD		0x00000006U
#define SD_AUTODIR_ITAPDLYSEL_HSD	0x00000028U
#define SD_AUTODIR_ITAPDLYSEL_SDR25	0x0000002CU
#define SD_AUTODIR_ITAPDLYSEL_DDR50	0x00000033U
#endif
/** @} */

/**************************** Type Definitions *******************************/

/***************** Helper Inline Functions (I/O Access) ***********************/
static inline uint64_t sdio_readq(uintptr_t addr)
{
	return *(volatile uint64_t *)addr;
}

static inline void sdio_writeq(uint64_t val, uintptr_t addr)
{
	*(volatile uint64_t *)addr = val;
}

static inline uint32_t sdio_readl(uintptr_t addr)
{
	return *(volatile uint32_t *)addr;
}

static inline void sdio_writel(uint32_t val, uintptr_t addr)
{
	*(volatile uint32_t *)addr = val;
}

static inline uint16_t sdio_readw(uintptr_t addr)
{
	return *(volatile uint16_t *)addr;
}

static inline void sdio_writew(uint16_t val, uintptr_t addr)
{
	*(volatile uint16_t *)addr = val;
}

static inline uint8_t sdio_readb(uintptr_t addr)
{
	return *(volatile uint8_t *)addr;
}

static inline void sdio_writeb(uint8_t val, uintptr_t addr)
{
	*(volatile uint8_t *)addr = val;
}

static inline void sdio_udelay(uint32_t us)
{
	usleep(us);
}

static inline void sdio_mdelay(uint32_t ms)
{
	sdio_udelay(ms * 1000);
}

/***************** Macros (Inline Functions) Definitions *********************/
#define Sdio_In64(addr)		sdio_readq(addr)	/**< Low level 64-bit data read */
#define Sdio_Out64(addr, val)	sdio_writeq(val, addr)	/**< Low level 64-bit data write */

#define Sdio_In32(addr)		sdio_readl(addr)	/**< Low level 32-bit data read */
#define Sdio_Out32(addr, val)	sdio_writel(val, addr)	/**< Low level 32-bit data write */

#define Sdio_In16(addr)		sdio_readw(addr)	/**< Low level 16-bit data read */
#define Sdio_Out16(addr, val)	sdio_writew(val, addr)	/**< Low level 16-bit data write */

#define Sdio_In8(addr)		sdio_readb(addr)	/**< Low level 8-bit data read */
#define Sdio_Out8(addr, val)	sdio_writeb(val, addr)	/**< Low level 8-bit data write */

/****************************************************************************/
/**
* Read a register.
*
* @param	InstancePtr is the pointer to the sdio instance.
* @param	RegOffset contains the offset from the 1st register of the
*		device to the target register.
*
* @return	The value read from the register.
*
* @note		C-Style signature:
*		uint32_t Sdio_ReadReg(SdioDrvIns *InstancePtr. int32_t RegOffset)
*
******************************************************************************/
static INLINE uint64_t Sdio_ReadReg64(uint32_t BaseAddress, uint32_t RegOffset)
{
	uint64_t regval = Sdio_In64(BaseAddress + RegOffset);
	return regval;
}

/***************************************************************************/
/**
* Write to a register.
*
* @param	InstancePtr is the pointer to the sdio instance.
* @param	RegOffset contains the offset from the 1st register of the
*		device to target register.
* @param	RegisterValue is the value to be written to the register.
*
* @return	None.
*
* @note		C-Style signature:
*		void Sdio_WriteReg(SdioDrvIns *InstancePtr, int32_t RegOffset,
*		uint64_t RegisterValue)
*
******************************************************************************/
static INLINE void Sdio_WriteReg64(uint32_t BaseAddress, uint32_t RegOffset, uint64_t RegisterValue)
{
	Sdio_Out64(BaseAddress + RegOffset, RegisterValue);
}

/****************************************************************************/
/**
* Read a register.
*
* @param	BaseAddress contains the base address of the device.
* @param	RegOffset contains the offset from the 1st register of the
*		device to the target register.
*
* @return	The value read from the register.
*
* @note		C-Style signature:
*		uint32_t Sdio_ReadReg(uint32_t BaseAddress. int RegOffset)
*
******************************************************************************/
static INLINE uint32_t Sdio_ReadReg(uint32_t BaseAddress, uint32_t RegOffset)
{
	uint32_t regval = Sdio_In32(BaseAddress + RegOffset);
	return regval;
}

/***************************************************************************/
/**
* Write to a register.
*
* @param	BaseAddress contains the base address of the device.
* @param	RegOffset contains the offset from the 1st register of the
*		device to target register.
* @param	RegisterValue is the value to be written to the register.
*
* @return	None.
*
* @note		C-Style signature:
*		void Sdio_WriteReg(uint32_t BaseAddress, int RegOffset,
*		uint32_t RegisterValue)
*
******************************************************************************/
static INLINE void Sdio_WriteReg(uint32_t BaseAddress, uint32_t RegOffset, uint32_t RegisterValue)
{
	Sdio_Out32(BaseAddress + RegOffset, RegisterValue);
}

/****************************************************************************/
/**
* Read a register.
*
* @param	BaseAddress contains the base address of the device.
* @param	RegOffset contains the offset from the 1st register of the
*		device to the target register.
*
* @return	The value read from the register.
*
* @note		C-Style signature:
*		uint16_t Sdio_ReadReg(uint32_t BaseAddress. int RegOffset)
*
******************************************************************************/
static INLINE uint16_t Sdio_ReadReg16(uint32_t BaseAddress, uint32_t RegOffset)
{
#if defined (__MICROBLAZE__)
	uint32_t Reg;
	BaseAddress += RegOffset & 0xFC;
	Reg = Sdio_In32(BaseAddress);
	Reg >>= ((RegOffset & 0x3)*8);
	return (uint16_t)Reg;
#else
	uint16_t regval = Sdio_In16(BaseAddress + RegOffset);
	return regval;
#endif
}

/***************************************************************************/
/**
* Write to a register.
*
* @param	BaseAddress contains the base address of the device.
* @param	RegOffset contains the offset from the 1st register of the
*		device to target register.
* @param	RegisterValue is the value to be written to the register.
*
* @return	None.
*
* @note		C-Style signature:
*		void Sdio_WriteReg(uint32_t BaseAddress, int RegOffset,
*		uint16_t RegisterValue)
*
******************************************************************************/

static INLINE void Sdio_WriteReg16(uint32_t BaseAddress, uint32_t RegOffset, uint16_t RegisterValue)
{
#if defined (__MICROBLAZE__)
	uint32_t Reg;
	BaseAddress += RegOffset & 0xFC;
	Reg = Sdio_In32(BaseAddress);
	Reg &= ~(0xFFFFU<<((RegOffset & 0x3)*8));
	Reg |= RegisterValue <<((RegOffset & 0x3)*8);
	Sdio_Out32(BaseAddress, Reg);
#else
	Sdio_Out16((uintptr_t)(BaseAddress) + (uintptr_t)(RegOffset), (RegisterValue));
#endif
}

/****************************************************************************/
/**
* Read a register.
*
* @param	BaseAddress contains the base address of the device.
* @param	RegOffset contains the offset from the 1st register of the
*		device to the target register.
*
* @return	The value read from the register.
*
* @note		C-Style signature:
*		uint8_t Sdio_ReadReg(uint32_t BaseAddress. int RegOffset)
*
******************************************************************************/
static INLINE uint8_t Sdio_ReadReg8(uint32_t BaseAddress, uint32_t RegOffset)
{
#if defined (__MICROBLAZE__)
	uint32_t Reg;
	BaseAddress += RegOffset & 0xFC;
	Reg = Sdio_In32(BaseAddress);
	Reg >>= ((RegOffset & 0x3)*8);
	return (uint8_t)Reg;
#else
	uint8_t regval = Sdio_In8(BaseAddress + RegOffset);
	return regval;
#endif
}
/***************************************************************************/
/**
* Write to a register.
*
* @param	BaseAddress contains the base address of the device.
* @param	RegOffset contains the offset from the 1st register of the
*		device to target register.
* @param	RegisterValue is the value to be written to the register.
*
* @return	None.
*
* @note		C-Style signature:
*		void Sdio_WriteReg(uint32_t BaseAddress, int RegOffset,
*		uint8_t RegisterValue)
*
******************************************************************************/
static INLINE void Sdio_WriteReg8(uint32_t BaseAddress, uint32_t RegOffset, uint8_t RegisterValue)
{
#if defined (__MICROBLAZE__)
	uint32_t Reg;
	BaseAddress += RegOffset & 0xFC;
	Reg = Sdio_In32(BaseAddress);
	Reg &= ~(0xFFU<<((RegOffset & 0x3)*8));
	Reg |= RegisterValue <<((RegOffset & 0x3)*8);
	Sdio_Out32(BaseAddress, Reg);
#else
	Sdio_Out8((uintptr_t)(BaseAddress) + (uintptr_t)(RegOffset), (RegisterValue));
#endif
}
/***************************************************************************/
/**
* Macro to get present status register
*
* @param	BaseAddress contains the base address of the device.
*
* @return	None.
*
* @note		C-Style signature:
*		void Sdio_WriteReg(uint32_t BaseAddress, int RegOffset,
*		uint8_t RegisterValue)
*
******************************************************************************/
#define Sdio_Drv_GetPresentStatusReg(BaseAddress) \
		Sdio_In32((BaseAddress) + (SDIO_PRES_STATE_OFFSET))

/************************** Function Prototypes ******************************/

/************************** Variable Definitions *****************************/

#ifdef __cplusplus
}
#endif

#endif /* SD_HW_H_ */
/** @endcond */
/** @} */
