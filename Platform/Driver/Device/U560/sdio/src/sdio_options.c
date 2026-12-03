/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : sdio_options.c
Description : SDIO clock, block size and bus options.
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
* @file xsdps_options.c
* @addtogroup sdio Overview
* @{
*
* The xsdps_options.c file ontains APIs for changing the various options in host and card.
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
#include "gpio_pad.h"
#include "bsp_cache.h"
#include "sdio_cmm.h"
/************************** Constant Definitions *****************************/
/**************************** Type Definitions *******************************/

/***************** Macros (Inline Functions) Definitions *********************/

/* Temporary debug: force fixed 5ns (static only) at ALL frequencies.*/
#ifndef SDIO_CLKDLY_FORCE_5NS
#define SDIO_CLKDLY_FORCE_5NS	0
#endif

/************************** Function Prototypes ******************************/

static void Sdio_Drv_ApplyClkDly(SdioDrvIns *InstancePtr, uint32_t SelFreq)
{
	uint32_t ctrlAddr;
	uint32_t numAddr;
	uint16_t clkCtrl;
	uint32_t ctrl;
	uint32_t taps;
	uint32_t totalNs;
	uint8_t staticEn;

	if (InstancePtr->Config.DeviceId == 0U) {
		return;
	}

#if SDIO_CLKDLY_FORCE_5NS
	staticEn = 1U;
	taps = 0U;
#else
	if (SelFreq >= SD_CLK_200_MHZ) {
		staticEn = 0U;
		taps = 63U;
	} else if (SelFreq >= SD_CLK_100_MHZ) {
		staticEn = 1U;
		taps = 0U;
	} else {
		staticEn = 1U;
		taps = SDIO_CLKDLY_NUM_MAX;
	}
#endif

	if (InstancePtr->Config.DeviceId == 0U) {
		ctrlAddr = SDIO0_CLKDLY_CTRL_ADDR;
		numAddr = SDIO0_CLKDLY_NUM_ADDR;
	} else {
		ctrlAddr = SDIO1_CLKDLY_CTRL_ADDR;
		numAddr = SDIO1_CLKDLY_NUM_ADDR;
	}

	clkCtrl = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
				 SDIO_CLK_CTRL_OFFSET);
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_CLK_CTRL_OFFSET,
			(uint16_t)(clkCtrl & (uint16_t)~SDIO_CC_SD_CLK_EN_MASK));

	ctrl = io_in32(ctrlAddr);
	ctrl &= ~(SDIO_CLKDLY_UPDATE_BIT | SDIO_CLKDLY_BYPASS_BIT);
	if (staticEn != 0U) {
		ctrl |= SDIO_CLKDLY_BYPASS_BIT;
	}
	io_out32(numAddr, taps);
	io_out32(ctrlAddr, ctrl | SDIO_CLKDLY_UPDATE_BIT);
	io_out32(ctrlAddr, ctrl);

	Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
			SDIO_CLK_CTRL_OFFSET, clkCtrl);

	totalNs = ((staticEn != 0U) ? 5U : 0U) + (taps * 39U) / 1000U;

	io_printf("[sdio%u] clk_dly @%luHz: static=%u taps=%lu (~%luns), "
		"readback ctrl=0x%08lx num=0x%08lx\n",
		(unsigned)InstancePtr->Config.DeviceId,
		(unsigned long)SelFreq,
		(unsigned)staticEn,
		(unsigned long)taps,
		(unsigned long)totalNs,
		(unsigned long)io_in32(ctrlAddr),
		(unsigned long)io_in32(numAddr));
}

/*****************************************************************************/
/**
*
* @brief
* API to change clock freq to given value.
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
* @param	SelFreq - Clock frequency in Hz.
*
* @return	None
*
* @note		This API will change clock frequency to the value less than
*		or equal to the given value using the permissible dividors.
*		After the switch the output clock delay chain is re-programmed
*		to match the new frequency (Sdio_Drv_ApplyClkDly).
*
******************************************************************************/
int32_t Sd_Dev_Change_ClkFreq(SdioDrvIns *InstancePtr, uint32_t SelFreq)
{
	int32_t Status;

	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);
	// if(PLAT_getChipVersion() == 1)
	// {
		if ((InstancePtr->Mode == SDIO_UHS_SPEED_MODE_SDR104) ||
			(SelFreq >= SD_CLK_200_MHZ))
		{
			Sdio_Drv_changeInputClock(InstancePtr, SD_CLK_600_MHZ);
		}
		else if(SelFreq >= SD_CLK_25_MHZ)
		{
			Sdio_Drv_changeInputClock(InstancePtr,SD_CLK_200_MHZ );
		}

	// }
//     io_printf("--Sd_Dev_Change_ClkFreq SelFreq=%d,InputClockHz=%d\n", SelFreq,InstancePtr->Config.InputClockHz );
    
	if (InstancePtr->CardType == SDIO_CARD_SD) {
		Sdio_Drv_SetTapDelay(InstancePtr);
	}

	Status = Sdio_Drv_SetClock(InstancePtr, SelFreq);
	if (Status == SDIO_SUCCESS) {
		Sdio_Drv_ApplyClkDly(InstancePtr, SelFreq);
	} else {
		Status = SDIO_FAILURE;
	}

	return Status;
}

/*****************************************************************************/
/**
* @brief
* Update Block size for read/write operations.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	BlkSize - Block size passed by the user.
*
* @return	None
*
******************************************************************************/
int32_t Sd_Dev_SetBlkSize(SdioDrvIns *InstancePtr, uint16_t BlkSize)
{
	int32_t Status;
    // io_printf("Sd_Dev_SetBlkSize\n");
	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);

	Status = Sdio_Drv_CheckBusIdle(InstancePtr, (SDIO_PSR_INHIBIT_CMD_MASK
											| SDIO_PSR_INHIBIT_DAT_MASK
											| SDIO_PSR_WR_ACTIVE_MASK
											| SDIO_PSR_RD_ACTIVE_MASK));
	if (Status != SDIO_SUCCESS) {
	    io_printf("Sd_Dev_SetBlkSize error1\n");
		Status = SDIO_FAILURE;
		goto RETURN_PATH ;
	}

	if (InstancePtr->CardType == SDIO_CARD_SD) {
		Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD16, BlkSize, 0U);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	}

	/* Set block size to the value passed */
	Sdio_WriteReg16(InstancePtr->Config.BaseAddress, SDIO_BLK_SIZE_OFFSET,
			 BlkSize & SDIO_BLK_SIZE_MASK);

	InstancePtr->BlkSize = BlkSize;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
*
* @brief
* API to get bus width support by card.
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
* @param	ReadBuff - buffer to store SCR register returned by card.
*
* @return
*		- SDIO_SUCCESS if successful.
*		- SDIO_FAILURE if fail.
*
* @note		None.
*
******************************************************************************/
int32_t Sd_Dev_Get_BusWidth(SdioDrvIns *InstancePtr, uint8_t *ReadBuff)
{
	int32_t Status;
	uint16_t BlkCnt;
	uint16_t BlkSize;
	int32_t LoopCnt;

	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);

	for (LoopCnt = 0; LoopCnt < 8; LoopCnt++) {
		ReadBuff[LoopCnt] = 0U;
	}

	/* Send block write command */
	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD55,
			InstancePtr->RelCardAddr, 0U);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	BlkCnt = SDIO_SCR_BLKCNT;
	BlkSize = SDIO_SCR_BLKSIZE;

	Sdio_Drv_SetupReadDma(InstancePtr, BlkCnt, BlkSize, ReadBuff);

	Status = Sdio_Drv_CmdTransfer(InstancePtr, ACMD51, 0U, BlkCnt);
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

	if (InstancePtr->Config.IsCacheCoherent == 0U) {
		Cache_DCacheInvalidateRange((intptr_t)ReadBuff,
				((intptr_t)BlkCnt * (intptr_t)BlkSize));
	}
    // io_printf("Sd_Dev_Get_BusWidth: SCR[0]=%d,SCR[1]=%d,SCR[2]=%d\r\n",ReadBuff[0],ReadBuff[1],ReadBuff[2]);
	Status = SDIO_SUCCESS;

	RETURN_PATH:
		return Status;

}

/*****************************************************************************/
/**
*
* @brief
* API to set bus width to 4-bit in card and host
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
*
* @return
*		- SDIO_SUCCESS if successful.
*		- SDIO_FAILURE if fail.
*
* @note		None.
*
******************************************************************************/
int32_t Sd_Dev_Change_BusWidth(SdioDrvIns *InstancePtr)
{
	int32_t Status;
	uint32_t StatusReg;
	uint32_t Arg;

	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);

	/*
	 * check for bus width for 3.0 controller and return if
	 * bus width is <4
	 */
	if ((InstancePtr->HC_Version == SDIO_HC_SPEC_V3) &&
			(InstancePtr->Config.BusWidth < SDIO_WIDTH_4)) {
		Status = SDIO_SUCCESS;
		goto RETURN_PATH;
	}

	if (InstancePtr->CardType == SDIO_CARD_SD) {

		Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD55, InstancePtr->RelCardAddr,
				0U);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}

		Status = Sdio_Drv_CmdTransfer(InstancePtr, ACMD6, (uint32_t)InstancePtr->BusWidth, 0U);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	} else {
		if (InstancePtr->BusWidth == SDIO_8_BIT_WIDTH) {
			if ((InstancePtr->Mode == SDIO_DDR52_MODE) ||
					(InstancePtr->Mode == SDIO_HS400_MODE)) {
				Arg = SDIO_MMC_DDR_8_BIT_BUS_ARG;
			} else {
				Arg = SDIO_MMC_8_BIT_BUS_ARG;
			}
		} else {
			if (InstancePtr->Mode == SDIO_DDR52_MODE) {
				Arg = SDIO_MMC_DDR_4_BIT_BUS_ARG;
			} else {
				Arg = SDIO_MMC_4_BIT_BUS_ARG;
			}
		}

		Status = Sd_Dev_Set_Mmc_ExtCsd(InstancePtr, Arg);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	}

	sdio_Sleep(SDIO_MMC_DELAY_FOR_SWITCH);

	StatusReg = Sdio_ReadReg8(InstancePtr->Config.BaseAddress,
					SDIO_HOST_CTRL1_OFFSET);

	/* Width setting in controller */
	if (InstancePtr->BusWidth == SDIO_8_BIT_WIDTH) {
		StatusReg |= SDIO_HC_EXT_BUS_WIDTH;
	} else {
		StatusReg |= SDIO_HC_WIDTH_MASK;
	}

	Sdio_WriteReg8(InstancePtr->Config.BaseAddress,
			SDIO_HOST_CTRL1_OFFSET,
			(uint8_t)StatusReg);

	if (InstancePtr->Mode == SDIO_DDR52_MODE) {
		StatusReg = Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
					SDIO_HOST_CTRL2_OFFSET);
		StatusReg &= (~(uint32_t)SDIO_HC2_UHS_MODE_MASK);
		StatusReg |= InstancePtr->Mode;
		Sdio_WriteReg16(InstancePtr->Config.BaseAddress,
					SDIO_HOST_CTRL2_OFFSET, (uint16_t)StatusReg);
	}

	Status = SDIO_SUCCESS;

	RETURN_PATH:
		return Status;

}

/*****************************************************************************/
/**
*
* @brief
* API to get bus speed supported by card.
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
* @param	ReadBuff - buffer to store function group support data
*		returned by card.
*
* @return
*		- SDIO_SUCCESS if successful.
*		- SDIO_FAILURE if fail.
*
* @note		None.
*
******************************************************************************/
int32_t Sd_Dev_Get_BusSpeed(SdioDrvIns *InstancePtr, uint8_t *ReadBuff)
{
	int32_t Status;
	uint32_t Arg;
	uint16_t BlkCnt;
	uint16_t BlkSize;
	int32_t LoopCnt;

	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);

	for (LoopCnt = 0; LoopCnt < 64; LoopCnt++) {
		ReadBuff[LoopCnt] = 0U;
	}

	BlkCnt = SDIO_SWITCH_CMD_BLKCNT;
	BlkSize = SDIO_SWITCH_CMD_BLKSIZE;

	Sdio_Drv_SetupReadDma(InstancePtr, BlkCnt, BlkSize, ReadBuff);

	Arg = SDIO_SWITCH_CMD_HS_GET;

	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD6, Arg, 1U);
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

	if (InstancePtr->Config.IsCacheCoherent == 0U) {
		Cache_DCacheInvalidateRange((intptr_t)ReadBuff,
				((intptr_t)BlkCnt * (intptr_t)BlkSize));
	}
    io_printf("Sd_Dev_Get_BusSpeed: ReadBuff[13]=%d,Switch1v8=%d\r\n",ReadBuff[13],InstancePtr->Switch1v8);
	Status = SDIO_SUCCESS;

	RETURN_PATH:
		return Status;

}

/*****************************************************************************/
/**
*
* @brief
* API to get SD card status information.
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
* @param	SdStatReg - buffer to store status data returned by card.
*
* @return
*		- SDIO_SUCCESS if successful.
*		- SDIO_FAILURE if fail.
*
* @note		None.
*
******************************************************************************/
int32_t Sd_Dev_Get_Status(SdioDrvIns *InstancePtr, uint8_t *SdStatReg)
{
	int32_t Status;
	uint16_t BlkCnt;
	uint16_t BlkSize;

	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);

	/* Send block write command */
	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD55,
			InstancePtr->RelCardAddr, 0U);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	BlkCnt = SDIO_SD_STATUS_BLKCNT;
	BlkSize = SDIO_SD_STATUS_BLKSIZE;

	Sdio_Drv_SetupReadDma(InstancePtr, BlkCnt, BlkSize, SdStatReg);

	Status = Sdio_Drv_CmdTransfer(InstancePtr, ACMD13, 0U, BlkCnt);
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

	if (InstancePtr->Config.IsCacheCoherent == 0U) {
		Cache_DCacheInvalidateRange((intptr_t)SdStatReg,
				((intptr_t)BlkCnt * (intptr_t)BlkSize));
	}

	Status = SDIO_SUCCESS;

	RETURN_PATH:
		return Status;
}

/*****************************************************************************/
/**
*
* @brief
* API to set high speed in card and host. Changes clock in host accordingly.
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
*
* @return
*		- SDIO_SUCCESS if successful.
*		- SDIO_FAILURE if fail.
*
* @note		None.
*
******************************************************************************/
int32_t Sd_Dev_Change_BusSpeed(SdioDrvIns *InstancePtr)
{
	int32_t Status;
	uint32_t StatusReg;
	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);

	if (InstancePtr->CardType == SDIO_CARD_SD) {
		Status = Sdio_Drv_Change_SdBusSpeed(InstancePtr);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	} else {
		Status = Sdio_Drv_Change_MmcBusSpeed(InstancePtr);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	}
	
// 	if(InstancePtr->Mode == SDIO_UHS_SPEED_MODE_SDR104)
// 	{	
// #if 1
// 	    clkdl_delay_dc(0);
// 	    smpldl_delay_dc(0);
// 	    atdl_delay_dc(0);   
// #endif
// 	}
	
	Status = Sd_Dev_Change_ClkFreq(InstancePtr, InstancePtr->BusSpeed);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	if ((InstancePtr->Mode == SDIO_HS400_MODE) ||
		(InstancePtr->Mode == SDIO_HS200_MODE) ||
		(InstancePtr->Mode == SDIO_UHS_SPEED_MODE_SDR104) ||
		(InstancePtr->Mode == SDIO_UHS_SPEED_MODE_SDR50)) {

    	StatusReg = (uint32_t)Sdio_ReadReg8(InstancePtr->Config.BaseAddress,
    					SDIO_HOST_CTRL1_OFFSET);
    	StatusReg |= SDIO_HC_SPEED_MASK;
    	Sdio_WriteReg8(InstancePtr->Config.BaseAddress,
    			SDIO_HOST_CTRL1_OFFSET, (uint8_t)StatusReg);
		
		if ((InstancePtr->Mode == SDIO_UHS_SPEED_MODE_SDR50) &&
		    (SD_UHS_SDR50_SKIP_TUNING != 0)) {
		} else {
			Status = Sdio_Drv_RunSdioUhsTuning(InstancePtr);
			if (Status != SDIO_SUCCESS) {
				Status = SDIO_FAILURE;
				goto RETURN_PATH;
			}
		}
	}

	sdio_Sleep(SDIO_MMC_DELAY_FOR_SWITCH);


	Status = SDIO_SUCCESS;

	RETURN_PATH:
		return Status;

}

/*****************************************************************************/
/**
*
* @brief
* API to get EXT_CSD register of eMMC.
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
* @param	ReadBuff - buffer to store EXT_CSD
*
* @return
*		- SDIO_SUCCESS if successful.
*		- SDIO_FAILURE if fail.
*
* @note		None.
*
******************************************************************************/
int32_t Sd_Dev_Get_Mmc_ExtCsd(SdioDrvIns *InstancePtr, uint8_t *ReadBuff)
{
	int32_t Status;
	uint32_t Arg = 0U;
	uint16_t BlkCnt;
	uint16_t BlkSize;
	int32_t LoopCnt;

	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);

	for (LoopCnt = 0; LoopCnt < 512; LoopCnt++) {
		ReadBuff[LoopCnt] = 0U;
	}

	BlkCnt = SDIO_EXT_CSD_CMD_BLKCNT;
	BlkSize = SDIO_EXT_CSD_CMD_BLKSIZE;

	Sdio_Drv_SetupReadDma(InstancePtr, BlkCnt, BlkSize, ReadBuff);

	/* Send SEND_EXT_CSD command */
	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD8, Arg, 1U);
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

	if (InstancePtr->Config.IsCacheCoherent == 0U) {
		Cache_DCacheInvalidateRange((intptr_t)ReadBuff,
				((intptr_t)BlkCnt * (intptr_t)BlkSize));
	}

	Status = SDIO_SUCCESS;

	RETURN_PATH:
		return Status;

}

/*****************************************************************************/
/**
*
* @brief
* API to write EXT_CSD register of eMMC.
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
* @param	Arg is the argument to be sent along with the command
*
* @return
*		- SDIO_SUCCESS if successful.
*		- SDIO_FAILURE if fail.
*
* @note		None.
*
******************************************************************************/
int32_t Sd_Dev_Set_Mmc_ExtCsd(SdioDrvIns *InstancePtr, uint32_t Arg)
{
	int32_t Status;

	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);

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

/*****************************************************************************/
/**
*
* @brief
* API to send pullup command to card before using DAT line 3(using 4-bit bus)
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
*
* @return
*		- SDIO_SUCCESS if successful.
*		- SDIO_FAILURE if fail.
*
* @note		None.
*
******************************************************************************/
int32_t Sd_Dev_Pullup(SdioDrvIns *InstancePtr)
{
	int32_t Status;

	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);

	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD55,
			InstancePtr->RelCardAddr, 0U);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	Status = Sdio_Drv_CmdTransfer(InstancePtr, ACMD42, 0U, 0U);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	Status = SDIO_SUCCESS;

	RETURN_PATH:
		return Status;

}

/*****************************************************************************/
/**
*
* @brief
* Selects card and sets default block size
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
*
* @return
*		- SDIO_SUCCESS if successful.
*		- SDIO_FAILURE if fail.
*		- SDIO_CT_ERROR if Command Transfer fail.
*
* @note		None.
*
******************************************************************************/
int32_t Sd_Dev_Select_Card (SdioDrvIns *InstancePtr)
{
	int32_t Status;

	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);

	/* Send CMD7 - Select card */
	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD7,
			InstancePtr->RelCardAddr, 0U);

	return Status;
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
* 		- SDIO_SUCCESS if Transfer initialization was successful
* 		- SDIO_FAILURE if failure - could be because another transfer
* 		is in progress or command or data inhibit is set
*
******************************************************************************/
int32_t Sd_Dev_StartReadTransfer(SdioDrvIns *InstancePtr, uint32_t Arg, uint32_t BlkCnt, uint8_t *Buff)
{
	int32_t Status;

	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);

	if (InstancePtr->IsBusy == TRUE) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Setup the Read Transfer */
	Status = Sdio_Drv_SetupTransfer(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Read from the card */
	Status = Sdio_Drv_Read(InstancePtr, Arg, BlkCnt, Buff);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
	}

	InstancePtr->IsBusy = TRUE;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function start SD write transfer.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	Arg is the address passed by the user that is to be sent as
* 		argument along with the command.
* @param	BlkCnt - Block count passed by the user.
* @param	Buff - Pointer to the data buffer for a DMA transfer.
*
* @return
* 		- SDIO_SUCCESS if Transfer initialization was successful
* 		- SDIO_FAILURE if failure - could be because another transfer
* 		is in progress or command or data inhibit is set
*
******************************************************************************/
int32_t Sd_Dev_StartWriteTransfer(SdioDrvIns *InstancePtr, uint32_t Arg, uint32_t BlkCnt, uint8_t *Buff)
{
	int32_t Status;

	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);

	if (InstancePtr->IsBusy == TRUE) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* Setup the Write Transfer */
	Status = Sdio_Drv_SetupTransfer(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	/* write to the card */
	Status = Sdio_Drv_Write(InstancePtr, Arg, BlkCnt, Buff);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
	}

	InstancePtr->IsBusy = TRUE;

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function is used to check if the transfer is completed successfully.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return
* 		- SDIO_SUCCESS if transfer was successful
* 		- SDIO_FAILURE if failure
* 		- XST_DEVICE_BUSY - if the transfer is still in progress
*
******************************************************************************/
int32_t Sd_Dev_CheckReadTransfer(SdioDrvIns *InstancePtr)
{
	int32_t Status;

	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);

	Status = Sdio_Drv_CheckTransferComplete(InstancePtr);

	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function is used to check for the write transfer completed.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
*
* @return
* 		- SDIO_SUCCESS if transfer was successful
* 		- SDIO_FAILURE if failure
* 		- XST_DEVICE_BUSY - if the transfer is still in progress
*
******************************************************************************/
int32_t Sd_Dev_CheckWriteTransfer(SdioDrvIns *InstancePtr)
{
	int32_t Status;

	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);

	Status = Sdio_Drv_CheckTransferComplete(InstancePtr);

	return Status;
}

/****************************************************************************/
/*
 * Waits for the event
 *
 * @param   RegAddr   - Address of register to be checked for event(s) occurrence
 * @param   EventMask - Mask indicating event(s) to be checked
 * @param   Event     - Specific event(s) value to be checked
 * @param   Timeout   - Max number of microseconds to wait for an event(s).
 *
 * @return
 *          XST_SUCCESS - On occurrence of the event(s).
 *          XST_FAILURE - Event did not occur before counter reaches 0
 *
 * @note    None.
 *
 *****************************************************************************/
uint32_t Sdio_WaitForEvent(uint32_t RegAddr, uint32_t EventMask, uint32_t Event, uint32_t Timeout)
{
	uint32_t EventStatus;
	uint32_t PollCount = Timeout;
	uint32_t Status = SDIO_FAILURE;

	while(PollCount > 0) {
		EventStatus = io_in32(RegAddr) & EventMask;
		if (EventStatus == Event) {
			Status = SDIO_SUCCESS;
			break;
		}
		PollCount--;
		sdio_Sleep(1U);
	}

	return Status;
}


/******************************************************************************/
/**
 * Waits for the events. Returns on occurrence of first event / timeout.
 *
 * @param   RegAddr    - Address of register to be checked for event(s)
 *                       occurrence
 * @param   EventMask  - Mask indicating event(s) to be checked
 * @param   WaitEvents - Specific event(s) to be checked
 * @param   Timeout    - Max number of microseconds to wait for an event(s).
 * @param   Events     - Mask of Events occurred returned in memory pointed by
 *                       this variable
 *
 * @return
 *          SDIO_SUCCESS - On occurrence of the event(s).
 *          SDIO_FAILURE - Event did not occur before counter reaches 0
 *
 * @note    None.
 *
 ******************************************************************************/
uint32_t Sdio_WaitForEvents(uint32_t EventsRegAddr, uint32_t EventsMask, uint32_t WaitEvents,
			 uint32_t Timeout, uint32_t* Events)
{
	uint32_t EventStatus;
	uint32_t PollCount = Timeout;
	uint32_t Status = SDIO_FAILURE;

	*Events = 0x00;
	do {
		EventStatus = io_in32(EventsRegAddr);
		EventStatus &= EventsMask;
		if(EventStatus & WaitEvents) {
			Status = SDIO_SUCCESS;
			*Events = EventStatus;
			break;
		}
		PollCount--;
		sdio_Sleep(1U);
	}
	while(PollCount > 0);

	return Status;
}


/****************************************************************************/
/*
* This API gives a delay in microseconds
*
* @param	useconds requested
*
* @return	0 always
 *
 *Notes: currently implementation in here is the workaround for the real system sleep function
 * change this function if the sleep function work
 *****************************************************************************/
uint32_t sdio_Sleep(unsigned long useconds)
{
    uint32_t Status = SDIO_SUCCESS;
/*
	unsigned long PollCount = useconds*300/2;


	delay(PollCount);
*/
    usleep(useconds);

	return Status;
}
