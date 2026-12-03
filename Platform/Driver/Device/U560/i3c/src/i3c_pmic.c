/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : i3c_pmic.c
Description : PMIC power control over I3C.
History:
***************************************************************************/

#include "i3c_pmic.h"
#include "sdio_reg.h"
#include <stdint.h>
#include <string.h>

static inline uint32_t i3c_read(uint32_t off)
{
    return *(volatile uint32_t *)(I3C_MASTER_BASE + off);
}

static inline void i3c_write(uint32_t off, uint32_t val)
{
    *(volatile uint32_t *)(I3C_MASTER_BASE + off) = val;
}

static void i3c_master_write(const uint8_t *data, uint32_t len)
{
    uint32_t val;
    uint32_t i;

    /* Transfer argument command: set data length */
    val = (I3C_CMD_ATTR_TRANSFER_ARG << I3C_CQP_CMD_ATTR_SHIFT)
        | ((len & 0xFFFFU) << I3C_CQP_DATA_LEN_SHIFT);
    i3c_write(I3C_COMMAND_QUEUE_PORT, val);

    if (len > I3C_FIFO_DEPTH * 4U)
        return;

    /* Transfer command descriptor */
    val = (I3C_CMD_ATTR_TRANSFER_CD << I3C_CQP_CMD_ATTR_SHIFT)
        | (I3C_TX_TID              << I3C_CQP_TID_SHIFT)
        | (0U                      << I3C_CQP_RNW_SHIFT)
        | (1U                      << I3C_CQP_TOC_SHIFT);
    i3c_write(I3C_COMMAND_QUEUE_PORT, val);

    /* Write data words to TX FIFO */
    uint32_t words = (len + 3U) / 4U;
    for (i = 0; i < words; i++) {
        uint32_t word = 0;
        memcpy(&word, data + i * 4U, (len - i * 4U >= 4U) ? 4U : (len - i * 4U));
        i3c_write(I3C_TX_DATA_PORT, word);
    }

    /* Wait for transfer to complete (~10ms) */
    volatile uint32_t timeout = 10000U;
    while (timeout--)
        sdio_udelay(1);
}

static void pmic_write(uint8_t reg, uint8_t data)
{
    uint8_t buf[2] = { reg, data };
    i3c_master_write(buf, 2U);
}

void pmic_power_switch(pmic_power_change_t change)
{
    if (change == PMIC_CHANGE_TO_1V8) {
        pmic_write(0x02U, 0x8FU);
        sdio_mdelay(1);
        pmic_write(0x25U, 0x4CU);  /* 1.8V */
        sdio_mdelay(1);
        pmic_write(0x02U, 0xCFU);
        sdio_mdelay(1);

        /* Set AON_LPPMU bit4 to signal 1.8V IO for SDIO1 */
        uint32_t reg = Sdio_In32(AON_LPPMU_AON_TOP_CTRL_ADDR);
        reg |= AON_LPPMU_SDIO1_1V8_BIT;
        Sdio_Out32(AON_LPPMU_AON_TOP_CTRL_ADDR, reg);
        sdio_mdelay(1);

    } else {  /* PMIC_CHANGE_TO_3V3 */
        pmic_write(0x02U, 0x8FU);
        sdio_mdelay(1);
        pmic_write(0x25U, 0xACU);  /* 3.3V */
        sdio_mdelay(1);
        pmic_write(0x02U, 0xCFU);
        sdio_mdelay(1);

        /* Clear AON_LPPMU bit4 */
        uint32_t reg = Sdio_In32(AON_LPPMU_AON_TOP_CTRL_ADDR);
        reg &= ~AON_LPPMU_SDIO1_1V8_BIT;
        Sdio_Out32(AON_LPPMU_AON_TOP_CTRL_ADDR, reg);
        sdio_mdelay(1);
    }
}
