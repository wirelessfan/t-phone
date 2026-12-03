/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : sdio_dev.c
Description : SDIO device configuration and data transfers.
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
* @file xsdps.c
* @addtogroup sdio Overview
* @{
*
* Contains the interface functions of the SdioDrvIns driver.
* See sdio_hal.h for a detailed description of the device and driver.
*
* ----- ---    -------- -----------------------------------------------
*
******************************************************************************/

/***************************** Include Files *********************************/
#include "sdio_drv.h"
#include "dw_clk.h"
#include "bsp_cache.h"
#include "sdio_prof.h"
#include "u560_addr.h"

/* Hardware uses ADMA2-32: 136 entries require 1088 B of each 1536 B slot.
 * The unused 64-bit builders check their actual size before writing. */
_Static_assert(SDIO_ADMA_DESC_TABLE_COUNT * sizeof(Sdio_Drv_Adma2Descriptor32) <=
               U560_SDIO_ADMA2_DESC_SLOT_SIZE, "SDIO ADMA32 table exceeds its slot");

/**************************** Type Definitions *******************************/

/***************** Macros (Inline Functions) Definitions *********************/

/************************** Function Prototypes ******************************/
/*****************************************************************************/
/**
*
* @brief
* Initializes a specific SdioDrvIns instance such that the driver is ready to use.
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
* @param	ConfigPtr is a reference to a structure containing information
*		about a specific SD device. This function initializes an
*		InstancePtr object for a specific device specified by the
*		contents of Config.
* @param	EffectiveAddr is the device base address in the virtual memory
*		address space. The caller is responsible for keeping the address
*		mapping from EffectiveAddr to the device physical base address
*		unchanged once this function is invoked. Unexpected errors may
*		occur if the address mapping changes after this function is
*		called. If address translation is not used, use
*		ConfigPtr->Config.BaseAddress for this device.
*
* @return
*		- SDIO_SUCCESS if successful.
*		- SDIO_DEVICE_IS_STARTED if the device is already started.
*		It must be stopped to re-initialize.
*
* @note		This function initializes the host controller.
*		Initial clock of 400KHz is set.
*		Voltage of 3.3V is selected as that is supported by host.
*		Interrupts status is enabled and signal disabled by default.
*		Default data direction is card to host and
*		32 bit ADMA2 is selected. Default Block size is 512 bytes.
*
******************************************************************************/
int32_t Sd_Dev_CfgInitialize(SdioDrvIns *InstancePtr, Sd_Dev_Config *ConfigPtr,
				uint32_t EffectiveAddr)
{
	int32_t Status;
    int32_t reg32val;
	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(ConfigPtr != NULL);

	/* If this API is getting called twice, return value accordingly */
	if (InstancePtr->IsReady == SDIO_COMPONENT_IS_READY) {
		Status = (int32_t)SDIO_DEVICE_IS_STARTED;
		goto RETURN_PATH ;
	}

	/* Set some default values. */
	InstancePtr->Config.DeviceId = ConfigPtr->DeviceId;
	InstancePtr->Config.BaseAddress = EffectiveAddr;//U560_SDIO_0_BASE U560_SDIO_1_BASE
	InstancePtr->Config.InputClockHz = ConfigPtr->InputClockHz;
	InstancePtr->Config.CardDetect =  ConfigPtr->CardDetect;
	InstancePtr->Config.WriteProtect =  ConfigPtr->WriteProtect;
	InstancePtr->Config.BusWidth = ConfigPtr->BusWidth;
	InstancePtr->Config.BankNumber = ConfigPtr->BankNumber;
	InstancePtr->Config.HasEMIO = ConfigPtr->HasEMIO;
	InstancePtr->Config.SlotType = ConfigPtr->SlotType;
	InstancePtr->Config.IsCacheCoherent = ConfigPtr->IsCacheCoherent;
	InstancePtr->Config.ITapDly_SDR_Clk50 = ConfigPtr->ITapDly_SDR_Clk50;
	InstancePtr->Config.OTapDly_SDR_Clk50 = ConfigPtr->OTapDly_SDR_Clk50;
	InstancePtr->Config.ITapDly_DDR_Clk50 = ConfigPtr->ITapDly_DDR_Clk50;
	InstancePtr->Config.OTapDly_DDR_Clk50 = ConfigPtr->OTapDly_DDR_Clk50;
	InstancePtr->Config.OTapDly_SDR_Clk100 = ConfigPtr->OTapDly_SDR_Clk100;
	InstancePtr->Config.OTapDly_SDR_Clk200 = ConfigPtr->OTapDly_SDR_Clk200;
	InstancePtr->SectorCount = 0U;
	InstancePtr->Mode = SDIO_DEFAULT_SPEED_MODE;
	InstancePtr->OTapDelay = 0U;
	InstancePtr->ITapDelay = 0U;
	InstancePtr->Dma64BitAddr = 0U;
	InstancePtr->SlcrBaseAddr = U560_SYS_CTRL_BASEADDR;
	InstancePtr->IsBusy = FALSE;
	InstancePtr->BlkSize = 0U;
	InstancePtr->IsTuningDone = 0U;
	InstancePtr->current_ph_code = 0U;
    InstancePtr->max_ph_code = 0U;

	/* Assign ADMA2 descriptor tables to fixed TOPRAM addresses per instance */
	if (ConfigPtr->DeviceId == 0U) {
		InstancePtr->Adma2_DescrTbl32 = (Sdio_Drv_Adma2Descriptor32 *)U560_SDIO0_ADMA2_DESC_BASE;
		InstancePtr->Adma2_DescrTbl64 = (Sdio_Drv_Adma2Descriptor64 *)U560_SDIO0_ADMA2_DESC_BASE;
	} else {
		InstancePtr->Adma2_DescrTbl32 = (Sdio_Drv_Adma2Descriptor32 *)U560_SDIO1_ADMA2_DESC_BASE;
		InstancePtr->Adma2_DescrTbl64 = (Sdio_Drv_Adma2Descriptor64 *)U560_SDIO1_ADMA2_DESC_BASE;
	}

	/* Host Controller version is read. */
	InstancePtr->HC_Version =
			(uint8_t)(Sdio_ReadReg16(InstancePtr->Config.BaseAddress,
			SDIO_HOST_CTRL_VER_OFFSET) & SDIO_HC_SPEC_VER_MASK);

	reg32val =Sdio_ReadReg(InstancePtr->Config.BaseAddress,0);
    io_printf("Sd_Dev_CfgInitialize  HC_Version=%d,dmavalue=%d\n",InstancePtr->HC_Version,reg32val);
	/*
	 * Read capabilities register and update it in Instance pointer.
	 * It is sufficient to read this once on power on.
	 */
	InstancePtr->Host_Caps = Sdio_ReadReg(InstancePtr->Config.BaseAddress,
						SDIO_CAPS_OFFSET);

	/* Reset the SD bus lines */
	Status = Sdio_Drv_ResetConfig(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH ;
	}

	/* Configure the SD Host Controller */
	Sdio_Drv_HostConfig(InstancePtr);

	InstancePtr->IsReady = SDIO_COMPONENT_IS_READY;

RETURN_PATH:
	return Status;

}

/*****************************************************************************/
/**
*
* @brief
* Initialize Card with Identification mode sequence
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
*			   initialization cycle failed
*
*
******************************************************************************/
int32_t Sd_Dev_CardInitialize(SdioDrvIns *InstancePtr)
{
	int32_t Status;

	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);

	/* Default settings */
	InstancePtr->BusWidth = SDIO_4_BIT_WIDTH;
	InstancePtr->CardType = SDIO_CARD_SD;
	InstancePtr->Switch1v8 = 0U;
	InstancePtr->BusSpeed = SDIO_CLK_400_KHZ;

	Status = Sd_Dev_Change_ClkFreq(InstancePtr, InstancePtr->BusSpeed);

	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH ;
	}

	sdio_Sleep(5000U);

	/* Identify the Card whether it is SD, MMC or eMMC */
	Status = Sdio_Drv_IdentifyCard(InstancePtr);
	if (Status == SDIO_ERR_NO_CARD) {
		goto RETURN_PATH;
	}
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}
    io_printf("Sdio_Drv_IdentifyCard 1st stage success, type=%d\n", InstancePtr->CardType);

	/* Initialize the identified card */
	if (InstancePtr->CardType == SDIO_CARD_SD) {
		Status = Sdio_Drv_SdCardInitialize(InstancePtr);

		io_printf("Sdio_Drv try sdcard status=%d\n", Status);
		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	} else if (InstancePtr->CardType == SDIO_CARD_MMC) {
		Status = Sdio_Drv_MmcCardInitialize(InstancePtr);
		io_printf("Sdio_Drv try mmccard status=%d\n", Status);

		if (Status != SDIO_SUCCESS) {
			Status = SDIO_FAILURE;
			goto RETURN_PATH;
		}
	} else if (InstancePtr->CardType == SDIO_CARD_SDIO) {
		Status = Sdio_Drv_SdioCardInitialize(InstancePtr);
		io_printf("[sdio_wifi] Sdio_Drv try sdiocard status=%d\n", Status);

		if (Status != SDIO_SUCCESS) {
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
int32_t Sd_Dev_ReadPolled(SdioDrvIns *InstancePtr, uint32_t Arg, uint32_t BlkCnt, uint8_t *Buff)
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
		goto RETURN_PATH;
	}

	/* Check for transfer done */
	Status = Sdio_Drv_CheckTransferDone(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	if (InstancePtr->Config.IsCacheCoherent == 0U) {
		bsp_dcache_invalidate_range((uintptr_t)Buff,
				(size_t)((intptr_t)BlkCnt * (intptr_t)InstancePtr->BlkSize));
	}

RETURN_PATH:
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
int32_t Sd_Dev_WritePolled(SdioDrvIns *InstancePtr, uint32_t Arg, uint32_t BlkCnt, const uint8_t *Buff)
{
	int32_t Status;

	if (InstancePtr->IsBusy == TRUE) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	Status = Sdio_Drv_SetupTransfer(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	Status = Sdio_Drv_Write(InstancePtr, Arg, BlkCnt, Buff);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	Status = Sdio_Drv_CheckTransferDone(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		/* Reset DAT line so next transfer can proceed */
		Sdio_Drv_Reset(InstancePtr, SDIO_SWRST_DAT_LINE_MASK);
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
*
* @brief
* API to idle the SDIO Interface
*
*
* @param	InstancePtr is a pointer to the SdioDrvIns instance.
*
* @return	None
*
* @note		None.
*
******************************************************************************/
int32_t Sd_Dev_Idle(SdioDrvIns *InstancePtr)
{
	int32_t Status;

	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);

	/* Check if the bus is idle */
	Status = Sdio_Drv_CheckBusIdle(InstancePtr, SDIO_PSR_INHIBIT_CMD_MASK
										| SDIO_PSR_INHIBIT_DAT_MASK
										| SDIO_PSR_DAT_ACTIVE_MASK);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH ;
	}

	/* Disable the Bus Power */
	Sdio_Drv_DisableBusPower(InstancePtr);

	/* Reset Command and Data Lines */
	Status = Sdio_Drv_Reset(InstancePtr, SDIO_SWRST_ALL_MASK);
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
* This function performs Erase operation on the given address range.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	StartAddr is the address of the first write block to be erased.
* @param	EndAddr is the address of the last write block of the continuous
*           range to be erased.
*
* @return
* 		- SDIO_SUCCESS if erase is successful
* 		- SDIO_FAILURE if failure - could be because another transfer
* 		is in progress or card not present or erase operation failure.
*
******************************************************************************/
int32_t Sd_Dev_Erase(SdioDrvIns *InstancePtr, uint32_t StartAddr, uint32_t EndAddr)
{
	int32_t Status;
	uint16_t CardCC;
	uint32_t PresentStateReg;

	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);

	if (InstancePtr->IsBusy == TRUE) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	if ((InstancePtr->HC_Version != SDIO_HC_SPEC_V3) ||
				((InstancePtr->Host_Caps & SDIO_CAPS_SLOT_TYPE_MASK)
				!= SDIO_CAPS_EMB_SLOT)) {
		if(InstancePtr->Config.CardDetect != 0U) {
			/* Check status to ensure card is present */
			PresentStateReg = Sdio_ReadReg(InstancePtr->Config.BaseAddress,
					SDIO_PRES_STATE_OFFSET);
			if ((PresentStateReg & SDIO_PSR_CARD_INSRT_MASK) == 0x0U) {
				Status = SDIO_FAILURE;
				goto RETURN_PATH;
			}
		}
	}

	/* Check for CCC */
	CardCC = (uint16_t)((InstancePtr->CardSpecData[2] & CSD_CCC_MASK) >> CSD_CCC_SHIFT);
	if ((CardCC & CSD_CCC_CLASS5_MASK) == 0U) {
		Status = SDIO_SUCCESS;
		goto RETURN_PATH;
	}

	InstancePtr->TransferMode = SDIO_TM_DAT_DIR_SEL_MASK;

	Status = Sdio_Drv_SetStartAddr(InstancePtr, StartAddr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	Status = Sdio_Drv_SetEndAddr(InstancePtr, EndAddr);
	if (Status != SDIO_SUCCESS) {
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	Status = Sdio_Drv_SendErase(InstancePtr);

RETURN_PATH:
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function performs write or read a byte from sdio card.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	Write is the flag of operation read/0 or write/1.
* @param	FnNum is the function number of the card, 0 ~ max the card.
* @param	RegAddr is the target register address to read or write.
* @param	InByte is the byte to write.
* @param	OutByte is a pinter to receive the byte read after write.
*
* @return
* 		- SDIO_SUCCESS if erase is successful
* 		- SDIO_FAILURE if failure.
*
******************************************************************************/
int32_t Sd_Dev_SdioRWByte(SdioDrvIns *InstancePtr, uint8_t Write, uint8_t FnNum,
		uint32_t RegAddr, uint8_t InByte, uint8_t *OutByte)
{
	int32_t Status;
	uint32_t Arg = 0;

	//sdio_AssertNonvoid(InstancePtr != NULL);
	//sdio_AssertNonvoid(InstancePtr->IsReady == SDIO_COMPONENT_IS_READY);
	//sdio_AssertNonVoid(Write && OutByte);
	if ((Write == 0U) && (OutByte == NULL)) {
		io_printf("[sdio_rw] CMD52 param error: Write=0 OutByte=NULL\n");
		return SDIO_FAILURE;
	}

	Arg |= Write ? (1 << SDIO_SDIO_RWBYTE_RWFLAG_SHIFT) : 0;
	Arg |= (FnNum & 0x07) << SDIO_SDIO_RWBYTE_FNNUM_SHIFT;
	Arg |= (Write && OutByte) ? (0x01 << SDIO_SDIO_RWBYTE_RAWFLAG_SHIFT) : 0;
	Arg |= (RegAddr & 0x1FFFF) << SDIO_SDIO_RWBYTE_REGADDR_SHIFT;
	Arg |= Write ? (InByte << SDIO_SDIO_RWBYTE_WRBYTE_SHIFT) : 0;

	SDIO_PROF_CMD52_BEGIN(Write, FnNum, RegAddr, Write ? InByte : 0U);

	Sdio_Drv_LogDisable(InstancePtr, 1);
	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD52, Arg, 0U);
	Sdio_Drv_LogDisable(InstancePtr, 0);

    if (Status != SDIO_SUCCESS)
    {
        io_printf("[sdio_rw] CMD52 failed: Write=%u FnNum=%u RegAddr=0x%lx "
                  "Status=0x%x ct=%u resp_discarded=1\n",
                  (unsigned)Write, (unsigned)FnNum, (unsigned long)RegAddr,
                  (unsigned)Status, (unsigned)(Status == SDIO_CT_ERROR));
        /* CmdTransfer handles recovery; reset success is not read success. */
        Status = SDIO_FAILURE;
        goto RETURN_PATH;
    }

	if (OutByte != NULL) {
		*OutByte = Sdio_ReadReg(InstancePtr->Config.BaseAddress, SDIO_RESP0_OFFSET) & 0xFF;
	}
	Status = SDIO_SUCCESS;

RETURN_PATH:
	SDIO_PROF_CMD52_END(Write, FnNum, RegAddr, Status);
	return Status;
}

/*****************************************************************************/
/**
* @brief
* This function performs write or read a block from sdio card.
*
* @param	InstancePtr is a pointer to the instance to be worked on.
* @param	Write is the flag of operation read/0 or write/1.
* @param	FnNum is the function number of the card, 0 ~ max the card.
* @param	RegAddr is the target register address to read or write.
* @param	AddrAutoIncreate is the addr fixed or auto increate.
* @param	Block count passed by the user.
* @param	Buff is the pointer to the data buffer for transfer.
*
* @return
* 		- SDIO_SUCCESS if erase is successful
* 		- SDIO_FAILURE if failure.
*
******************************************************************************/
int32_t Sd_Dev_SdioRWBlock(SdioDrvIns *InstancePtr, uint8_t Write, uint8_t FnNum,
				uint32_t RegAddr, uint8_t AddrAutoIncreate, uint32_t BlkCnt, uint8_t *Buff)
{
	int32_t Status = SDIO_SUCCESS;
	uint32_t Arg = 0;
	uint32_t bus_bytes;
	uint32_t prof_token = 0U;
	/* L1 outer samples own payload/bus; L0 supplies fallback CMD53 events. */
	const uint32_t outer = SDIO_PROF_OUTER_ACTIVE();

	bus_bytes = BlkCnt * InstancePtr->BlkSize;

	if (bus_bytes > (SDIO_ADMA_DESC_TABLE_COUNT * SDIO_DESC_MAX_LENGTH)) {
		if (outer == 0U) {
			SDIO_PROF_CMD53_FAIL_EARLY(Write, FnNum, (uint16_t)BlkCnt, bus_bytes,
			                          (uint32_t)SDIO_FAILURE);
		}
		return SDIO_FAILURE;
	}

	if (InstancePtr->IsBusy == TRUE) {
		if (outer == 0U) {
			SDIO_PROF_CMD53_FAIL_EARLY(Write, FnNum, (uint16_t)BlkCnt, bus_bytes,
			                          (uint32_t)SDIO_FAILURE);
		}
		return SDIO_FAILURE;
	}

	Status = Sdio_Drv_SetupTransfer(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		if (outer == 0U) {
			SDIO_PROF_CMD53_FAIL_EARLY(Write, FnNum, (uint16_t)BlkCnt, bus_bytes,
			                          (uint32_t)Status);
		}
		return SDIO_FAILURE;
	}

	Arg |= Write ? (1 << SDIO_SDIO_RWBLOCK_RWFLAG_SHIFT) : 0;
	Arg |= (FnNum & 0x07) << SDIO_SDIO_RWBLOCK_FNNUM_SHIFT;
	Arg |= 1 << SDIO_SDIO_RWBLOCK_BLKMODE_SHIFT;
	Arg |= (!!AddrAutoIncreate) << SDIO_SDIO_RWBLOCK_OPCODE_SHIFT;
	Arg |= (RegAddr & 0x1FFFF) << SDIO_SDIO_RWBLOCK_REGADDR_SHIFT;
	Arg |= (BlkCnt & 0x1FF) << SDIO_SDIO_RWBLOCK_BLKCNT_SHIFT;

	if (Write) {
		Sdio_Drv_SetupWriteDma(InstancePtr, (uint16_t)BlkCnt, (uint16_t)InstancePtr->BlkSize, Buff);
	} else {
		Sdio_Drv_SetupReadDma(InstancePtr, (uint16_t)BlkCnt, (uint16_t)InstancePtr->BlkSize, Buff);
	}

	/* FULL always emits the V1 timeline; LIGHT suppresses L0 under an L1 span. */
#if (CONFIG_SDIO_PROFILE == CONFIG_SDIO_PROFILE_LIGHT)
	if (outer == 0U) {
		prof_token = SDIO_PROF_CMD53_BEGIN(Write, FnNum, BlkCnt, bus_bytes, bus_bytes, 0U);
	}
#else
	(void)outer;
	prof_token = SDIO_PROF_CMD53_BEGIN(Write, FnNum, BlkCnt, bus_bytes, bus_bytes, 0U);
#endif

	Status = Sdio_Drv_CmdTransfer(InstancePtr, CMD53, Arg, BlkCnt);
	if (Status != SDIO_SUCCESS) {
		uint16_t err_sts = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_ERR_INTR_STS_OFFSET);
		uint16_t norm_sts = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_NORM_INTR_STS_OFFSET);
		SDIO_PROF_CMD53_CMD_FAIL(Write, FnNum, BlkCnt, RegAddr,
		                         ((uint32_t)err_sts << 16) | (uint32_t)norm_sts);
		io_printf("[sdio_rw] CMD53 fail: BlkCnt=%lu Write=%d FnNum=%d Addr=0x%05lx err=0x%04x norm=0x%04x\n",
		          (unsigned long)BlkCnt, Write, FnNum, (unsigned long)RegAddr,
		          (unsigned)err_sts, (unsigned)norm_sts);
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	Status = Sdio_Drv_CheckTransferDone(InstancePtr);
	if (Status != SDIO_SUCCESS) {
		uint16_t err_sts = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_ERR_INTR_STS_OFFSET);
		uint16_t norm_sts = Sdio_ReadReg16(InstancePtr->Config.BaseAddress, SDIO_NORM_INTR_STS_OFFSET);
		SDIO_PROF_CMD53_XFER_FAIL(Write, FnNum, BlkCnt, RegAddr,
		                          ((uint32_t)err_sts << 16) | (uint32_t)norm_sts);
		io_printf("[sdio_rw] TransferDone fail: BlkCnt=%lu err=0x%04x norm=0x%04x\n",
		          (unsigned long)BlkCnt, (unsigned)err_sts, (unsigned)norm_sts);
		Status = SDIO_FAILURE;
		goto RETURN_PATH;
	}

	if ((Write == 0U) && (InstancePtr->Config.IsCacheCoherent == 0U)) {
		bsp_dcache_invalidate_range((uintptr_t)Buff,
				(size_t)((intptr_t)BlkCnt * (intptr_t)InstancePtr->BlkSize));
	}

RETURN_PATH:
#if (CONFIG_SDIO_PROFILE == CONFIG_SDIO_PROFILE_LIGHT)
	if (outer == 0U) {
		SDIO_PROF_CMD53_END(prof_token, (uint32_t)Status);
	}
#else
	SDIO_PROF_CMD53_END(prof_token, (uint32_t)Status);
#endif
	return Status;
}

/** @} */
