/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : sdio_init.c
Description : SDIO controller configuration lookup.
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
* @file xsdps_sinit.c
* @addtogroup sdio Overview
* @{
*
* The implementation of the SdioDrvIns component's static initialization
* functionality.
*
* MODIFICATION HISTORY:
*
* Ver   Who    Date     Changes
* ----- ---    -------- -----------------------------------------------
*
******************************************************************************/

/***************************** Include Files *********************************/

#include "sdio_hal.h"

/************************** Constant Definitions *****************************/

/**************************** Type Definitions *******************************/

/***************** Macros (Inline Functions) Definitions *********************/

/************************** Function Prototypes ******************************/

/************************** Variable Definitions *****************************/
/**
 * SdioDrvIns Configuration Table
 */
extern Sd_Dev_Config Sd_Dev_ConfigTable[U560_SDIO_NUM_INSTANCES];

/*****************************************************************************/
/**
*
* @brief
* Looks up the device configuration based on the unique device ID. A table
* contains the configuration info for each device in the system.
*
* @param	DeviceId contains the ID of the device to look up the
*		configuration for.
*
* @return
*
* A pointer to the configuration found or NULL if the specified device ID was
* not found. See sdio_hal.h for the definition of Sd_Dev_Config.
*
* @note		None.
*
******************************************************************************/
Sd_Dev_Config *SdioDev_LookupConfig(uint16_t DeviceId)
{
	Sd_Dev_Config *CfgPtr = NULL;
	uint32_t Index;

	for (Index = 0U; Index < (uint32_t)U560_SDIO_NUM_INSTANCES; Index++) {
		if (Sd_Dev_ConfigTable[Index].DeviceId == DeviceId) {
			CfgPtr = &Sd_Dev_ConfigTable[Index];
			break;
		}
	}
	return (Sd_Dev_Config *)CfgPtr;
}
/** @} */
