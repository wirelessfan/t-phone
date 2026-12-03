/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : i3c_pmic.h
Description : PMIC power control over I3C.
History:
***************************************************************************/

#ifndef I3C_PMIC_H_
#define I3C_PMIC_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* I3C master controller base address */
#define I3C_MASTER_BASE     0x6200D000U

/* I3C command queue port register offsets */
#define I3C_COMMAND_QUEUE_PORT  0x000CU
#define I3C_TX_DATA_PORT        0x0014U
#define I3C_FIFO_DEPTH          4U

/* Command queue port bit fields */
#define I3C_CQP_CMD_ATTR_SHIFT  0U
#define I3C_CQP_TID_SHIFT       3U
#define I3C_CQP_CMD_SHIFT       7U
#define I3C_CQP_CP1_SHIFT       15U
#define I3C_CQP_DEV_INDX_SHIFT  16U
#define I3C_CQP_DATA_LEN_SHIFT  16U
#define I3C_CQP_RNW_SHIFT       28U
#define I3C_CQP_TOC_SHIFT       30U

#define I3C_CMD_ATTR_TRANSFER_ARG   0x1U
#define I3C_CMD_ATTR_TRANSFER_CD    0x0U
#define I3C_TX_TID                  0x5U

/* AON LPPMU register - controls SDIO1 IO voltage */
#define AON_LPPMU_AON_TOP_CTRL_ADDR 0x60100470U
#define AON_LPPMU_SDIO1_1V8_BIT     (1U << 4)

typedef enum {
    PMIC_CHANGE_TO_1V8 = 0,
    PMIC_CHANGE_TO_3V3,
} pmic_power_change_t;

void pmic_power_switch(pmic_power_change_t change);

#ifdef __cplusplus
}
#endif

#endif /* I3C_PMIC_H_ */
