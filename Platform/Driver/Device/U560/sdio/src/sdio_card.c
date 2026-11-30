/******************************************************************************
* Copyright (C) 2013 - 2022 Xilinx, Inc.  All rights reserved.
* Copyright (c) 2022 - 2023 Advanced Micro Devices, Inc. All Rights Reserved.
* SPDX-License-Identifier: MIT
******************************************************************************/

/*****************************************************************************/
/**
*
* @file xsdps_card.c
* @addtogroup sdio Overview
* @{
*
* The xsdps_card.c file contains the interface functions of the SdioDrvIns driver.
* See sdio_hal.h for a detailed description of the device and driver.
*
* <pre>
* MODIFICATION HISTORY:
*
* Ver   Who    Date     Changes
* ----- ---    -------- -----------------------------------------------

*
******************************************************************************/

/***************************** Include Files *********************************/
#include "sdio_drv.h"
#include "u560_addr.h"
#include "FreeRTOS.h"
#include "sdio_cmm.h"
#include "dw_clk.h"

/**************************** Type Definitions *******************************/

/***************** Macros (Inline Functions) Definitions *********************/

#ifndef CONFIG_SDIO_UHS_TUNING_MODE
#define CONFIG_SDIO_UHS_TUNING_MODE 1U  /* 0: hardware tuning, 1: software phase scan */
#endif

#define SDIO_UHS_TUNING_HW 0U
#define SDIO_UHS_TUNING_SW 1U
#define SDIO_UHS_TUNE_MAX_PHASE 0x7FU
#define SDIO_SW_TUNE_EN_BIT  0x10U

#ifndef CONFIG_SDIO_UHS_TUNE_SCAN_START
#define CONFIG_SDIO_UHS_TUNE_SCAN_START 0U
#endif

#ifndef CONFIG_SDIO_UHS_TUNE_SCAN_COUNT
#define CONFIG_SDIO_UHS_TUNE_SCAN_COUNT 127U
#endif

#ifndef CONFIG_SDIO_UHS_TUNE_SCAN_REVERSE
#define CONFIG_SDIO_UHS_TUNE_SCAN_REVERSE 0U
#endif

#ifndef CONFIG_SDIO_UHS_TUNING_TRACE
#define CONFIG_SDIO_UHS_TUNING_TRACE 0
#endif

#if CONFIG_SDIO_UHS_TUNING_TRACE
#define SDIO_UHS_TUNE_TRACE(...) io_printf(__VA_ARGS__)
#else
#define SDIO_UHS_TUNE_TRACE(...) do { } while (0)
#endif

#define SDIO_UHS_TUNE_SCAN_START CONFIG_SDIO_UHS_TUNE_SCAN_START
#define SDIO_UHS_TUNE_SCAN_COUNT CONFIG_SDIO_UHS_TUNE_SCAN_COUNT
#define SDIO_UHS_TUNE_SCAN_REVERSE CONFIG_SDIO_UHS_TUNE_SCAN_REVERSE

static const uint8_t Sdio_UhsTuningPattern4Bit[SDIO_TUNING_CMD_BLKSIZE] = {
	0xff, 0x0f, 0xff, 0x00, 0xff, 0xcc, 0xc3, 0xcc,
	0xc3, 0x3c, 0xcc, 0xff, 0xfe, 0xff, 0xfe, 0xef,
	0xff, 0xdf, 0xff, 0xdd, 0xff, 0xfb, 0xff, 0xfb,
	0xbf, 0xff, 0x7f, 0xff, 0x77, 0xf7, 0xbd, 0xef,
	0xff, 0xf0, 0xff, 0xf0, 0x0f, 0xfc, 0xcc, 0x3c,
	0xcc, 0x33, 0xcc, 0xcf, 0xff, 0xef, 0xff, 0xee,
	0xff, 0xfd, 0xff, 0xfd, 0xdf, 0xff, 0xbf, 0xff,
	0xbb, 0xff, 0xf7, 0xff, 0xf7, 0x7f, 0x7b, 0xde,
};


typedef struct CLKDL_CFG {
    uint32_t clkdl_extdly:1;
    uint32_t clkdl_bypass:1;
    uint32_t clkdl_insel:2;
    uint32_t clkdl_update_dc:1;
    uint32_t reserve:27;
} CLKDL_CFG;

typedef struct ATDL_CFG {
    uint32_t atddl_extdly:1;
    uint32_t atddl_bypass:1;
    uint32_t atddl_insel:2;
    uint32_t reserve:28;
} ATDL_CFG;

typedef struct SMPLDL_CFG {
    uint32_t smpldl_extdly:1;
    uint32_t smplddl_bypass:1;
    uint32_t smpldl_insel:2;
    uint32_t reserve:28;
} SMPLDL_CFG;

extern void sdio_wifi_pinmux_configure2(void);

/************************** Function Prototypes ******************************/

static void Sdio_Drv_DumpUhsTuneRegs(SdioDrvIns *InstancePtr, const char *tag)
{
#if CONFIG_SDIO_UHS_TUNING_TRACE
	uint32_t base = InstancePtr->Config.BaseAddress;

	io_printf("[sdio_uhs] %s: clk=0x%04x hc1=0x%02x hc2=0x%04x psr=0x%08lx norm=0x%04x err=0x%04x blk_sz=0x%04x blk_cnt=%u xfer=0x%08lx at_ctrl=0x%08lx at_stat=0x%08lx tm=0x%04lx\n",
		  tag,
		  (unsigned)Sdio_ReadReg16(base, SDIO_CLK_CTRL_OFFSET),
		  (unsigned)Sdio_ReadReg8(base, SDIO_HOST_CTRL1_OFFSET),
		  (unsigned)Sdio_ReadReg16(base, SDIO_HOST_CTRL2_OFFSET),
		  (unsigned long)Sdio_ReadReg(base, SDIO_PRES_STATE_OFFSET),
		  (unsigned)Sdio_ReadReg16(base, SDIO_NORM_INTR_STS_OFFSET),
		  (unsigned)Sdio_ReadReg16(base, SDIO_ERR_INTR_STS_OFFSET),
		  (unsigned)Sdio_ReadReg16(base, SDIO_BLK_SIZE_OFFSET),
		  (unsigned)Sdio_ReadReg16(base, SDIO_BLK_CNT_OFFSET),
		  (unsigned long)Sdio_ReadReg(base, SDIO_XFER_MODE_OFFSET),
		  (unsigned long)Sdio_ReadReg(base, SDIO_AT_CTRL_R_OFFSET),
		  (unsigned long)Sdio_ReadReg(base, SDIO_AT_START_R_OFFSET),
		  (unsigned long)InstancePtr->TransferMode);
#else
	(void)InstancePtr;
	(void)tag;
#endif
}

static void Sdio_Drv_SetSdioUhsHostMode(SdioDrvIns *InstancePtr, uint32_t mode)
{
	uint16_t ctrl2;
	uint8_t host_ctrl1;

	ctrl2 = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL2_OFFSET);
	ctrl2 &= (uint16_t)(~SDIO_HC2_UHS_MODE_MASK);
	if (mode == SDIO_UHS_SPEED_MODE_SDR104) {
		ctrl2 |= SDIO_HC2_UHS_MODE_SDR104_MASK;
	} else {
		ctrl2 |= SDIO_HC2_UHS_MODE_SDR50_MASK;
	}
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL2_OFFSET, ctrl2);

	host_ctrl1 = Sdio_ReadReg8(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL1_OFFSET);
	host_ctrl1 |= SDIO_HC_SPEED_MASK;
	Sdio_WriteReg8(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL1_OFFSET, host_ctrl1);

	InstancePtr->Mode = mode;
}

static int32_t Sdio_Drv_ConfigSdioUhsMode(SdioDrvIns *InstancePtr, uint32_t mode)
{
	int32_t Status;
	uint8_t rev = 0U;
	uint8_t spec = 0U;
	uint8_t speed = 0U;
	uint8_t uhs = 0U;
	uint8_t support_bit;
	uint8_t speed_bits;
	const char *mode_name;

	if (mode == SDIO_UHS_SPEED_MODE_SDR104) {
		support_bit = SDIO_UHS_SDR104;
		speed_bits = SDIO_SPEED_SDR104;
		mode_name = "SDR104";
	} else {
		support_bit = SDIO_UHS_SDR50;
		speed_bits = SDIO_SPEED_SDR50;
		mode_name = "SDR50";
	}

	(void)Sd_Dev_SdioRWByte(InstancePtr, 0U, 0U, SDIO_CCCR_REV, 0U, &rev);
	(void)Sd_Dev_SdioRWByte(InstancePtr, 0U, 0U, SDIO_CCCR_SD_SPEC_REV, 0U, &spec);
	Status = Sd_Dev_SdioRWByte(InstancePtr, 0U, 0U, SDIO_CCCR_HIGHSPEED, 0U, &speed);
	if (Status != SDIO_SUCCESS) {
		io_printf("[sdio_uhs] read CCCR SPEED failed: %ld\n", (long)Status);
		return SDIO_FAILURE;
	}

	Status = Sd_Dev_SdioRWByte(InstancePtr, 0U, 0U, SDIO_CCCR_UHS, 0U, &uhs);
	if (Status != SDIO_SUCCESS) {
		io_printf("[sdio_uhs] read CCCR UHS failed: %ld\n", (long)Status);
		return SDIO_FAILURE;
	}

	io_printf("[sdio_uhs] target=%s CCCR rev=0x%02x spec=0x%02x speed=0x%02x uhs=0x%02x\n",
		  mode_name, (unsigned)rev, (unsigned)spec, (unsigned)speed, (unsigned)uhs);

	if ((uhs & support_bit) == 0U) {
		io_printf("[sdio_uhs] card does not advertise %s support\n", mode_name);
		return SDIO_FAILURE;
	}

	speed &= (uint8_t)(~SDIO_SPEED_BSS_MASK);
	speed |= speed_bits;
	Status = Sd_Dev_SdioRWByte(InstancePtr, 1U, 0U, SDIO_CCCR_HIGHSPEED, speed, NULL);
	if (Status != SDIO_SUCCESS) {
		io_printf("[sdio_uhs] write CCCR SPEED %s failed: %ld\n", mode_name, (long)Status);
		return SDIO_FAILURE;
	}

	Status = Sd_Dev_SdioRWByte(InstancePtr, 0U, 0U, SDIO_CCCR_HIGHSPEED, 0U, &speed);
	if (Status != SDIO_SUCCESS) {
		io_printf("[sdio_uhs] readback CCCR SPEED failed: %ld\n", (long)Status);
		return SDIO_FAILURE;
	}

	if ((speed & SDIO_SPEED_BSS_MASK) != speed_bits) {
		io_printf("[sdio_uhs] SPEED %s readback mismatch: speed=0x%02x\n",
			  mode_name, (unsigned)speed);
		return SDIO_FAILURE;
	}

	Sdio_Drv_SetSdioUhsHostMode(InstancePtr, mode);
	io_printf("[sdio_uhs] %s host_ctrl2=0x%04x host_ctrl1=0x%02x mode=%u\n",
		  mode_name,
		  (unsigned)Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL2_OFFSET),
		  (unsigned)Sdio_ReadReg8(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL1_OFFSET),
		  (unsigned)InstancePtr->Mode);

	return SDIO_SUCCESS;
}
static void Sdio_Drv_PrepareUhsTuningTransfer(SdioDrvIns *InstancePtr)
{
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress, SDIO_BLK_SIZE_OFFSET,
			 SDIO_TUNING_CMD_BLKSIZE);
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress, SDIO_BLK_CNT_OFFSET, 1U);
	InstancePtr->TransferMode = SDIO_TM_DAT_DIR_SEL_MASK;
	Sdio_Drv_DumpUhsTuneRegs(InstancePtr, "prepare tuning transfer");
}

static int32_t Sdio_Drv_ReadUhsTuningPattern(SdioDrvIns *InstancePtr)
{
	uint32_t word;
	uint32_t i;
	uint32_t j;
	uint8_t byte;
	uint32_t mismatch = 0U;
	uint32_t first_mismatch = SDIO_TUNING_CMD_BLKSIZE;
	uint8_t first_expected = 0U;
	uint8_t first_actual = 0U;
	int32_t Status;

	Sdio_Drv_DumpUhsTuneRegs(InstancePtr, "read tuning pattern begin");

	for (i = 0U; i < (SDIO_TUNING_CMD_BLKSIZE / 4U); i++) {
		word = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_BUF_DAT_PORT_OFFSET);
		if (i < 2U) {
			SDIO_UHS_TUNE_TRACE("[sdio_uhs] tuning data word[%lu]=0x%08lx\n",
					  (unsigned long)i, (unsigned long)word);
		}
		for (j = 0U; j < 4U; j++) {
			byte = (uint8_t)((word >> (j * 8U)) & 0xFFU);
			if (byte != Sdio_UhsTuningPattern4Bit[(i * 4U) + j]) {
				if (first_mismatch == SDIO_TUNING_CMD_BLKSIZE) {
					first_mismatch = (i * 4U) + j;
					first_expected = Sdio_UhsTuningPattern4Bit[first_mismatch];
					first_actual = byte;
				}
				mismatch++;
			}
		}
	}

	Status = Sdio_Drv_CheckTransferDone(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		io_printf("[sdio_uhs] tuning pattern TC failed status=%ld mismatch=%lu\n",
			  (long)Status, (unsigned long)mismatch);
		Sdio_Drv_DumpUhsTuneRegs(InstancePtr, "read tuning pattern tc fail");
		return SDIO_FAILURE;
	}

	if (mismatch != 0U) {
		io_printf("[sdio_uhs] tuning pattern mismatch count=%lu first_idx=%lu exp=0x%02x got=0x%02x\n",
			  (unsigned long)mismatch, (unsigned long)first_mismatch,
			  (unsigned)first_expected, (unsigned)first_actual);
		return SDIO_FAILURE;
	}

	SDIO_UHS_TUNE_TRACE("[sdio_uhs] tuning pattern ok\n");
	return SDIO_SUCCESS;
}

static int32_t Sdio_Drv_SdioUhsSoftTuning(SdioDrvIns *InstancePtr)
{
	int32_t Status;
	uint16_t reg16;
	uint32_t reg32;
	uint32_t phase;
	uint32_t scan_index;
	int32_t best_phase = -1;
	uint32_t valid_count = 0U;
	uint32_t cmd_fail_count = 0U;
	uint32_t pattern_fail_count = 0U;
	uint32_t current_start = 0U;
	uint32_t current_len = 0U;
	uint32_t longest_start = 0U;
	uint32_t longest_len = 0U;
	uint32_t current_last = 0U;

	io_printf("[sdio_uhs] soft tuning enter max_phase=%lu scan_start=%lu scan_count=%lu reverse=%u\n",
		  (unsigned long)SDIO_UHS_TUNE_MAX_PHASE,
		  (unsigned long)SDIO_UHS_TUNE_SCAN_START,
		  (unsigned long)SDIO_UHS_TUNE_SCAN_COUNT,
		  (unsigned)SDIO_UHS_TUNE_SCAN_REVERSE);
	Sdio_Drv_DumpUhsTuneRegs(InstancePtr, "soft tuning enter");

	reg16 = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_CLK_CTRL_OFFSET);
	reg16 &= (uint16_t)(~SDIO_CC_SD_CLK_EN_MASK);
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress, SDIO_CLK_CTRL_OFFSET, reg16);
	Sdio_Drv_DumpUhsTuneRegs(InstancePtr, "sd clock disabled");

	reg16 = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL2_OFFSET);
	reg16 &= (uint16_t)(~SDIO_HC2_SAMP_CLK_SEL_MASK);
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL2_OFFSET, reg16);

	Sdio_Drv_PrepareUhsTuningTransfer(InstancePtr);

	reg32 = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_AT_CTRL_R_OFFSET);
	reg32 |= SDIO_SW_TUNE_EN_BIT;
	Sdio_WriteReg(InstancePtr->Config.BaseAddress, SDIO_AT_CTRL_R_OFFSET, reg32);

	reg32 = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_AT_START_R_OFFSET);
	reg32 &= ~0xFFU;
	Sdio_WriteReg(InstancePtr->Config.BaseAddress, SDIO_AT_START_R_OFFSET, reg32);

	reg16 = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_CLK_CTRL_OFFSET);
	reg16 |= SDIO_CC_SD_CLK_EN_MASK;
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress, SDIO_CLK_CTRL_OFFSET, reg16);
	(void)sdio_Sleep(1U);
	Sdio_Drv_DumpUhsTuneRegs(InstancePtr, "soft tuning configured");

#if (SDIO_UHS_TUNE_SCAN_REVERSE != 0U)
	for (scan_index = 0U; scan_index < SDIO_UHS_TUNE_SCAN_COUNT; scan_index++) {
		phase = SDIO_UHS_TUNE_SCAN_START - scan_index;
#else
	for (scan_index = 0U; scan_index < SDIO_UHS_TUNE_SCAN_COUNT; scan_index++) {
		phase = SDIO_UHS_TUNE_SCAN_START + scan_index;
#endif
		if (phase > SDIO_UHS_TUNE_MAX_PHASE) {
			break;
		}
		reg32 = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_AT_START_R_OFFSET);
		reg32 = (reg32 & ~0xFFU) | phase;
		Sdio_WriteReg(InstancePtr->Config.BaseAddress, SDIO_AT_START_R_OFFSET, reg32);
		(void)sdio_Sleep(20U);

		SDIO_UHS_TUNE_TRACE("[sdio_uhs] phase %lu scan=%lu/%lu start at_stat=0x%08lx\n",
				  (unsigned long)phase, (unsigned long)scan_index,
				  (unsigned long)SDIO_UHS_TUNE_SCAN_COUNT,
				  (unsigned long)Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_AT_START_R_OFFSET));

		Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD19, 0U, 1U);
		if (Status != SDIO_SUCCESS) {
			cmd_fail_count++;
			io_printf("[sdio_uhs] phase %lu CMD19 failed status=%ld cmd_fail=%lu\n",
				  (unsigned long)phase, (long)Status,
				  (unsigned long)cmd_fail_count);
		} else {
			Status = Sdio_Drv_ReadUhsTuningPattern(InstancePtr);
			if (Status != SDIO_SUCCESS) {
				pattern_fail_count++;
				io_printf("[sdio_uhs] phase %lu pattern failed pattern_fail=%lu\n",
					  (unsigned long)phase,
					  (unsigned long)pattern_fail_count);
			}
		}
		if (Status == SDIO_SUCCESS) {
			valid_count++;
			SDIO_UHS_TUNE_TRACE("[sdio_uhs] phase %lu valid valid_count=%lu\n",
					  (unsigned long)phase, (unsigned long)valid_count);
			if (current_len == 0U) {
				current_start = phase;
				current_last = phase;
				current_len++;
			} else if (((SDIO_UHS_TUNE_SCAN_REVERSE != 0U) &&
				    (phase + 1U == current_last)) ||
				   ((SDIO_UHS_TUNE_SCAN_REVERSE == 0U) &&
				    (phase == current_last + 1U))) {
				current_last = phase;
				current_len++;
			} else {
				if (current_len > longest_len) {
					longest_start = current_start;
					longest_len = current_len;
				}
				current_start = phase;
				current_last = phase;
				current_len = 1U;
			}
			(void)Sdio_Drv_Reset(InstancePtr, SDIO_SWRST_DAT_LINE_MASK);
		} else {
			(void)Sdio_Drv_Reset(InstancePtr,
					    SDIO_SWRST_CMD_LINE_MASK | SDIO_SWRST_DAT_LINE_MASK);
			Sdio_Drv_PrepareUhsTuningTransfer(InstancePtr);
			Sdio_Drv_DumpUhsTuneRegs(InstancePtr, "phase reset done");
			if (current_len > longest_len) {
				longest_start = current_start;
				longest_len = current_len;
			}
			current_len = 0U;
		}
	}

	if (current_len > longest_len) {
		longest_start = current_start;
		longest_len = current_len;
	}

	if (valid_count == 0U) {
		io_printf("[sdio_uhs] soft tuning failed: no valid phase cmd_fail=%lu pattern_fail=%lu\n",
			  (unsigned long)cmd_fail_count, (unsigned long)pattern_fail_count);
		return SDIO_FAILURE;
	}

#if (SDIO_UHS_TUNE_SCAN_REVERSE != 0U)
	best_phase = (int32_t)(longest_start - ((longest_len - 1U) / 2U));
#else
	best_phase = (int32_t)(longest_start + ((longest_len - 1U) / 2U));
#endif
	reg32 = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_AT_START_R_OFFSET);
	reg32 = (reg32 & ~0xFFU) | (uint32_t)best_phase;
	Sdio_WriteReg(InstancePtr->Config.BaseAddress, SDIO_AT_START_R_OFFSET, reg32);

	InstancePtr->current_ph_code = (uint8_t)best_phase;
	InstancePtr->max_ph_code = (uint8_t)longest_start;
	io_printf("[sdio_uhs] soft tuning ok: best=%ld window_start=%lu window_len=%lu valid=%lu cmd_fail=%lu pattern_fail=%lu scan_count=%lu\n",
		  (long)best_phase, (unsigned long)longest_start,
		  (unsigned long)longest_len, (unsigned long)valid_count,
		  (unsigned long)cmd_fail_count, (unsigned long)pattern_fail_count,
		  (unsigned long)SDIO_UHS_TUNE_SCAN_COUNT);

	return SDIO_SUCCESS;
}

int32_t Sdio_Drv_RunSdioUhsTuning(SdioDrvIns *InstancePtr)
{
	int32_t Status;

	InstancePtr->IsTuningDone = 0U;

#if (CONFIG_SDIO_UHS_TUNING_MODE == SDIO_UHS_TUNING_HW)
	io_printf("[sdio_uhs] run hardware tuning\n");
	Status = Sdio_Drv_Execute_Tuning(InstancePtr);
#else
	io_printf("[sdio_uhs] run software tuning\n");
	Status = Sdio_Drv_SdioUhsSoftTuning(InstancePtr);
#endif
	if (Status != SDIO_SUCCESS) {
		io_printf("[sdio_uhs] tuning failed: mode=%u status=%ld hc2=0x%04x at_ctrl=0x%08lx at_stat=0x%08lx\n",
			  (unsigned)CONFIG_SDIO_UHS_TUNING_MODE, (long)Status,
			  (unsigned)Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL2_OFFSET),
			  (unsigned long)Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_AT_CTRL_R_OFFSET),
			  (unsigned long)Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_AT_START_R_OFFSET));
		return SDIO_FAILURE;
	}

	(void)Sdio_Drv_Reset(InstancePtr,
		    SDIO_SWRST_CMD_LINE_MASK | SDIO_SWRST_DAT_LINE_MASK);
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_NORM_INTR_STS_OFFSET, SDIO_NORM_INTR_ALL_MASK);
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_ERR_INTR_STS_OFFSET, SDIO_ERROR_INTR_ALL_MASK);
	io_printf("[sdio_uhs] tuning cleanup done: psr=0x%08lx norm=0x%04x err=0x%04x hc2=0x%04x\n",
		  (unsigned long)Sdio_ReadReg(InstancePtr->Config.BaseAddress,
			  SDIO_PRES_STATE_OFFSET),
		  (unsigned)Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
			  SDIO_NORM_INTR_STS_OFFSET),
		  (unsigned)Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
			  SDIO_ERR_INTR_STS_OFFSET),
		  (unsigned)Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
			  SDIO_HOST_CTRL2_OFFSET));
	InstancePtr->IsTuningDone = 1U;
	io_printf("[sdio_uhs] tuning complete gate open: mode=%u phase=%u max_phase=%u\n",
		  (unsigned)CONFIG_SDIO_UHS_TUNING_MODE,
		  (unsigned)InstancePtr->current_ph_code,
		  (unsigned)InstancePtr->max_ph_code);

	return SDIO_SUCCESS;
}

static int32_t Sdio_Drv_ConfigSdioIoBus(SdioDrvIns *InstancePtr)
{
	int32_t Status;
	uint8_t reg_val = 0U;
	uint8_t bus_if_val = 0U;
	uint8_t hs_val = 0U;
	uint8_t host_ctrl1;

	Status = Sd_Dev_SdioRWByte(InstancePtr, 0U, 0U, SDIO_CCCR_BUS_IF, 0U, &reg_val);
	if (Status != SDIO_SUCCESS) {
		io_printf("[sdio_init] read CCCR BUS_IF failed: %ld\n", (long)Status);
		return SDIO_FAILURE;
	}

	reg_val &= (uint8_t)(~SDIO_BUS_WIDTH_MASK);
	reg_val |= SDIO_BUS_WIDTH_4BIT;
	Status = Sd_Dev_SdioRWByte(InstancePtr, 1U, 0U, SDIO_CCCR_BUS_IF, reg_val, &reg_val);
	if (Status != SDIO_SUCCESS) {
		io_printf("[sdio_init] write CCCR BUS_IF failed: %ld\n", (long)Status);
		return SDIO_FAILURE;
	}

	host_ctrl1 = Sdio_ReadReg8(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL1_OFFSET);
	host_ctrl1 |= SDIO_HC_BUS_WIDTH_4;
	Sdio_WriteReg8(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL1_OFFSET, host_ctrl1);
	InstancePtr->BusWidth = SDIO_4_BIT_WIDTH;

	Status = Sd_Dev_SdioRWByte(InstancePtr, 0U, 0U, SDIO_CCCR_HIGHSPEED, 0U, &reg_val);
	if ((Status == SDIO_SUCCESS) && ((reg_val & SDIO_SPEED_SHS) != 0U) &&
	    (InstancePtr->expectMhz >= 50U)) {
		reg_val |= SDIO_SPEED_EHS;
		Status = Sd_Dev_SdioRWByte(InstancePtr, 1U, 0U, SDIO_CCCR_HIGHSPEED, reg_val, &reg_val);
		if (Status != SDIO_SUCCESS) {
			io_printf("[sdio_init] write CCCR HIGHSPEED failed: %ld\n", (long)Status);
			return SDIO_FAILURE;
		}

		host_ctrl1 = Sdio_ReadReg8(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL1_OFFSET);
		host_ctrl1 |= SDIO_HC_SPEED_MASK;
		Sdio_WriteReg8(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL1_OFFSET, host_ctrl1);
		InstancePtr->Mode = SDIO_HIGH_SPEED_MODE;
	}

	(void)Sd_Dev_SdioRWByte(InstancePtr, 0U, 0U, SDIO_CCCR_BUS_IF, 0U, &bus_if_val);
	(void)Sd_Dev_SdioRWByte(InstancePtr, 0U, 0U, SDIO_CCCR_HIGHSPEED, 0U, &hs_val);

	io_printf("[sdio_init] SDIO bus configured: BUS_IF=0x%02x HIGHSPEED=0x%02x host_ctrl1=0x%02x mode=%u clk=%lu\n",
		      (unsigned)bus_if_val,
		      (unsigned)hs_val,
		      (unsigned)Sdio_ReadReg8(InstancePtr->Config.BaseAddress, SDIO_HOST_CTRL1_OFFSET),
		      (unsigned)InstancePtr->Mode,
		      (unsigned long)InstancePtr->BusSpeed);

	return SDIO_SUCCESS;
}

/*****************************************************************************/
/**
* @brief
* This function performs SD read in polled mode.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	Arg is the address passed by the user that is to be sent as
* 		argument along with the command.
* @param	BlkCnt - Block count passed by the user.
* @param	Buff - Pointer to the data buffer for a DMA transfer.
*
* @return
* 		- SDIO_SUCCESS if initialization was successful
* 		- SDIO_FAILURE if failure - could be because another transfer
* 		is in progress or command or data inhibit is set
*
******************************************************************************/
int32_t Sdio_Drv_Read(SdioDrvIns *InstancePtr, uint32_t Arg, uint32_t BlkCnt, uint8_t *Buff)
{
	int32_t Status;

	if ((BlkCnt * InstancePtr->BlkSize) > (SDIO_ADMA_DESC_TABLE_COUNT * SDIO_DESC_MAX_LENGTH)) {
#ifdef SDIO_DEBUG
		xil_printf("Max ADMA descriptor table length exceeded\n");
#endif
		return SDIO_FAILURE;
	}

	Sdio_Drv_SetupReadDma(InstancePtr, (uint16_t)BlkCnt, (uint16_t)InstancePtr->BlkSize, Buff);

	if (BlkCnt == 1U) {
		/* Send single block read command */
		Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD17, Arg, BlkCnt);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
		}
	} else {
		/* Send multiple blocks read command */
		Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD18, Arg, BlkCnt);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
		}
	}

	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function performs SD write in polled mode.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	Arg is the address passed by the user that is to be sent as
* 		argument along with the command.
* @param	BlkCnt - Block count passed by the user.
* @param	Buff - Pointer to the data buffer for a DMA transfer.
*
* @return
* 		- SDIO_SUCCESS if initialization was successful
* 		- SDIO_FAILURE if failure - could be because another transfer
* 		is in progress or command or data inhibit is set
*
******************************************************************************/
int32_t Sdio_Drv_Write(SdioDrvIns *InstancePtr, uint32_t Arg, uint32_t BlkCnt, const uint8_t *Buff)
{
	int32_t Status;

	if ((BlkCnt * InstancePtr->BlkSize) > (SDIO_ADMA_DESC_TABLE_COUNT * SDIO_DESC_MAX_LENGTH)) {
#ifdef SDIO_DEBUG
		xil_printf("Max ADMA descriptor table length exceeded\n");
#endif
		return SDIO_FAILURE;
        }

	Sdio_Drv_SetupWriteDma(InstancePtr, (uint16_t)BlkCnt, (uint16_t)InstancePtr->BlkSize, Buff);

	if (BlkCnt == 1U) {
		/* Send single block write command */
		Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD24, Arg, BlkCnt);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
		}
	} else {
		/* Send multiple blocks write command */
		Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD25, Arg, BlkCnt);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
		}
	}

	return Status;
}

int32_t Sdio_Drv_CheckSdioDetect(SdioDrvIns *InstancePtr)
{
	uint16_t StatusReg;
	int32_t Status;
	io_printf("Sdio_Drv_CheckSdioDetect\n");
	if (InstancePtr->IsBusy == FALSE) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}
	
	StatusReg = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
				SDIO_NORM_INTR_STS_OFFSET);
	if ((StatusReg & SDIO_INTR_ERR_MASK) != 0U) {
		/* Write to clear error bits */
		Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
				SDIO_ERR_INTR_STS_OFFSET,
				SDIO_ERROR_INTR_ALL_MASK);
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	if ((StatusReg & SDIO_INTR_CARD_INSRT_MASK) != 0U) {
        io_printf("Sdio card insert!\n");
    	/* Write to clear bit */
    	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
    			SDIO_NORM_INTR_STS_OFFSET, SDIO_INTR_CARD_INSRT_MASK);
	}
	
	if ((StatusReg & SDIO_INTR_CARD_REM_MASK) != 0U) {
        io_printf("Sdio card remove!\n");
    	/* Write to clear bit */
    	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
    			SDIO_NORM_INTR_STS_OFFSET, SDIO_INTR_CARD_REM_MASK);
	}


	InstancePtr->IsBusy = FALSE;

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function is used to check for the transfer complete.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return
* 		- SDIO_SUCCESS if transfer was successful
* 		- SDIO_FAILURE if failure
* 		- XST_DEVICE_BUSY - if the transfer is still in progress
*
******************************************************************************/
int32_t Sdio_Drv_CheckTransferComplete(SdioDrvIns *InstancePtr)
{
	uint16_t StatusReg;
	int32_t Status;

	if (InstancePtr->IsBusy == FALSE) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/*
	 * Check for transfer complete
	 */
	StatusReg = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
				SDIO_NORM_INTR_STS_OFFSET);
	if ((StatusReg & SDIO_INTR_ERR_MASK) != 0U) {
		/* Write to clear error bits */
		Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
				SDIO_ERR_INTR_STS_OFFSET,
				SDIO_ERROR_INTR_ALL_MASK);
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	if ((StatusReg & SDIO_INTR_TC_MASK) == 0U) {
		Status = SDIO_DEVICE_BUSY;
		goto RETURN_PATH;
	}

	/* Write to clear bit */
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_NORM_INTR_STS_OFFSET, SDIO_INTR_TC_MASK);

	InstancePtr->IsBusy = FALSE;

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
*
* @brief
* Identify type of card using CMD0 + CMD1 sequence
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
*
******************************************************************************/
int32_t Sdio_Drv_IdentifyCard(SdioDrvIns *InstancePtr)
{
	int32_t Status;

	if ((InstancePtr->HC_Version == SDIO_HC_SPEC_V3) &&
			((InstancePtr->Host_Caps & SDIO_CAPS_SLOT_TYPE_MASK)
			== SDIO_CAPS_EMB_SLOT)) {
		InstancePtr->CardType = SDIO_CHIP_EMMC;
		Status = SDIO_SUCCESS;
		goto RETURN_PATH;
	}

	/* 74 CLK delay after card is powered up, before the first command. */
	sdio_Sleep(SDIO_INIT_DELAY);

	/* CMD0 no response expected */
	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD0, 0U, 0U);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Assume MMC/EMMC */
	InstancePtr->CardType = SDIO_CARD_MMC;
	/* Host High Capacity support & High voltage window */
	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD1,
			SDIO_ACMD41_HCS | SDIO_CMD1_HIGH_VOL, 0U);

	if (Status == SDIO_SUCCESS) {
		InstancePtr->CardType = SDIO_CARD_MMC;
		Status = SDIO_SUCCESS;
	} else {
		InstancePtr->CardType = SDIO_CARD_SDIO;
	}

	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_NORM_INTR_STS_OFFSET, SDIO_NORM_INTR_ALL_MASK);
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_ERR_INTR_STS_OFFSET, SDIO_ERROR_INTR_ALL_MASK);

	Status = Sdio_Drv_Reset(InstancePtr, SDIO_SWRST_CMD_LINE_MASK);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	} else if (InstancePtr->CardType == SDIO_CARD_MMC) {
		goto RETURN_PATH;
	}

	/* Assume SDIO */
	InstancePtr->CardType = SDIO_CARD_SDIO;
	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD5, 0U, 0U);
	if (Status == SDIO_SUCCESS) {
		InstancePtr->CardType = SDIO_CARD_SDIO;
		Status = SDIO_SUCCESS;
		goto CLEAR_AND_RESET;
	}

	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD55, 0U, 0U);
	if (Status == SDIO_SUCCESS) {
		InstancePtr->CardType = SDIO_CARD_SD;
		goto CLEAR_AND_RESET;
	}

	InstancePtr->CardType = 0U;
	Status = SDIO_ERR_NO_CARD;
	goto RETURN_PATH;

CLEAR_AND_RESET:
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_NORM_INTR_STS_OFFSET, SDIO_NORM_INTR_ALL_MASK);
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_ERR_INTR_STS_OFFSET, SDIO_ERROR_INTR_ALL_MASK);

	Status = Sdio_Drv_Reset(InstancePtr, SDIO_SWRST_CMD_LINE_MASK);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH ;
	}

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* SD initialization is done in this function
*
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return
* 		- SDIO_SUCCESS if initialization was successful
* 		- SDIO_FAILURE if failure - could be because
* 			a) SD is already initialized
* 			b) There is no card inserted
* 			c) One of the steps (commands) in the
			   initialization cycle failed
*
* @note		This function initializes the SD card by following its
*		initialization and identification state diagram.
*		CMD0 is sent to reset card.
*		CMD8 and ACDM41 are sent to identify voltage and
*		high capacity support
*		CMD2 and CMD3 are sent to obtain Card ID and
*		Relative card address respectively.
*		CMD9 is sent to read the card specific data.
*
******************************************************************************/
int32_t Sdio_Drv_SdCardInitialize(SdioDrvIns *InstancePtr)
{
	int32_t Status;

#ifndef UHS_MODE_ENABLE
	//InstancePtr->Config.BusWidth = SDIO_WIDTH_4;
	//InstancePtr->Config.BusWidth = SDIO_WIDTH_1;
#endif

	Status = Sdio_Drv_SdCardEnum(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	//if(PLAT_getChipVersion()==0)
	{
		Status = Sdio_Drv_SdModeInit(InstancePtr);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	}

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;

}

/*****************************************************************************/
/**
* @brief
* Mmc initialization is done in this function
*
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return
* 		- SDIO_SUCCESS if initialization was successful
* 		- SDIO_FAILURE if failure - could be because
* 			a) MMC is already initialized
* 			b) There is no card inserted
* 			c) One of the steps (commands) in the initialization
*			   cycle failed
* @note 	This function initializes the SD card by following its
*		initialization and identification state diagram.
*		CMD0 is sent to reset card.
*		CMD1 sent to identify voltage and high capacity support
*		CMD2 and CMD3 are sent to obtain Card ID and
*		Relative card address respectively.
*		CMD9 is sent to read the card specific data.
*
******************************************************************************/
int32_t Sdio_Drv_MmcCardInitialize(SdioDrvIns *InstancePtr)
{
	int32_t Status;

	Status = Sdio_Drv_MmcCardEnum(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	if (((InstancePtr->CardType == SDIO_CARD_MMC) &&
				(InstancePtr->Card_Version > CSD_SPEC_VER_3)) &&
				(InstancePtr->HC_Version == SDIO_HC_SPEC_V2)) {
		Status = Sdio_Drv_MmcModeInit(InstancePtr);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	} else if (((InstancePtr->CardType == SDIO_CARD_MMC) &&
				(InstancePtr->Card_Version > CSD_SPEC_VER_3)) &&
				(InstancePtr->HC_Version == SDIO_HC_SPEC_V6)) {
		InstancePtr->CardType = SDIO_CHIP_EMMC;
		Status = Sdio_Drv_EmmcModeInit(InstancePtr);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	} else if (InstancePtr->CardType == SDIO_CHIP_EMMC) {
		Status = Sdio_Drv_EmmcModeInit(InstancePtr);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	} else {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;

	}

	if (InstancePtr->Mode != SDIO_DDR52_MODE && InstancePtr->Mode != SDIO_HS400_MODE) {
		Status = Sd_Dev_SetBlkSize(InstancePtr, SDIO_BLK_SIZE_512_MASK);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	} else {
		Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
				SDIO_BLK_SIZE_OFFSET, SDIO_BLK_SIZE_512_MASK);
		InstancePtr->BlkSize = SDIO_BLK_SIZE_512_MASK;
	}

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

void atdl_delay_dc(uint32_t value)
{
    ATDL_CFG *atdlreg;
    uint32_t tmp;
    atdlreg = (ATDL_CFG *)&tmp;

    tmp = io_in32((uint32_t)(0x62012300 + 0x10));
    // io_printf("atdl_delay_dc1 atdlreg = %d\n",tmp);

    if(value)
    {
        tmp = tmp | value;
    }
    else
    {
        tmp = tmp & (~(uint32_t)1);
    }
    io_out32((uint32_t)(0x62012300 + 0x10), tmp);

    tmp = io_in32((uint32_t)(0x62012300 + 0x10));
    // io_printf("atdl_delay_dc2 atdlreg = %d\n",tmp);
    return;
}
void smpldl_delay_dc(uint32_t value)
{
    SMPLDL_CFG *atdlreg;
    uint32_t tmp;
    atdlreg = (SMPLDL_CFG *)&tmp;

    tmp = io_in32((uint32_t)(0x62012300 + 0x0C));
    // io_printf("smpldl_delay_dc1 smpdlreg = %d\n",tmp);

    if(value)
    {
        tmp = tmp | value;
    }
    else
    {
        tmp = tmp & (~(uint32_t)1);
    }
    io_out32((uint32_t)(0x62012300 + 0x0C), tmp);

    tmp = io_in32((uint32_t)(0x62012300 + 0x0C));
    // io_printf("smpldl_delay_dc2 smpdlreg = %d\n",tmp);
    return;
}

void clkdl_delay_dc(uint32_t value)
{
    CLKDL_CFG *clkdlreg;
    uint32_t tmp;
    clkdlreg = (CLKDL_CFG *)&tmp;

    tmp = io_in32((uint32_t)(0x62012300 + 0x4));
    // io_printf("clkdl_delay_dc1 clkdlreg = %d\n",tmp);

    if(value)
    {
        tmp = tmp | value;
    }
    else
    {
        tmp = tmp & (~(uint32_t)1);
    }
    io_out32((uint32_t)(0x62012300 + 0x4), tmp);

    tmp = io_in32((uint32_t)(0x62012300 + 0x4));
    // io_printf("clkdl_delay_dc2 clkdlreg = %d\n",tmp);
    return;
}

int32_t Sdio_Drv_SdioCardInitialize(SdioDrvIns *InstancePtr)
{
	int32_t Status;
	uint32_t RespOCR;
	uint8_t CardReady = 0U;
	uint8_t NumOfFn;
	uint8_t S18A;
	uint8_t MemPresent = 0U;
	uint32_t Count = 50U;

	/* Loop until card ready */
	do {
		Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD5,
				SDIO_SDIO_OCR_S18 | SDIO_SDIO_OCR_VOL_PAT, 0U);
		if ((Status != SDIO_SUCCESS) && (Status != SDIO_CT_ERROR)) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}

		if (Status == SDIO_CT_ERROR) {
			Status = Sdio_Drv_Reset(InstancePtr, SDIO_SWRST_CMD_LINE_MASK);
			if (Status != SDIO_SUCCESS) {
				Status = SDIO_FAILURE;
				goto RETURN_PATH ;
			}
		}

		RespOCR = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_RESP0_OFFSET);
		CardReady = (RespOCR & SDIO_SDIO_CARD_READY) >> SDIO_SDIO_CARD_READY_SHIFT;
		MemPresent = (RespOCR & SDIO_SDIO_MEM_PRESET) >> SDIO_SDIO_MEM_PRESET_SHIFT;
		NumOfFn = (RespOCR & SDIO_SDIO_NUM_OF_FN) >> SDIO_SDIO_NUM_OF_FN_SHIFT;
		S18A = (RespOCR & SDIO_SDIO_OCR_S18) >> SDIO_SDIO_OCR_S18_SHIFT;
		if (CardReady) {
			break;
		}
	} while (Count--);

	// io_printf("Sdio_ card wait ready done!\n");
	if (!CardReady) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	if (!RespOCR || !NumOfFn) {
		/* Wheather it has mem */
		if (!MemPresent) {
			goto INIT_IO;
		}
	}

INIT_MEM:
	/* Do mem init */
	// TODO: INIT_MEM, send ACMD41... according to spec

INIT_IO:
	/* Error if the card has no mem or io func */
	if (!CardReady && !MemPresent) {
		// TODO: goto inactive state, send CMD15 RCA=0... according to spec
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	if (S18A) {
#if 0
	InstancePtr->Switch1v8 = 1U;
	Status = Sdio_Drv_Switch_Voltage(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}
#endif
	}

	/* If the card has mem, get card id */
	if (MemPresent) {
		Status = Sdio_Drv_GetCardId(InstancePtr);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
		io_printf("Sdio_ card get id!  [%x:%x:%x:%x]\n", 
		    InstancePtr->CardID[0],InstancePtr->CardID[1], InstancePtr->CardID[2], InstancePtr->CardID[3]);
	}

	/* Set or get relative card address */
	do {
		Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD3, 0U, 0U);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}

		/*
		 * Relative card address is stored as the upper 16 bits
		 * This is to avoid shifting when sending commands
		 */
		Status = Sdio_WaitForEvent(InstancePtr->Config.BaseAddress + SDIO_RESP0_OFFSET, 0xFFFF0000, 0U, 1U);
		if (Status != SDIO_SUCCESS) {
			InstancePtr->RelCardAddr = Sdio_ReadReg(InstancePtr->Config.BaseAddress,
					SDIO_RESP0_OFFSET) & 0xFFFF0000U;
			break;
		}
		Count = Count - 1U;
	} while (Count != 0U);

        // io_printf("Sdio_ set relative addr \n"); 
	if (Count == 0U) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	Status = Sd_Dev_Select_Card(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	Status = Sdio_Drv_ConfigSdioIoBus(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	if (InstancePtr->expectMhz == 200U) {
		Status = Sdio_Drv_ConfigSdioUhsMode(InstancePtr, SDIO_UHS_SPEED_MODE_SDR104);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
		InstancePtr->BusSpeed = SD_CLK_200_MHZ;
		Sdio_Drv_changeInputClock(InstancePtr, SD_CLK_600_MHZ);
	} else if (InstancePtr->expectMhz == 100U) {
		Status = Sdio_Drv_ConfigSdioUhsMode(InstancePtr, SDIO_UHS_SPEED_MODE_SDR50);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
		InstancePtr->BusSpeed = SD_CLK_100_MHZ;
		Sdio_Drv_changeInputClock(InstancePtr, SD_CLK_200_MHZ);
	} else if (InstancePtr->expectMhz == 50U) {
		InstancePtr->BusSpeed = SD_CLK_50_MHZ;
		Sdio_Drv_changeInputClock(InstancePtr, SD_CLK_200_MHZ);
	} else if (InstancePtr->expectMhz == 40U) {
		InstancePtr->BusSpeed = SD_CLK_40_MHZ;
		Sdio_Drv_changeInputClock(InstancePtr, SD_CLK_200_MHZ);
	} else if (InstancePtr->expectMhz == 30U) {
		InstancePtr->BusSpeed = SD_CLK_30_MHZ;
		Sdio_Drv_changeInputClock(InstancePtr, SD_CLK_600_MHZ);
	} else if (InstancePtr->expectMhz == 20U) {
		InstancePtr->BusSpeed = SD_CLK_20_MHZ;
		Sdio_Drv_changeInputClock(InstancePtr, SD_CLK_200_MHZ);
	} else if (InstancePtr->expectMhz == 15U) {
		InstancePtr->BusSpeed = SD_CLK_15_MHZ;
		Sdio_Drv_changeInputClock(InstancePtr, SD_CLK_600_MHZ);
	} else if (InstancePtr->expectMhz == 12U) {
		InstancePtr->BusSpeed = SD_CLK_12P5_MHZ;
		Sdio_Drv_changeInputClock(InstancePtr, SD_CLK_200_MHZ);
	} else {
		InstancePtr->BusSpeed = SD_CLK_25_MHZ;
		Sdio_Drv_changeInputClock(InstancePtr, SD_CLK_200_MHZ);
	}
#if 0
	if (InstancePtr->expectMhz == 200U)  {	
		clkdl_delay_dc(1);
		smpldl_delay_dc(1);
		atdl_delay_dc(1);
	}
#endif
	Status = Sd_Dev_Change_ClkFreq(InstancePtr, InstancePtr->BusSpeed);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}
	/* DW 芯片: 支持 VIO 1.8V / 100MHz, 但不支持 tuning, 直接以目标频率运行 */
	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function checks if the card is present or not.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_CheckCardDetect(SdioDrvIns *InstancePtr)
{
	uint32_t PresentStateReg;
	int32_t Status;

	if ((InstancePtr->HC_Version == SDIO_HC_SPEC_V3) &&
				((InstancePtr->Host_Caps & SDIO_CAPS_SLOT_TYPE_MASK)
				== SDIO_CAPS_EMB_SLOT)) {
		Status = SDIO_SUCCESS;
		goto RETURN_PATH;
	}

	if(InstancePtr->Config.CardDetect != 0U) {
		/*
		 * Check the present state register to make sure
		 * card is inserted and detected by host controller
		 */
		PresentStateReg = Sdio_ReadReg(InstancePtr->Config.BaseAddress,
				SDIO_PRES_STATE_OFFSET);
		if ((PresentStateReg & SDIO_PSR_CARD_INSRT_MASK) == 0U)	{
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	}

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function sends CMD0 to reset the card.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_CardReset(SdioDrvIns *InstancePtr)
{
	int32_t Status;

	/* CMD0 no response expected */
	Status = Sdio_Drv_CmdTransfer(InstancePtr, (uint32_t)CMD0, 0U, 0U);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
	}

	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function sends command to get the card interface details.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_CardIfCond(SdioDrvIns *InstancePtr)
{
	uint32_t RespOCR;
	int32_t Status;

	/*
	 * CMD8; response expected
	 * 0x1AA - Supply Voltage 2.7 - 3.6V and AA is pattern
	 */
	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD8,
			SDIO_CMD8_VOL_PATTERN, 0U);
	if ((Status != SDIO_SUCCESS) && (Status != SDIO_CT_ERROR)) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	if (Status == SDIO_CT_ERROR) {
		Status = Sdio_Drv_Reset(InstancePtr, SDIO_SWRST_CMD_LINE_MASK);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH ;
		}
	}

	RespOCR = Sdio_ReadReg(InstancePtr->Config.BaseAddress,
						SDIO_RESP0_OFFSET);
	if (RespOCR != SDIO_CMD8_VOL_PATTERN) {
		InstancePtr->Card_Version = SDIO_SD_VER_1_0;
	} else {
		InstancePtr->Card_Version = SDIO_SD_VER_2_0;
	}
    // io_printf("Sdio_Drv_CardIfCond Card_Version:%d\r\n",InstancePtr->Card_Version);
	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function sends command to get the card operating condition.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_CardOpCond(SdioDrvIns *InstancePtr)
{
	uint32_t RespOCR;
	int32_t Status;
	uint32_t Arg;
	uint32_t Count = 10000U;

	/* Send ACMD41 while card is still busy with power up */
	do {
		if (InstancePtr->CardType == SDIO_CARD_SD) {
			Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD55, 0U, 0U);
			if (Status != SDIO_SUCCESS) {
				Status = SDIO_FAILURE;
				goto RETURN_PATH;
			}

			Arg = SDIO_ACMD41_HCS | SDIO_ACMD41_3V3 | (0x1FFU << 15U);
			/* Request 1.8V signaling only when SD UHS support is enabled. */
			#if SD_UHS_MODE_ENABLE
			if ((InstancePtr->HC_Version == SDIO_HC_SPEC_V3) &&
				(InstancePtr->Config.BusWidth == SDIO_WIDTH_8)) {
				Arg |= SDIO_OCR_S18;
			} else if (InstancePtr->HC_Version == SDIO_HC_SPEC_V6) {
				Arg |= SDIO_OCR_S18;
			}
			#endif

			/* 0x40300000 - Host High Capacity support & 3.3V window */
			Status = Sdio_Drv_CmdTransfer(InstancePtr, ACMD41,
					Arg, 0U);
		} else {
			/* Send CMD1 while card is still busy with power up */
			Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD1,
					SDIO_ACMD41_HCS | SDIO_CMD1_HIGH_VOL, 0U);
		}
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}

		/* Response with card capacity */
		Status = Sdio_WaitForEvent(InstancePtr->Config.BaseAddress + SDIO_RESP0_OFFSET, SDIO_RESPOCR_READY, SDIO_RESPOCR_READY, 1000U);
		if (Status == SDIO_SUCCESS) {
			RespOCR = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_RESP0_OFFSET);
			break;
		}
		Count = Count - 1U;
	} while (Count != 0U);

	if (Count == 0U) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}
    // io_printf("RespOCR=0x%x\n",RespOCR);
	/* Update HCS support flag based on card capacity response */
	if ((RespOCR & SDIO_ACMD41_HCS) != 0U) {
		InstancePtr->HCS = 1U;
	}

	/* U560 SDIO1: honor S18A only when SD UHS support was requested. */

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function is used to get the card ID.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_GetCardId(SdioDrvIns *InstancePtr)
{
	int32_t Status;
	uint32_t Count = 50U;

	/* CMD2 for Card ID */
	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD2, 0U, 0U);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	InstancePtr->CardID[0] =
			Sdio_ReadReg(InstancePtr->Config.BaseAddress,
			SDIO_RESP0_OFFSET);
	InstancePtr->CardID[1] =
			Sdio_ReadReg(InstancePtr->Config.BaseAddress,
			SDIO_RESP1_OFFSET);
	InstancePtr->CardID[2] =
			Sdio_ReadReg(InstancePtr->Config.BaseAddress,
			SDIO_RESP2_OFFSET);
	InstancePtr->CardID[3] =
			Sdio_ReadReg(InstancePtr->Config.BaseAddress,
			SDIO_RESP3_OFFSET);


    // io_printf("cardid =[%x :%x:%x :%x]\n",InstancePtr->CardID[0],InstancePtr->CardID[1],
	//                                     InstancePtr->CardID[2], InstancePtr->CardID[3]);


	if(InstancePtr->CardType == SDIO_CARD_SD) {
		do {
			Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD3, 0U, 0U);
			if (Status != SDIO_SUCCESS) {
				Status = SDIO_FAILURE;
				goto RETURN_PATH;
			}

			/*
			 * Relative card address is stored as the upper 16 bits
			 * This is to avoid shifting when sending commands
			 */
			Status = Sdio_WaitForEvent(InstancePtr->Config.BaseAddress + SDIO_RESP0_OFFSET, 0xFFFF0000, 0U, 1U);
			if (Status != SDIO_SUCCESS) {
				InstancePtr->RelCardAddr = Sdio_ReadReg(InstancePtr->Config.BaseAddress,
						SDIO_RESP0_OFFSET) & 0xFFFF0000U;
				break;
			}
			Count = Count - 1U;
		} while (Count != 0U);
	} else {
		/* Set relative card address */
		InstancePtr->RelCardAddr = 0x12340000U;
		Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD3, (InstancePtr->RelCardAddr), 0U);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	}
	if (Count == 0U) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function is used to get the CSD register from the card.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_GetCsd(SdioDrvIns *InstancePtr)
{
	int32_t Status;
	uint32_t CSD[4];
	uint32_t BlkLen;
	uint32_t DeviceSize;
	uint32_t Mult;
    

    uint32_t CsdStructVer;
    uint32_t TranSpeed;
    const char *SpeedStr = "Unknown";


	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD9, (InstancePtr->RelCardAddr), 0U);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}


	CSD[0] = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_RESP0_OFFSET);
	CSD[1] = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_RESP1_OFFSET);
	CSD[2] = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_RESP2_OFFSET);
	CSD[3] = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_RESP3_OFFSET);

	InstancePtr->CardSpecData[0] = CSD[0];
	InstancePtr->CardSpecData[1] = CSD[1];
	InstancePtr->CardSpecData[2] = CSD[2];
	InstancePtr->CardSpecData[3] = CSD[3];

    // io_printf("--- CSD Register Analysis ---\n");
    // io_printf("Raw CSD Data: %08X %08X %08X %08X\n", CSD[3], CSD[2], CSD[1], CSD[0]);

	if (InstancePtr->CardType != SDIO_CARD_SD) {

		InstancePtr->Card_Version = (uint8_t)((uint32_t)(CSD[3] & CSD_SPEC_VER_MASK) >>18U);
        io_printf("Card Type is not SD. Spec Version: %d\n", InstancePtr->Card_Version);
		Status = SDIO_SUCCESS;
		goto RETURN_PATH;
	}
    

    CsdStructVer = (CSD[3] & CSD_STRUCT_MASK) >> 22U;


	if (CsdStructVer == 0U) {
        // io_printf("CSD Version: 1.0 (Standard Capacity SD Card - SDSC)\n");


        TranSpeed = CSD[3] & 0xFF; // TRAN_SPEED is in the first byte of the response
        if (TranSpeed == 0x32) {
            SpeedStr = "25 MHz (Default Speed)";
        } else if (TranSpeed == 0x5A) {
            SpeedStr = "50 MHz (High Speed)";
        }
        // io_printf("Max Transfer Speed: %s (0x%02X)\n", SpeedStr, TranSpeed);


		BlkLen = (uint32_t)1U << ((uint32_t)(CSD[2] & READ_BLK_LEN_MASK) >> 8U);
		Mult = (uint32_t)1U << ((uint32_t)((CSD[1] & C_SIZE_MULT_MASK) >> 7U) + (uint32_t)2U);
		DeviceSize = (CSD[1] & C_SIZE_LOWER_MASK) >> 22U;
		DeviceSize |= (CSD[2] & C_SIZE_UPPER_MASK) << 10U;
		DeviceSize = (DeviceSize + 1U) * Mult;
		DeviceSize =  DeviceSize * BlkLen;
		InstancePtr->SectorCount = (DeviceSize / SDIO_BLK_SIZE_512_MASK);

        io_printf("Block Length: %u bytes\n", BlkLen);
        io_printf("Capacity: %llu MB (%llu sectors)\n", 
                  ((uint64_t)DeviceSize) / (1024*1024), 
                  (uint64_t)InstancePtr->SectorCount);

	} else if (CsdStructVer == 1U) {
        io_printf("CSD Version: 2.0 (High Capacity/Extended Capacity SD Card - SDHC/SDXC)\n");
        
        TranSpeed = CSD[3] & 0xFF;
        if (TranSpeed == 0x32 || TranSpeed == 0x5A) {
            SpeedStr = "Up to 50 MHz (High Speed capable, check CMD6 for UHS)";
        }
        // io_printf("Base Transfer Speed: %s (0x%02X)\n", SpeedStr, TranSpeed);

		InstancePtr->SectorCount = (((CSD[1] & CSD_V2_C_SIZE_MASK) >> 8U) + 1U) * 1024U;
        
		uint64_t sector_count = (uint64_t)InstancePtr->SectorCount;
		uint64_t capacity_mb = (sector_count * 512) / (1024 * 1024);

		// io_printf("Calculated SectorCount (HEX): 0x%08X%08X\n", 
		// 		(uint32_t)(sector_count >> 32), 
		// 		(uint32_t)(sector_count & 0xFFFFFFFF));

		// io_printf("Calculated Capacity (MB, HEX):  %u\n", (uint32_t)capacity_mb);


	} else {
        // io_printf("Error: Unknown CSD Version (%u)!\n", CsdStructVer);
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

    // io_printf("--- End of CSD Analysis ---\n");
	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function is used to set the card voltage to 1.8V.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_CardSetVoltage18(SdioDrvIns *InstancePtr)
{
	int32_t Status;
	uint16_t CtrlReg;
	uint16_t ClockReg;
	/* Stop the clock */
	CtrlReg = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
			SDIO_CLK_CTRL_OFFSET);
	CtrlReg &= (uint16_t)(~(SDIO_CC_SD_CLK_EN_MASK | SDIO_CC_INT_CLK_EN_MASK));
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress, SDIO_CLK_CTRL_OFFSET,
			CtrlReg);

	/* Check for 1.8V signal enable bit is cleared by Host */
	Status = Sdio_Drv_SetVoltage18(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	ClockReg = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
				SDIO_CLK_CTRL_OFFSET);

	/* Enable the clock in the controller */
	Status = Sdio_Drv_EnableClock(InstancePtr, ClockReg);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Wait for 1mSec */
	(void)sdio_Sleep(1000U);

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function is used to do initial Reset Configuration.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_ResetConfig(SdioDrvIns *InstancePtr)
{
	int32_t Status;

	Sdio_Drv_DisableBusPower(InstancePtr);

#ifdef versal
	if ((InstancePtr->Host_Caps & SDIO_CAPS_SLOT_TYPE_MASK)
			!= SDIO_CAPS_EMB_SLOT) {
		uint32_t Timeout = 200000U;

		/* Check for SD Bus Lines low */
		Status = Sdio_WaitForEvent(InstancePtr->Config.BaseAddress + SDIO_PRES_STATE_OFFSET, SDIO_PSR_DAT30_SG_LVL_MASK, 0U, Timeout);
	}
#endif

	Status = Sdio_Drv_Reset(InstancePtr, SDIO_SWRST_ALL_MASK);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH ;
	}

	Sdio_Drv_EnableBusPower(InstancePtr);

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function is used to do initial Host Configuration.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
void Sdio_Drv_HostConfig(SdioDrvIns *InstancePtr)
{
	Sdio_Drv_ConfigPower(InstancePtr);

	Sdio_Drv_ConfigDma(InstancePtr);

	Sdio_Drv_ConfigInterrupt(InstancePtr);

	/*
	 * Transfer mode register - default value
	 * DMA enabled, block count enabled, data direction card to host(read)
	 */
	InstancePtr->TransferMode = SDIO_TM_DMA_EN_MASK | SDIO_TM_BLK_CNT_EN_MASK |
			SDIO_TM_DAT_DIR_SEL_MASK;

	/* Set block size to 512 by default */
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_BLK_SIZE_OFFSET, SDIO_BLK_SIZE_512_MASK);
}

/*****************************************************************************/
/**
* @brief
* This function checks for Reset Done bits to be cleared after a reset assert.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	Value is the bits to be checked to be cleared.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_CheckResetDone(SdioDrvIns *InstancePtr, uint8_t Value)
{
	uint32_t Timeout = 1000000U;
	int32_t Status;

	/* Proceed with initialization only after reset is complete */
	/* Using SDIO_CLK_CTRL_OFFSET(0x2C) in place of SDIO_SW_RST_OFFSET(0x2F) for 32bit address aligned reading */
	Status = Sdio_WaitForEvent(InstancePtr->Config.BaseAddress + SDIO_CLK_CTRL_OFFSET,
			Value << 24, 0U, Timeout);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH ;
	}

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function is used to setup the voltage switch.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_SetupVoltageSwitch(SdioDrvIns *InstancePtr)
{
	uint32_t Timeout = 10000;
	int32_t Status;

	/* Send switch voltage command */
	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD11, 0U, 0U);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Wait for CMD and DATA line to go low */
	Status = Sdio_WaitForEvent(InstancePtr->Config.BaseAddress + SDIO_PRES_STATE_OFFSET,
			SDIO_PSR_CMD_SG_LVL_MASK | SDIO_PSR_DAT30_SG_LVL_MASK, 0U, Timeout);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH ;
	}

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function is used to check if the Cmd and Dat buses are high.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_CheckBusHigh(SdioDrvIns *InstancePtr)
{
	uint32_t Timeout = MAX_TIMEOUT;
	int32_t Status;

	/* Wait for CMD and DATA line to go high */
	Status = Sdio_WaitForEvent(InstancePtr->Config.BaseAddress + SDIO_PRES_STATE_OFFSET,
			SDIO_PSR_CMD_SG_LVL_MASK | SDIO_PSR_DAT30_SG_LVL_MASK,
			SDIO_PSR_CMD_SG_LVL_MASK | SDIO_PSR_DAT30_SG_LVL_MASK, Timeout);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH ;
	}

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
*
* @brief
* API to Identify the supported UHS mode. This API will assign the
* corresponding tap delay API to the Config_TapDelay pointer based on the
* supported bus speed.
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
* @param	ReadBuff contains the response for CMD6
*
* @return	None.
*
* @note		None.
*
******************************************************************************/
void Sdio_Drv_Identify_UhsMode(SdioDrvIns *InstancePtr, uint8_t *ReadBuff)
{
#if SD_UHS_FORCE_SDR25
	if (((ReadBuff[13] & UHS_SDR25_SUPPORT) != 0U) &&
		(InstancePtr->Config.InputClockHz >= SDIO_SD_SDR25_MAX_CLK)) {
		InstancePtr->Mode = SDIO_UHS_SPEED_MODE_SDR25;
		if (InstancePtr->Config.OTapDly_SDR_Clk50 &&
			InstancePtr->Config.ITapDly_SDR_Clk50) {
			InstancePtr->OTapDelay = InstancePtr->Config.OTapDly_SDR_Clk50;
			InstancePtr->ITapDelay = InstancePtr->Config.ITapDly_SDR_Clk50;
			if ((InstancePtr->Config.SlotType == SDIO_SLOTTYPE_SDADIR) &&
				(InstancePtr->ITapDelay == SD_ITAPDLYSEL_HSD)) {
				InstancePtr->ITapDelay = SD_AUTODIR_ITAPDLYSEL_SDR25;
			}
		} else if (InstancePtr->Config.SlotType == SDIO_SLOTTYPE_SDADIR) {
			InstancePtr->ITapDelay = SD_AUTODIR_ITAPDLYSEL_SDR25;
			InstancePtr->OTapDelay = SD_OTAPDLYSEL_SD_HSD;
		} else {
			InstancePtr->ITapDelay = SD_ITAPDLYSEL_HSD;
			InstancePtr->OTapDelay = SD_OTAPDLYSEL_SD_HSD;
		}
	} else {
		/* Do not select a UHS speed the card/host did not advertise. */
		InstancePtr->Mode = SDIO_UHS_SPEED_MODE_SDR12;
		io_printf("[sd] SDR25 forced, but unsupported by card/host; using SDR12\r\n");
	}
#else
#if 0
	if (((ReadBuff[13] & UHS_SDR104_SUPPORT) != 0U) &&
		(InstancePtr->Config.InputClockHz >= SDIO_SD_INPUT_MAX_CLK)) {
		InstancePtr->Mode = SDIO_UHS_SPEED_MODE_SDR104;
		if (InstancePtr->Config.OTapDly_SDR_Clk200) {
			InstancePtr->OTapDelay = InstancePtr->Config.OTapDly_SDR_Clk200;
		} else if (InstancePtr->Config.BankNumber == 2U) {
			InstancePtr->OTapDelay = SD_OTAPDLYSEL_HS200_B2;
		} else {
			InstancePtr->OTapDelay = SD_OTAPDLYSEL_HS200_B0;
		}
	} else 
#endif
    if (((ReadBuff[13] & UHS_SDR50_SUPPORT) != 0U) &&
		(InstancePtr->Config.InputClockHz >= SDIO_SD_SDR50_MAX_CLK)) {
		InstancePtr->Mode = SDIO_UHS_SPEED_MODE_SDR50;
		if (InstancePtr->Config.OTapDly_SDR_Clk100) {
			InstancePtr->OTapDelay = InstancePtr->Config.OTapDly_SDR_Clk100;
		} else {
			InstancePtr->OTapDelay = SD_OTAPDLYSEL_SD50;
		}
	} else if (((ReadBuff[13] & UHS_SDR25_SUPPORT) != 0U) &&
		(InstancePtr->Config.InputClockHz >= SDIO_SD_SDR25_MAX_CLK)) {
		InstancePtr->Mode = SDIO_UHS_SPEED_MODE_SDR25;
		if (InstancePtr->Config.OTapDly_SDR_Clk50 &&
			InstancePtr->Config.ITapDly_SDR_Clk50) {
			InstancePtr->OTapDelay = InstancePtr->Config.OTapDly_SDR_Clk50;
			InstancePtr->ITapDelay = InstancePtr->Config.ITapDly_SDR_Clk50;
			if ((InstancePtr->Config.SlotType == SDIO_SLOTTYPE_SDADIR) &&
				(InstancePtr->ITapDelay == SD_ITAPDLYSEL_HSD)) {
				InstancePtr->ITapDelay = SD_AUTODIR_ITAPDLYSEL_SDR25;
			}
		} else if (InstancePtr->Config.SlotType == SDIO_SLOTTYPE_SDADIR) {
			InstancePtr->ITapDelay = SD_AUTODIR_ITAPDLYSEL_SDR25;
			InstancePtr->OTapDelay = SD_OTAPDLYSEL_SD_HSD;
		} else {
			InstancePtr->ITapDelay = SD_ITAPDLYSEL_HSD;
			InstancePtr->OTapDelay = SD_OTAPDLYSEL_SD_HSD;
		}
	} else if (((ReadBuff[13] & UHS_DDR50_SUPPORT) != 0U) &&
		(InstancePtr->Config.InputClockHz >= SDIO_SD_DDR50_MAX_CLK)) {
		InstancePtr->Mode = SDIO_UHS_SPEED_MODE_DDR50;
		if (InstancePtr->Config.OTapDly_DDR_Clk50 &&
			InstancePtr->Config.ITapDly_DDR_Clk50) {
			InstancePtr->OTapDelay = InstancePtr->Config.OTapDly_DDR_Clk50;
			InstancePtr->ITapDelay = InstancePtr->Config.ITapDly_DDR_Clk50;
			if ((InstancePtr->Config.SlotType == SDIO_SLOTTYPE_SDADIR) &&
				(InstancePtr->ITapDelay == SD_ITAPDLYSEL_SD_DDR50)) {
				InstancePtr->ITapDelay = SD_AUTODIR_ITAPDLYSEL_DDR50;
			}
		} else if (InstancePtr->Config.SlotType == SDIO_SLOTTYPE_SDADIR) {
			InstancePtr->ITapDelay = SD_AUTODIR_ITAPDLYSEL_DDR50;
			InstancePtr->OTapDelay = SD_OTAPDLYSEL_SD_DDR50;
		} else {
			InstancePtr->ITapDelay = SD_ITAPDLYSEL_SD_DDR50;
			InstancePtr->OTapDelay = SD_OTAPDLYSEL_SD_DDR50;
		}

	} else {
		InstancePtr->Mode = SDIO_UHS_SPEED_MODE_SDR12;
	}
#endif

	io_printf("Sdio_Drv_Identify_UhsMode: ReadBuff[13]=%d,Switch1v8=%d,Mode=%d,BusWidth=%d\r\n", 
            ReadBuff[13],InstancePtr->Switch1v8,InstancePtr->Mode,InstancePtr->BusWidth);
}

/*****************************************************************************/
/**
*
* @brief
* API to set Tap Delay w.r.t speed modes
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
*
* @return	None
*
* @note		None.
*
******************************************************************************/
void Sdio_Drv_SetTapDelay(SdioDrvIns *InstancePtr)
{
	if ((InstancePtr->Mode == SDIO_DEFAULT_SPEED_MODE) ||
		(InstancePtr->Mode == SDIO_UHS_SPEED_MODE_SDR12)) {
		// io_printf("Sdio_Drv_SetTapDelay1 return\n");
		return;
	}
//     io_printf("Sdio_Drv_SetTapDelay2 \n");

#if 0    
	/* Issue DLL Reset */
	Sdio_Drv_DllRstCtrl(InstancePtr, 1U);

	/* Configure the Tap Delay Registers */
	Sdio_Drv_ConfigTapDelay(InstancePtr);

	/* Release the DLL out of reset */
	Sdio_Drv_DllRstCtrl(InstancePtr, 0U);
#endif
}

/*****************************************************************************/
/**
* @brief
* This function is used to change the SD Bus Speed.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_Change_SdBusSpeed(SdioDrvIns *InstancePtr)
{
	int32_t Status;
	uint32_t Arg;
	uint16_t BlkCnt;
	uint16_t BlkSize;
	uint16_t CtrlReg;
	static uint8_t ReadBuff[64] = {0U};

	Status = Sdio_Drv_CalcBusSpeed(InstancePtr, &Arg);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	BlkCnt = SDIO_SWITCH_CMD_BLKCNT;
	BlkSize = SDIO_SWITCH_CMD_BLKSIZE;

	Sdio_Drv_SetupReadDma(InstancePtr, BlkCnt, BlkSize, ReadBuff);

	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD6, Arg, BlkCnt);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Check for transfer done */
	Status = Sdio_Drv_CheckTransferDone(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	if (InstancePtr->Switch1v8 != 0U) {
		/* Set UHS mode in controller */
		CtrlReg = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
				SDIO_HOST_CTRL2_OFFSET);
		CtrlReg &= (~(uint16_t)SDIO_HC2_UHS_MODE_MASK);
		Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
						SDIO_HOST_CTRL2_OFFSET,
						CtrlReg | (uint16_t)InstancePtr->Mode);
	}

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function is used to change the eMMC bus speed.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_Change_MmcBusSpeed(SdioDrvIns *InstancePtr)
{
	int32_t Status;
	uint32_t Arg;

	Status = Sdio_Drv_CalcBusSpeed(InstancePtr, &Arg);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD6, Arg, 0U);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Check for transfer done */
	Status = Sdio_Drv_CheckTransferDone(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}



#if 1

int32_t Sdio_Drv_SoftTuning(SdioDrvIns *InstancePtr)
{

    int32_t Status;
    uint16_t BlkSize;
    uint16_t BlkCount;
    uint8_t tmpReg8;
    uint16_t tmpReg;
    uint32_t tmpReg32;
    uint8_t TuningCount;
    uint32_t at_start_r_value;

    tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_CLK_CTRL_OFFSET);
    tmpReg &=~(uint16_t)SDIO_CC_SD_CLK_EN_MASK;
    Sdio_WriteReg16(InstancePtr->Config.BaseAddress,SDIO_CLK_CTRL_OFFSET, tmpReg);  //close clock 

    tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_HOST_CTRL2_OFFSET);
    tmpReg &=~(uint16_t)SDIO_HC2_SAMP_CLK_SEL_MASK;
    Sdio_WriteReg16(InstancePtr->Config.BaseAddress,SDIO_HOST_CTRL2_OFFSET, tmpReg);  //SAMP_CLK_SEL=0


    tmpReg32=Sdio_ReadReg(InstancePtr->Config.BaseAddress,SDIO_AT_CTRL_R_OFFSET);
    tmpReg32 |=0x10;  
    Sdio_WriteReg(InstancePtr->Config.BaseAddress,SDIO_AT_CTRL_R_OFFSET, tmpReg32);//enable sw tuning


    tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_CLK_CTRL_OFFSET);
    tmpReg |=(uint16_t)SDIO_CC_SD_CLK_EN_MASK;
    Sdio_WriteReg16(InstancePtr->Config.BaseAddress,SDIO_CLK_CTRL_OFFSET, tmpReg);  //open clock 


    /* Set block size to 64 if not already set */

    BlkSize=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_BLK_SIZE_OFFSET);
    
    io_printf("Sdio_Drv_SoftTuning,BlkSize=%d\n", BlkSize);
    if( BlkSize!= SDIO_TUNING_CMD_BLKSIZE ) {
        Status = Sd_Dev_SetBlkSize(InstancePtr,
        SDIO_TUNING_CMD_BLKSIZE);
        if (Status != SDIO_SUCCESS) {
            Status = SDIO_FAILURE;
            goto RETURN_PATH;
        }
    }

    
    InstancePtr->TransferMode = SDIO_TM_DAT_DIR_SEL_MASK;
    
    Sdio_WriteReg16(InstancePtr->Config.BaseAddress,SDIO_NORM_INTR_STS_EN_OFFSET, 0xffff);
    
    //tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_NORM_INTR_STS_EN_OFFSET);
    //io_printf("NORMAL_INT_STAT_EN_R value=0x%x\n", tmpReg);

    
    Sdio_WriteReg16(InstancePtr->Config.BaseAddress,SDIO_NORM_INTR_SIG_EN_OFFSET, 0xffff);
    //tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_NORM_INTR_SIG_EN_OFFSET);
    //io_printf("NORMAL_INT_SIGNAL_EN_R value=0x%x\n", tmpReg);

    (void)sdio_Sleep(1U);

    
    //TuningCount=at_start_r_value&0x000000ff;
    for (TuningCount = 0U; TuningCount < 2; TuningCount++) 
    //while(1) 
    {
        at_start_r_value=Sdio_ReadReg(InstancePtr->Config.BaseAddress,SDIO_AT_START_R_OFFSET);
        io_printf("at_start_r_value1=%d\n",at_start_r_value);
        
        at_start_r_value=(at_start_r_value & (~(uint32_t)0xff))+InstancePtr->current_ph_code; 
        io_printf("at_start_r_value2=%d\n",at_start_r_value);
        Sdio_WriteReg(InstancePtr->Config.BaseAddress,SDIO_AT_START_R_OFFSET, at_start_r_value);
        
        
        if ((InstancePtr->CardType == SDIO_CARD_MMC) ||
            (InstancePtr->CardType == SDIO_CHIP_EMMC)) {
            Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD21, 0U, 1U);
        } else {
            Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD19, 0U, 1U);
        }

        (void)sdio_Sleep(1U);
#if 0
        BlkCount=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_BLK_CNT_OFFSET);
        BlkSize=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_BLK_SIZE_OFFSET);
        io_printf("BlkSize=%d,BlkCount=%d\n", BlkSize,BlkCount);

        tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_PRES_STATE_OFFSET);
        io_printf(" third Pstate value=0x%x\n", tmpReg);

        tmpReg32=Sdio_ReadReg(InstancePtr->Config.BaseAddress,SDIO_AT_START_R_OFFSET);
        io_printf("third AT_START_R value=0x%x\n", tmpReg32);
        
        tmpReg32=Sdio_ReadReg(InstancePtr->Config.BaseAddress,SDIO_AT_CTRL_R_OFFSET);
        io_printf("third AT_CTRL_R value=0x%x\n", tmpReg32);
#endif


        tmpReg8=Sdio_ReadReg8(InstancePtr->Config.BaseAddress,SDIO_SW_RST_OFFSET);
        tmpReg8 |=(uint8_t)0x6;

        Sdio_WriteReg8(InstancePtr->Config.BaseAddress,SDIO_CLK_CTRL_OFFSET, tmpReg);  //open clock 
        while(1)
        {
            tmpReg8=Sdio_ReadReg8(InstancePtr->Config.BaseAddress,SDIO_SW_RST_OFFSET);
            tmpReg8 &= (uint8_t)0x6;
            if(tmpReg8==0)
            {
                break;
            }
            (void)sdio_Sleep(1U);
        }
        /*
        if (Status != SDIO_SUCCESS) 
        {
            InstancePtr->current_ph_code=(InstancePtr->current_ph_code+1)%MAX_TUNING_COUNT;
            Status=SDIO_FAILURE;
            io_printf("abnormal\n");
            goto RETURN_PATH;
        }
        else
        {
            break;
        }*/
        InstancePtr->current_ph_code=0x6e;

        
    }

    Sdio_WriteReg(InstancePtr->Config.BaseAddress,SDIO_AT_START_R_OFFSET, at_start_r_value);
    
    at_start_r_value=Sdio_ReadReg(InstancePtr->Config.BaseAddress,SDIO_AT_START_R_OFFSET);
    io_printf("at_start_r_value3=%d\n",at_start_r_value);
    
    io_printf("Sdio_Drv_SoftTuning current_ph_code=%d\n",InstancePtr->current_ph_code);
    Status = SDIO_SUCCESS;
RETURN_PATH:
    return Status;
}
#endif

#if 1
/*****************************************************************************/
/**
* @brief
* This function is used to do the Auto tuning.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_AutoTuning(SdioDrvIns *InstancePtr)
{
    int32_t Status;
    uint16_t BlkSize;
    uint16_t BlkCount;
    uint8_t TuningCount;
    uint8_t tmpReg8;
    uint16_t tmpReg;
    uint32_t tmpReg32;
    uint16_t tmpAddr;
    uint32_t at_start_r_value;
#if 0   
    BlkSize = SDIO_TUNING_CMD_BLKSIZE;
    if(InstancePtr->BusWidth == SDIO_8_BIT_WIDTH)
    {
        BlkSize = BlkSize*2U;
    }
    BlkSize &= SDIO_BLK_SIZE_MASK;
    Sdio_WriteReg16(InstancePtr->Config.BaseAddress, SDIO_BLK_SIZE_OFFSET,BlkSize);
#else

    /* Set block size to 64 if not already set */

    BlkSize=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_BLK_SIZE_OFFSET);
    
    // io_printf("Sdio_Drv_AutoTuning,BlkSize=%d\n", BlkSize);
    if( BlkSize!= SDIO_TUNING_CMD_BLKSIZE ) {
        Status = Sd_Dev_SetBlkSize(InstancePtr,
        SDIO_TUNING_CMD_BLKSIZE);
        if (Status != SDIO_SUCCESS) {
            Status = SDIO_FAILURE;
            goto RETURN_PATH;
        }
    }
#endif

    InstancePtr->TransferMode = SDIO_TM_DAT_DIR_SEL_MASK;

 
    Sdio_WriteReg16(InstancePtr->Config.BaseAddress,SDIO_NORM_INTR_STS_EN_OFFSET, 0xffff);
    
    //tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_NORM_INTR_STS_EN_OFFSET);
    //io_printf("NORMAL_INT_STAT_EN_R value=0x%x\n", tmpReg);

    Sdio_WriteReg16(InstancePtr->Config.BaseAddress,SDIO_NORM_INTR_SIG_EN_OFFSET, 0x0);
    Sdio_WriteReg16(InstancePtr->Config.BaseAddress,SDIO_ERR_INTR_SIG_EN_OFFSET, 0x0);
#if 0
    tmpReg8=Sdio_ReadReg8(InstancePtr->Config.BaseAddress,SDIO_HOST_CTRL1_OFFSET);
    io_printf("second HOST_CTRL1 OFFSET value=0x%x\n", tmpReg8);

    tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_HOST_CTRL2_OFFSET);
    io_printf("second SDIO_HOST_CTRL2 value=0x%x\n", tmpReg);
    
    tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_CLK_CTRL_OFFSET);
    io_printf("second SDIO_CLK_CTRL_OFFSET1 value=0x%x\n", tmpReg);
    
 
    tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_NORM_INTR_STS_OFFSET);
    io_printf("second NORM_INTR_STS_R value=0x%x\n", tmpReg);

    tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_PRES_STATE_OFFSET);
    io_printf(" first Pstate value=0x%x\n", tmpReg);

    tmpReg32=Sdio_ReadReg(InstancePtr->Config.BaseAddress,SDIO_AT_START_R_OFFSET);
    io_printf("first AT_START_R value=0x%x\n", tmpReg32);
    tmpReg32=Sdio_ReadReg(InstancePtr->Config.BaseAddress,SDIO_AT_CTRL_R_OFFSET);
    io_printf("first AT_CTRL_R value=0x%x\n", tmpReg32);

#endif


    
    //tmpReg32 &= ~(uint32_t)0x4;  //	SWIN_TH_EN
    
    //Sdio_WriteReg(InstancePtr->Config.BaseAddress,SDIO_AT_CTRL_R_OFFSET, tmpReg32);
    

    Sdio_Drv_SetExecTuning(InstancePtr);

#if 0
    tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_PRES_STATE_OFFSET);
    io_printf(" second Pstate value=0x%x\n", tmpReg);


    tmpReg32=Sdio_ReadReg(InstancePtr->Config.BaseAddress,SDIO_AT_START_R_OFFSET);
    io_printf("second AT_START_R value=0x%x\n", tmpReg32);

    tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_HOST_CTRL2_OFFSET);
    io_printf("first SDIO_HOST_CTRL2 value=0x%x\n", tmpReg);
#endif
    tmpReg32=Sdio_ReadReg(InstancePtr->Config.BaseAddress,SDIO_AT_CTRL_R_OFFSET);
    io_printf("second AT_CTRL_R value=0x%x\n", tmpReg32);   
    /*
     * workaround which can work for 1.0/2.0 silicon for auto tuning.
     * This can be revisited for 3.0 silicon if necessary.
     */
    /* Wait for ~60 clock cycles to reset the tap values */
	
    (void)sdio_Sleep(1U);

    //for (TuningCount = 0U; TuningCount < MAX_TUNING_COUNT; TuningCount++) 
    while(1)
    {
        if ((InstancePtr->CardType == SDIO_CARD_MMC) ||
            (InstancePtr->CardType == SDIO_CHIP_EMMC)) {
            Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD21, 0U, 1U);
        } else {
            Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD19, 0U, 1U);
        }

        if (Status != SDIO_SUCCESS) {
            Status = SDIO_FAILURE;
            goto RETURN_PATH;
        }
        (void)sdio_Sleep(1U);
#if 0
        BlkCount=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_BLK_CNT_OFFSET);
        BlkSize=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_BLK_SIZE_OFFSET);
        io_printf("BlkSize=%d,BlkCount=%d\n", BlkSize,BlkCount);

        tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_PRES_STATE_OFFSET);
        io_printf(" third Pstate value=0x%x\n", tmpReg);


        tmpReg32=Sdio_ReadReg(InstancePtr->Config.BaseAddress,SDIO_AT_CTRL_R_OFFSET);
        io_printf("third AT_CTRL_R value=0x%x\n", tmpReg32);
#endif

        tmpReg32=Sdio_ReadReg(InstancePtr->Config.BaseAddress,SDIO_AT_START_R_OFFSET);
        // io_printf("third AT_START_R value=0x%x\n", tmpReg32);
        at_start_r_value=tmpReg32;

        tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_HOST_CTRL2_OFFSET);
        // io_printf("second SDIO_HOST_CTRL2 value=0x%x\n", tmpReg);

        if ((tmpReg & SDIO_HC2_EXEC_TNG_MASK) == 0U) 
        {
            break;
        }

    }

    (void)sdio_Sleep(1U);
    
    tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_HOST_CTRL2_OFFSET);
    // io_printf("SDIO_HOST_CTRL2 last value=0x%x\n", tmpReg);


    tmpReg=Sdio_ReadReg16(InstancePtr->Config.BaseAddress,SDIO_CLK_CTRL_OFFSET);
    // io_printf("second SDIO_CLK_CTRL_OFFSET2 value=0x%x\n", tmpReg);
    
    InstancePtr->current_ph_code=(at_start_r_value&(uint32_t)0xFF)-28;
    InstancePtr->max_ph_code=(at_start_r_value&(uint32_t)0xFF)+28;
    
    // io_printf("current_ph_code=%d,max_ph_code=%d\n",InstancePtr->current_ph_code, InstancePtr->max_ph_code);
    if (( tmpReg & SDIO_HC2_SAMP_CLK_SEL_MASK) == 0U) {
        Status = SDIO_FAILURE;
        goto RETURN_PATH;
    }

    /* Wait for ~12 clock cycles to synchronize the new tap values */
    (void)sdio_Sleep(1U);

    Status = SDIO_SUCCESS;

RETURN_PATH:
    return Status;
}
#endif
/*****************************************************************************/
/**
*
* @brief
* API to setup ADMA2 descriptor table
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
* @param	BlkCnt - block count.
* @param	Buff pointer to data buffer.
*
* @return	None
*
* @note		None.
*
******************************************************************************/
void Sdio_Drv_SetupADMA2DescTbl(SdioDrvIns *InstancePtr, uint32_t BlkCnt, const uint8_t *Buff)
{
	/* Force 32-bit descriptors to match Sdio_Drv_ConfigDma (ADMA2-32). */
	Sdio_Drv_Setup32ADMA2DescTbl(InstancePtr, BlkCnt, Buff);
}

/*****************************************************************************/
/**
*
* @brief
* API to setup ADMA2 descriptor table for 64 Bit DMA
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
* @param	BlkCnt - block count.
*
* @return	None
*
* @note		None.
*
******************************************************************************/
void Sdio_Drv_SetupADMA2DescTbl64Bit(SdioDrvIns *InstancePtr, uint32_t BlkCnt)
{
	uint32_t TotalDescLines;
	uint32_t DescNum;
	uint32_t BlkSize;

	/* Setup ADMA2 - Write descriptor table and point ADMA SAR to it */
	BlkSize = (uint32_t)Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
					SDIO_BLK_SIZE_OFFSET) &
					SDIO_BLK_SIZE_MASK;

	if((BlkCnt*BlkSize) < SDIO_DESC_MAX_LENGTH) {

		TotalDescLines = 1U;

	} else {

		TotalDescLines = ((BlkCnt*BlkSize) / SDIO_DESC_MAX_LENGTH);
		if (((BlkCnt * BlkSize) % SDIO_DESC_MAX_LENGTH) != 0U) {
			TotalDescLines += 1U;
		}

	}

	/* T4 reserves 1536 B per controller for ADMA2-32. Never let a
	 * legacy 64-bit request write past that same physical slot. */
	if (TotalDescLines > U560_SDIO_ADMA2_DESC_SLOT_SIZE /
	                     sizeof(Sdio_Drv_Adma2Descriptor64)) {
		io_printf("SDIO ADMA64 table exceeds TOPRAM slot\n");
		configASSERT(0);
		return;
	}

	for (DescNum = 0U; DescNum < (TotalDescLines - 1U); DescNum++) {
		InstancePtr->Adma2_DescrTbl64[DescNum].Address =
				InstancePtr->Dma64BitAddr +
				((uint64_t)DescNum*SDIO_DESC_MAX_LENGTH);
		InstancePtr->Adma2_DescrTbl64[DescNum].Attribute =
				SDIO_DESC_TRAN | SDIO_DESC_VALID;
		InstancePtr->Adma2_DescrTbl64[DescNum].Length = 0U;
	}

	InstancePtr->Adma2_DescrTbl64[TotalDescLines - 1U].Address =
				InstancePtr->Dma64BitAddr +
				((uint64_t)DescNum*SDIO_DESC_MAX_LENGTH);

	InstancePtr->Adma2_DescrTbl64[TotalDescLines - 1U].Attribute =
			SDIO_DESC_TRAN | SDIO_DESC_END | SDIO_DESC_VALID;

	InstancePtr->Adma2_DescrTbl64[TotalDescLines - 1U].Length =
			(uint16_t)((BlkCnt*BlkSize) - (uint32_t)(DescNum*SDIO_DESC_MAX_LENGTH));

	Sdio_WriteReg(InstancePtr->Config.BaseAddress, SDIO_ADMA_SAR_OFFSET,
			(uint32_t)((uintptr_t)&(InstancePtr->Adma2_DescrTbl64[0]) & ~(uint32_t)0x0U));

	/* Clear the 64-Bit Address variable */
	InstancePtr->Dma64BitAddr = 0U;

}

/*****************************************************************************/
/**
*
* @brief
* API to reset the DLL
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
*
* @return	None
*
* @note		None.
*
******************************************************************************/
int32_t Sdio_Drv_DllReset(SdioDrvIns *InstancePtr)
{
	uint32_t ClockReg;
	int32_t Status;

	/* Disable clock */
	ClockReg = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
			SDIO_CLK_CTRL_OFFSET);
	ClockReg &= ~SDIO_CC_SD_CLK_EN_MASK;
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_CLK_CTRL_OFFSET, (uint16_t)ClockReg);

	/* Issue DLL Reset to load zero tap values */
	Sdio_Drv_DllRstCtrl(InstancePtr, 1U);

	/* Wait for 2 micro seconds */
	(void)sdio_Sleep(2U);

	Sdio_Drv_DllRstCtrl(InstancePtr, 0U);

	ClockReg = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
				SDIO_CLK_CTRL_OFFSET);

	/* Enable the clock in the controller */
	Status = Sdio_Drv_EnableClock(InstancePtr, (uint16_t)ClockReg);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
	}

	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function is used to identify the eMMC speed mode.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	ExtCsd is the extended CSD register from the card
*
* @return	None
*
******************************************************************************/
void Sdio_Drv_IdentifyEmmcMode(SdioDrvIns *InstancePtr, const uint8_t *ExtCsd)
{
	if (InstancePtr->BusWidth < SDIO_4_BIT_WIDTH) {
		InstancePtr->Mode = SDIO_DEFAULT_SPEED_MODE;
	} else {
		/* Check for card supported speed */
			if ((ExtCsd[EXT_CSD_DEVICE_TYPE_BYTE] &
					(EXT_CSD_DEVICE_TYPE_SDR_1V8_HS200 |
					EXT_CSD_DEVICE_TYPE_SDR_1V2_HS200)) != 0U &&
					InstancePtr->Config.InputClockHz >= SDIO_MMC_HS200_MAX_CLK) {
				InstancePtr->Mode = SDIO_HS200_MODE;
				if (InstancePtr->Config.OTapDly_SDR_Clk200) {
					InstancePtr->OTapDelay = InstancePtr->Config.OTapDly_SDR_Clk200;
				} else if (InstancePtr->Config.BankNumber == 2U) {
					InstancePtr->OTapDelay = SD_OTAPDLYSEL_HS200_B2;
				} else {
					InstancePtr->OTapDelay = SD_OTAPDLYSEL_HS200_B0;
				}
			} else if ((ExtCsd[EXT_CSD_DEVICE_TYPE_BYTE] &
					EXT_CSD_DEVICE_TYPE_HIGH_SPEED) != 0U &&
					InstancePtr->Config.InputClockHz >= SDIO_MMC_HSD_MAX_CLK) {
				InstancePtr->Mode = SDIO_HIGH_SPEED_MODE;
				if (InstancePtr->Config.OTapDly_SDR_Clk50 &&
					InstancePtr->Config.ITapDly_SDR_Clk50) {
					InstancePtr->OTapDelay = InstancePtr->Config.OTapDly_SDR_Clk50;
					InstancePtr->ITapDelay = InstancePtr->Config.ITapDly_SDR_Clk50;
				} else {
					InstancePtr->OTapDelay = SD_OTAPDLYSEL_EMMC_HSD;
					InstancePtr->ITapDelay = SD_ITAPDLYSEL_EMMC_HSD;
				}
			} else if ((ExtCsd[EXT_CSD_DEVICE_TYPE_BYTE] &
					(EXT_CSD_DEVICE_TYPE_DDR_1V8_HIGH_SPEED |
					EXT_CSD_DEVICE_TYPE_DDR_1V2_HIGH_SPEED)) != 0U &&
					InstancePtr->Config.InputClockHz >= SDIO_MMC_DDR_MAX_CLK) {
				InstancePtr->Mode = SDIO_DDR52_MODE;
				if (InstancePtr->Config.OTapDly_DDR_Clk50 &&
					InstancePtr->Config.ITapDly_DDR_Clk50) {
					InstancePtr->OTapDelay = InstancePtr->Config.OTapDly_DDR_Clk50;
					InstancePtr->ITapDelay = InstancePtr->Config.ITapDly_DDR_Clk50;
				} else {
					InstancePtr->OTapDelay = SD_OTAPDLYSEL_EMMC_DDR50;
					InstancePtr->ITapDelay = SD_ITAPDLYSEL_EMMC_DDR50;
				}
			} else {
				InstancePtr->Mode = SDIO_DEFAULT_SPEED_MODE;
			}
	}
}

/*****************************************************************************/
/**
* @brief
* This function is used to check the eMMC timing.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	ExtCsd is the extended CSD register from the card
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_CheckEmmcTiming(SdioDrvIns *InstancePtr, uint8_t *ExtCsd)
{
	int32_t Status;

	Status = Sd_Dev_Get_Mmc_ExtCsd(InstancePtr, ExtCsd);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

		if (InstancePtr->Mode == SDIO_HS200_MODE) {
			if (ExtCsd[EXT_CSD_HS_TIMING_BYTE] != EXT_CSD_HS_TIMING_HS200) {
				Status = SDIO_FAILURE;
				goto RETURN_PATH;
			}
		} else if ((InstancePtr->Mode == SDIO_HIGH_SPEED_MODE) ||
				(InstancePtr->Mode == SDIO_DDR52_MODE)) {
			if (ExtCsd[EXT_CSD_HS_TIMING_BYTE] != EXT_CSD_HS_TIMING_HIGH) {
				Status = SDIO_FAILURE;
				goto RETURN_PATH;
			}
		} else {
			Status = SDIO_FAILURE;
		}

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function is used to set the clock to the passed frequency.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	SelFreq is the selected frequency
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_SetClock(SdioDrvIns *InstancePtr, uint32_t SelFreq)
{
	uint16_t ClockReg;
	int32_t Status;
	uint32_t Reg;
	uint32_t Timeout = 1000U;

	/* Disable clock */
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_CLK_CTRL_OFFSET, 0U);  //close clock 

	/* If selected frequency is zero, return from here */
	if (SelFreq == 0U) {
		Status = SDIO_SUCCESS;
		goto RETURN_PATH ;
	}

	/* Calculate the clock */
	ClockReg = (uint16_t)Sdio_Drv_CalcClock(InstancePtr, SelFreq);
	ClockReg|=(uint16_t)SDIO_CC_SD_CLK_GEN_SEL_MASK;

	/* Enable the clock in the controller */
	Status = Sdio_Drv_EnableClock(InstancePtr, ClockReg);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
	}

	(void)Reg;
	(void)Timeout;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function checks if the voltage is set to 1.8V or not.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return
* 		- SDIO_SUCCESS if voltage is 1.8V
* 		- SDIO_FAILURE if voltage is not 1.8V
*
******************************************************************************/
int32_t Sdio_Drv_CheckVoltage18(SdioDrvIns *InstancePtr)
{
	uint32_t Status;

	if ((Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
			SDIO_HOST_CTRL2_OFFSET) & SDIO_HC2_1V8_EN_MASK) == 0U) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function initializes the command sequence.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	Arg is the address passed by the user that is to be sent as
* 		argument along with the command.
* @param	BlkCnt - Block count passed by the user.
*
* @return	None
*
******************************************************************************/
int32_t Sdio_Drv_SetupCmd(SdioDrvIns *InstancePtr, uint32_t Arg, uint32_t BlkCnt)
{
	int32_t Status;

	/*
	 * Check the command inhibit to make sure no other
	 * command transfer is in progress
	 */
	Status = Sdio_Drv_CheckBusIdle(InstancePtr, SDIO_PSR_INHIBIT_CMD_MASK);
	if (Status != SDIO_SUCCESS) {
		io_printf("[sdio_setup_cmd] bus idle failed\n");
		Status = SDIO_FAILURE;
		goto RETURN_PATH ;
	}

	/* Write block count register */
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_BLK_CNT_OFFSET, (uint16_t)BlkCnt);

	Sdio_WriteReg8(InstancePtr->Config.BaseAddress,
			SDIO_TIMEOUT_CTRL_OFFSET, 0xEU);

	/* Write argument register */
	Sdio_WriteReg(InstancePtr->Config.BaseAddress,
			SDIO_ARGMT_OFFSET, Arg);

	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_NORM_INTR_STS_OFFSET, SDIO_NORM_INTR_ALL_MASK);
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_ERR_INTR_STS_OFFSET, SDIO_ERROR_INTR_ALL_MASK);

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function initiates the Cmd transfer to SD card.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	Cmd is the command to be sent
*
* @return
* 		- SDIO_SUCCESS if initialization was successful
* 		- SDIO_FAILURE if failure
*
******************************************************************************/
int32_t Sdio_Drv_SendCmd(SdioDrvIns *InstancePtr, uint32_t Cmd)
{
	uint32_t PresentStateReg;
	uint32_t CommandReg;
	int32_t Status;

	/* Command register is set to trigger transfer of command */
	CommandReg = Sdio_Drv_FrameCmd(InstancePtr, Cmd);

	/*
	 * Mask to avoid writing to reserved bits 31-30
	 * This is necessary because 0x8000 is used  by this software to
	 * distinguish between ACMD and CMD of same number
	 */
	CommandReg = CommandReg & 0x3FFFU;

	/*
	 * Check for data inhibit in case of command using DAT lines.
	 * For Tuning Commands DAT lines check can be ignored.
	 */
	if ((Cmd != CMD21) && (Cmd != CMD19)) {
		PresentStateReg = Sdio_ReadReg(InstancePtr->Config.BaseAddress,
				SDIO_PRES_STATE_OFFSET);
		if (((PresentStateReg & SDIO_PSR_INHIBIT_DAT_MASK) != 0U) &&
				((CommandReg & SDIO_DAT_PRESENT_SEL_MASK) != 0U)) {
			io_printf("[sdio_cmd] DAT busy: PSR=0x%08lx CMD=0x%08lx\n",
			          (unsigned long)PresentStateReg, (unsigned long)CommandReg);
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	}

	Sdio_WriteReg(InstancePtr->Config.BaseAddress, SDIO_XFER_MODE_OFFSET,
			(CommandReg << 16) | InstancePtr->TransferMode);

	Status = SDIO_SUCCESS;

RETURN_PATH:
	return Status;

}

/*****************************************************************************/
/**
* @brief
* This function performs Set the address of the first write block to be erased.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	StartAddr is the address of the first write block.
*
* @return
* 		- SDIO_SUCCESS if Set start Address is successful
* 		- SDIO_FAILURE if failure - could be because failed to set EndAddr.
*
******************************************************************************/
int32_t Sdio_Drv_SetStartAddr(SdioDrvIns *InstancePtr, uint32_t StartAddr)
{
	int32_t Status;

	if (InstancePtr->CardType == SDIO_CARD_SD) {
		Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD32, StartAddr, 0U);
	} else {
		Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD35, StartAddr, 0U);
	}

	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function performs Set the address of the last write block to be erased.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	EndAddr is the address of the last write block.
*
* @return
* 		- SDIO_SUCCESS if Set End Address is successful.
* 		- SDIO_FAILURE if failure - could be because failed to set EndAddr.
*
******************************************************************************/
int32_t Sdio_Drv_SetEndAddr(SdioDrvIns *InstancePtr, uint32_t EndAddr)
{
	int32_t Status;

	if (InstancePtr->CardType == SDIO_CARD_SD) {
		Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD33, EndAddr, 0U);
	} else {
		Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD36, EndAddr, 0U);
	}

	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function send Erase command to the device and wait for transfer complete
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return
* 		- SDIO_SUCCESS if erase operation is successful
* 		- SDIO_FAILURE if failure - could be because erase operation failed.
*
******************************************************************************/
int32_t Sdio_Drv_SendErase(SdioDrvIns *InstancePtr)
{
	int32_t Status;

	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD38, 0U, 0U);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH ;
	}

	/* Check for transfer done */
	Status = Sdio_Drv_CheckTransferDone(InstancePtr);

RETURN_PATH:
	return Status;
}

/** @} */
