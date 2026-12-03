/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : armv7_system.h
Description : ARMv7 system definitions for U560 drivers.
History:
***************************************************************************/

#ifndef ARMV7_SYSTEM_H
#define ARMV7_SYSTEM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef __I
#define __I volatile const
#endif

#ifndef __O
#define __O volatile
#endif

#ifndef __IO
#define __IO volatile
#endif

#define CONFIG_CPTOP_VERSION 0x2
#define U560_SOC_TOP_BASE_ADDR 0x60000000u
#define U560_AON_CU_BASE 0x60100000u
#define U560_SOC_CU_BASE (U560_SOC_TOP_BASE_ADDR + 0x00104000u)
#define U560_SOC_PCU_ADDR (U560_SOC_TOP_BASE_ADDR + 0x00118000u)
#define U560_SOC_GLOBAL_ADDR (U560_SOC_TOP_BASE_ADDR + 0x0011C000u)
#define U560_USB_BASE (U560_SOC_TOP_BASE_ADDR + 0x00140000u)
#define U560_GPIO_BASE 0x6010C000u
#define U560_GPIO_CONTROLLER_BASE 0x60114000u
#define U560_RGMII_BASE 0x63000000u
#define RMGII_SBD_IRQn 71u
#define USB_IRQn 72u
#define U560_GPIO_CONTROLLER_IRQn 92u

/* SPI / QSPI peripheral base addresses */
#define U560_QSPI_BASE              0x63080000u   /*!< QSPI Flash controller base */
#define U560_SPI_BASE               0x6205C000u   /*!< SPI Share controller base  */
#define U560_CPSS_QSPI_RF_BASE      0x88000000u   /*!< CPSS QSPI RF base          */
#define U560_CPSS_MDM_CU_BASE       0x81000000u   /*!< CPSS MDM CU base           */

/* SPI interrupt numbers */
#define QSPI_FLASH_IRQn             70u
#define QSPI_SHARE_IRQn             53u

/* Device status: disabled (closed) */
#define DEV_DISABLED                (0x00000000U)

#ifdef __cplusplus
}
#endif

#endif /* ARMV7_SYSTEM_H */
