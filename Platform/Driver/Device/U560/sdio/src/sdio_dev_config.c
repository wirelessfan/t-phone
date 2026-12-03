/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : sdio_dev_config.c
Description : U560 SDIO device configuration table.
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
* @file xsdps_g.c
* @addtogroup sdio Overview
* @{
*
* The xsdps_g.c file contains a configuration table that specifies the
* configuration of SD devices in the system.
*
* ----- ---    -------- -----------------------------------------------

*
******************************************************************************/


#include "sdio_hal.h"

/**
 * The configuration table for devices
 */

Sd_Dev_Config Sd_Dev_ConfigTable[] =
{
	{
		U560_SDIO_0_DEVICE_ID,
		U560_SDIO_0_BASEADDR,
		U560_SDIO_CCLK_LOW_BASE_HZ,
		U560_SDIO_0_HAS_CD,
		U560_SDIO_0_HAS_WP,
		U560_SDIO_0_BUS_WIDTH,
		U560_SDIO_0_MIO_BANK,
		U560_SDIO_0_HAS_EMIO,
		U560_SDIO_0_SLOT_TYPE,
		U560_SDIO_0_IS_CACHE_COHERENT,
		U560_SDIO_0_CLK_50_SDR_ITAP_DLY,
		U560_SDIO_0_CLK_50_SDR_OTAP_DLY,
		U560_SDIO_0_CLK_50_DDR_ITAP_DLY,
		U560_SDIO_0_CLK_50_DDR_OTAP_DLY,
		U560_SDIO_0_CLK_100_SDR_OTAP_DLY,
		U560_SDIO_0_CLK_200_SDR_OTAP_DLY,
	},
		{
		U560_SDIO_1_DEVICE_ID,
		U560_SDIO_1_BASEADDR,
		U560_SDIO_CCLK_LOW_BASE_HZ,
		U560_SDIO_1_HAS_CD,
		U560_SDIO_1_HAS_WP,
		U560_SDIO_1_BUS_WIDTH,
		U560_SDIO_1_MIO_BANK,
		U560_SDIO_1_HAS_EMIO,
		U560_SDIO_1_SLOT_TYPE,
		U560_SDIO_1_IS_CACHE_COHERENT,
		U560_SDIO_1_CLK_50_SDR_ITAP_DLY,
		U560_SDIO_1_CLK_50_SDR_OTAP_DLY,
		U560_SDIO_1_CLK_50_DDR_ITAP_DLY,
		U560_SDIO_1_CLK_50_DDR_OTAP_DLY,
		U560_SDIO_1_CLK_100_SDR_OTAP_DLY,
		U560_SDIO_1_CLK_200_SDR_OTAP_DLY,
	}
};

