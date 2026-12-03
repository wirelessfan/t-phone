/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dw_spi_dev.h
Description : DesignWare SPI device registration and configuration.
History:
***************************************************************************/

/* ------------------------------------------
 * Copyright (c) 2018, Synopsys, Inc. All rights reserved.

 * Redistribution and use in source and binary forms, with or without modification,
 * are permitted provided that the following conditions are met:

 * 1) Redistributions of source code must retain the above copyright notice, this
 * list of conditions and the following disclaimer.

 * 2) Redistributions in binary form must reproduce the above copyright notice,
 * this list of conditions and the following disclaimer in the documentation and/or
 * other materials provided with the distribution.

 * 3) Neither the name of the Synopsys, Inc., nor the names of its contributors may
 * be used to endorse or promote products derived from this software without
 * specific prior written permission.

 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
 * ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
   --------------------------------------------- */
#ifndef _DW_SPI_DEV_H_
#define _DW_SPI_DEV_H_

#include "dev_spi.h"
#include "dw_spi.h"
#include "armv7_system.h"

#define DW_SPI_NUM              (3)     /*!< DesignWare SPI valid number */

#define QSPI_FLASH              (0)
#define QSPI_SHARE              (1)
#define QSPI_RF                 (2)

#define FUNC_SPI                 0
#define FUNC_QSPI                1

#define CLK_IN_200M              0
#define CLK_IN_26M               1

/**
 * Designware SPI DEV ID Macros
 */
#define DW_SPI_BASE_ID  0
#define DW_SPI_0_ID             0       /*!< SPI 0 id macro (SPI flash) */
#define DW_SPI_1_ID             1       /*!< SPI 1 id macro (SPI share) */
#define DW_SPI_2_ID             2       /*!< SPI 1 id macro (SPI RF) */

#define DW_SPI_0_FIFO_LEN       (256)       /*!< SPI 0 FIFO length (SPI flash) */
#define DW_SPI_1_FIFO_LEN        (32)       /*!< SPI 1 FIFO length (SPI share) */

/**
 * Designware SPI DEV Control Macros
 */
#ifdef U560_ROMBOOT
#define USE_DW_SPI_0            1       /*!< enable use designware SPI 0 */
#define USE_DW_SPI_1            1
#define USE_DW_SPI_2            0
#else
#define USE_DW_SPI_0            1       /*!< enable use designware SPI 0 */
#define USE_DW_SPI_1            1       /*!< enable use designware SPI 1 */
#define USE_DW_SPI_2            0       /*!< enable use designware SPI 2 */
#endif

#ifdef U560_ROMBOOT
#define USE_SPI                 1
#define USE_QSPI                0
#define USE_DMA                 0
#else
#define USE_SPI                 1
#define USE_QSPI                1
#define USE_DMA                 1
#endif
/**
 * Designware SPI DEV Baseaddr Macros
 */

#define CHIP_SPI_0_BASE         (U560_QSPI_BASE)
#define CHIP_SPI_1_BASE         (U560_SPI_BASE)
#define CHIP_SPI_2_BASE         (U560_CPSS_QSPI_RF_BASE)
#define BASE_PIN_MUX            (0x6010C000)

/**
 * QSPI Flash PIMUX Num Macros
 */
#if  (CONFIG_CPTOP_VERSION==0x1)
#define PAD_QSPI_FLASH_CS     2
#define PAD_QSPI_FLASH_DIO_0  3
#define PAD_QSPI_FLASH_DIO_1  4
#define PAD_QSPI_FLASH_DIO_2  5
#define PAD_QSPI_FLASH_DIO_3  6
#else
#define PAD_QSPI_FLASH_CS     87
#define PAD_QSPI_FLASH_DIO_0  86
#define PAD_QSPI_FLASH_DIO_1  88
#define PAD_QSPI_FLASH_DIO_2  89
#define PAD_QSPI_FLASH_DIO_3  85
#endif

/**
 * QSPI Share PIMUX Num Macros
 */
#if  (CONFIG_CPTOP_VERSION==0x1)
#define PAD_QSPI_SHARE_CS     8
#define PAD_QSPI_SHARE_DIO_0  9
#define PAD_QSPI_SHARE_DIO_1  10
#define PAD_QSPI_SHARE_DIO_2  11
#define PAD_QSPI_SHARE_DIO_3  12
#else
#define PAD_QSPI_SHARE_CS     9
#define PAD_QSPI_SHARE_CLK    8
#define PAD_QSPI_SHARE_DIO_0  6
#define PAD_QSPI_SHARE_DIO_1  7
#define PAD_QSPI_SHARE_DIO_2  10
#define PAD_QSPI_SHARE_DIO_3  11
#endif

#define CHIP_QSPI2_XIP_EN        (U560_CPSS_MDM_CU_BASE + 0x114)

/**
 * Designware SPI DEV INTID Macros
 */

#define CHIP_SPI_0_INTID         QSPI_FLASH_IRQn
#define CHIP_SPI_1_INTID         QSPI_SHARE_IRQn

/**
 * @name	Designware SPI DEV Clk- Macros
 */

#define CLK_BUS_APB             (25000000U)
#define CLK_SPI_FLASH           (100000000U)


#define QSPI_DMA_POLLING_MODE   1
#define QSPI_DMA_INT_MODE       (!QSPI_DMA_POLLING_MODE)


#ifdef __cplusplus
extern "C" {
#endif

extern DEV_SPI_PTR dw_spi_get_dev(int32_t);
extern void dw_spi_all_install(void);

#ifdef __cplusplus
}
#endif

#endif /* _DW_SPI_DEV_H_ */
