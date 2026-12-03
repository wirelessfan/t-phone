/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : sdio_cmm.h
Description : Common SDIO driver definitions.
History:
***************************************************************************/

#ifndef SDIO_CMM_H_
#define SDIO_CMM_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "sdio_hal.h"
#include <stdint.h>

typedef enum {
    SDIO_WIFI,
    SDIO_SD
} sdio_card_type;

/*=============================================================================
 * Hardware Definitions (from Linux u560v2-sdhci.c and pinctrl-u560v2.c)
 *===========================================================================*/

/* Power domain registers */
#define SDIO_PER1_PWR_REG       0x60118028
#define SDIO_PER2_PWR_REG       0x60118020

/* Clock control registers */
#define SDIO_WIFI_CLK_CTRL_BASE      0x60104160
#define SDIO_WIFI_CLK_PER2_ENBASE    0x6200900c

#define SDIO_SD_CLK_CTRL_BASE        0x60104168
#define SDIO_SD_CLK_PER2_ENBASE      0x6200900c
#define SDIO_SD_CLK_PER2_EN_BIT      (1u << 5)

/* Pinctrl base */
#define PINCTRL_BASE                0x6010c000

/* SDIO0 pin assignments (from pinctrl-u560v2.c) */
#define SDIO_WIFI_PIN_CLK            0
#define SDIO_WIFI_PIN_CMD            1
#define SDIO_WIFI_PIN_D0             2
#define SDIO_WIFI_PIN_D1             3
#define SDIO_WIFI_PIN_D2             4
#define SDIO_WIFI_PIN_D3             5
#define SDIO_WIFI_PIN_FUNC_SDIO      0   /* AF_0 = SDIO function */

/* WiFi WL_REG_ON GPIO */
#ifndef SDIO_WIFI_PWR_EN_GPIO
#define SDIO_WIFI_PWR_EN_GPIO         17
#endif

/* SDIO0 GIC interrupt number.
 * From DTS: interrupts = <GIC_SPI 31 IRQ_TYPE_LEVEL_HIGH>
 * GIC_SPI 31 means SPI interrupt 31, which maps to GIC ID = 31 + 32 = 63 */
#define U560_SDIO0_GIC_IRQ_ID        63u

/* SDIO1 GIC interrupt number.
 * SDIO1 uses GIC_SPI 32 (adjacent to SDIO0's SPI 31):
 * GIC ID = 32 + 32 = 64 */
#define U560_SDIO1_GIC_IRQ_ID        64u

#define SDIO_SD_PIN_CLK            78
#define SDIO_SD_PIN_CMD            79
#define SDIO_SD_PIN_D0             80
#define SDIO_SD_PIN_D1             81
#define SDIO_SD_PIN_D2             82
#define SDIO_SD_PIN_D3             83

#define SDIO_SD_PIN_FUNC_SDIO      0   /* AF_0 = SDIO function */

#define SDIO_SD_PIN_PWR_EN_FUNC    7

/* Pin register bit fields (from pinctrl-u560v2.c) */
#define SDIO_PINREG_FUNC_MASK   0x7u
#define SDIO_PINREG_IE_BIT      (1u << 7)
#define SDIO_PINREG_OEN_BIT     (1u << 8)
#define SDIO_PINREG_PUD_SHIFT   10
#define SDIO_PINREG_DRV_SHIFT   12
#define SDIO_WIFI_PINREG_DRV_MASK    (0xfu << 12)
#define SDIO_SD_PINREG_DRV_MASK    (0xfu << 12)
#define SDIO_PINREG_POUT_BIT    (1u << 16)
#define SDIO_PINREG_SL_BIT      (1u << 17)

#define SDIO0_CLKDLY_CTRL_ADDR        (U560_SDIO_0_BASE + 0x304u)
#define SDIO0_CLKDLY_NUM_ADDR         (U560_SDIO_0_BASE + 0x308u)
#define SDIO1_CLKDLY_CTRL_ADDR        (U560_SDIO_1_BASE + 0x304u)
#define SDIO1_CLKDLY_NUM_ADDR         (U560_SDIO_1_BASE + 0x308u)
#define SDIO_CLKDLY_UPDATE_BIT        (1u << 4)
#define SDIO_CLKDLY_BYPASS_BIT        (1u << 0)
#define SDIO_CLKDLY_NUM_MAX           127u

#ifndef SDIO_SD_CLK_DRV_VAL
#define SDIO_SD_CLK_DRV_VAL           0x4u
#endif
#ifndef SDIO_SD_CMD_DAT_DRV_VAL
#define SDIO_SD_CMD_DAT_DRV_VAL       0x4u
#endif

/* SDIO CCCR register addresses (SDIO spec) */
#define SDIO_CCCR_REV               0x00
#define SDIO_CCCR_SD_SPEC_REV       0x01
#define SDIO_CCCR_IOEN              0x02
#define SDIO_CCCR_IORDY             0x03
#define SDIO_CCCR_INTEN             0x04
#define SDIO_CCCR_INTPEND           0x05
#define SDIO_CCCR_IOABORT           0x06
#define SDIO_CCCR_BUS_IF            0x07
#define SDIO_CCCR_CARD_CAP          0x08
#define SDIO_CCCR_CARD_CAP_SDC      (1u << 0)  /* CMD52 during data transfer */
#define SDIO_CCCR_CARD_CAP_SMB      (1u << 1)  /* multi-block transfer */
#define SDIO_CCCR_CARD_CAP_SRW      (1u << 2)  /* read wait */
#define SDIO_CCCR_CARD_CAP_SBS      (1u << 3)  /* suspend/resume */
#define SDIO_CCCR_CIS_PTR           0x09  /* 3 bytes */
#define SDIO_CCCR_POWER             0x12
#define SDIO_CCCR_HIGHSPEED         0x13
#define SDIO_CCCR_UHS               0x14

#define SDIO_BUS_WIDTH_MASK         0x03
#define SDIO_BUS_WIDTH_1BIT         0x00
#define SDIO_BUS_WIDTH_4BIT         0x02
#define SDIO_SPEED_SHS              0x01
#define SDIO_SPEED_EHS              0x02
#define SDIO_SPEED_BSS_MASK         0x0E
#define SDIO_SPEED_SDR12            0x00
#define SDIO_SPEED_SDR25            0x02
#define SDIO_SPEED_SDR50            0x04
#define SDIO_SPEED_SDR104           0x06
#define SDIO_SPEED_DDR50            0x08

#define SDIO_UHS_SDR50              0x02
#define SDIO_UHS_SDR104             0x04
#define SDIO_UHS_DDR50              0x08

/* SDIO FBR1 base address */
#define SDIO_FBR1_BASE               0x100


// static inline uint32_t sdio_readl(uintptr_t addr)
// {
//     return *(volatile uint32_t *)addr;
// }

// static inline void sdio_writel(uint32_t val, uintptr_t addr)
// {
//     *(volatile uint32_t *)addr = val;
// }

// static inline uint16_t sdio_readw(uintptr_t addr)
// {
//     return *(volatile uint16_t *)addr;
// }

// static inline void sdio_writew(uint16_t val, uintptr_t addr)
// {
//     *(volatile uint16_t *)addr = val;
// }

// static inline uint8_t sdio_readb(uintptr_t addr)
// {
//     return *(volatile uint8_t *)addr;
// }

// static inline void sdio_writeb(uint8_t val, uintptr_t addr)
// {
//     *(volatile uint8_t *)addr = val;
// }

// static void sdio_udelay(uint32_t us)
// {
//     /* Simple busy-wait delay; replace with platform timer if available */
//     volatile uint32_t count = us * 10;
//     while (count--) {
//         __asm__ volatile("nop");
//     }
// }

// static void sdio_mdelay(uint32_t ms)
// {
//     sdio_udelay(ms * 1000);
// }

/*=============================================================================
 * Public API
 *===========================================================================*/

extern uint8_t g_sd_degrade_uhs;

#ifdef __cplusplus
}
#endif

#endif /* SDIO_CMM_H_ */
