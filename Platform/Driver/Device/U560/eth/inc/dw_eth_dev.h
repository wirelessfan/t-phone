/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dw_eth_dev.h
Description : U560 DesignWare Ethernet device configuration.
History:
***************************************************************************/


#ifndef _DW_ETH_DEV_H_
#define _DW_ETH_DEV_H_

#include "armv7_system.h"
#include "glo_timer.h"
#include "dw_eth.h"

#define DW_ETH_NUM              (1)     /*!< DesignWare ETH valid number */

/**
 * Designware ETH DEV ID Macros
 */
#define DW_ETH_BASE_ID  0
#define DW_ETH_ID             0

/**
 * Designware ETH DEV Control Macros
 */
#define USE_DW_ETH            (1)       /*!< enable use designware ETH*/

/**
 * Designware ETH DEV Baseaddr Macros
 */

#define CHIP_ETH_BASE         (U560_RGMII_BASE)

/**
 * Designware ETH DEV INTID Macros
 */

#define CHIP_ETH_INTID         (RMGII_SBD_IRQn);

// MAC地址
#define MAC_ADDR0   0x00U
#define MAC_ADDR1   0x80U
#define MAC_ADDR2   0xe1U
#define MAC_ADDR3   0x77U
#define MAC_ADDR4   0x88U
#define MAC_ADDR5   0x99U

/** @addtogroup Exported_macros
  * @{
  */
#define SET_BIT(REG, BIT)     ((REG) |= (BIT))

#define CLEAR_BIT(REG, BIT)   ((REG) &= ~(BIT))

#define READ_BIT(REG, BIT)    ((REG) & (BIT))

#define CLEAR_REG(REG)        ((REG) = (0x0))

#define WRITE_REG(REG, VAL)   ((REG) = (VAL))

#define READ_REG(REG)         ((REG))

#define MODIFY_REG(REG, CLEARMASK, SETMASK)  WRITE_REG((REG), (((READ_REG(REG)) & (~(CLEARMASK))) | (SETMASK)))

#define POSITION_VAL(VAL)     (__CLZ(__RBIT(VAL)))

#define UNUSED(x) ((void)(x))

#endif /* _DW_ETH_DEV_H_ */
