/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : gpio_pad.h
Description : GPIO pad configuration and pin access.
History:
***************************************************************************/

#ifndef __GPIO_PAD_H__
#define __GPIO_PAD_H__

#include "basic_types.h"
#include "basic_io.h"
#include "irq_ctrl.h"

typedef struct PINREG_TypeDef {
    uint32_t func_sel:3;
    uint32_t reserved0:4;
	uint32_t ie:1;              // input enable
    uint32_t oen:1;             // output enable
	uint32_t reserved1:1;
    uint32_t pdpu:2;            // output enable
	uint32_t drv:4;             // drv strength
	
    uint32_t pout:1;            // output ctrl by sw
    uint32_t sl:1;              // slew rate control enable
    uint32_t st:1;              // schmitt
    uint32_t spu:1;             // strong pull up
    uint32_t reserved2:11;
    uint32_t pad:1;             // pad value
}PINREG_TYPE;


/* GPIO mode type */
#define GPIO_MODE_INPUT            (0)        /*!< input mode */
#define GPIO_MODE_OUTPUT           (1)        /*!< output mode */
#define GPIO_MODE_AF               (2)        /*!< alternate function mode */
#define GPIO_MODE_ANALOG           (3)        /*!< analog mode */

#define GPIO_LOW_SLEW_RATE         (0)
#define GPIO_HIGH_SLEW_RATE        (1)

#define GPIO_KEEP_PREV             (0x3)
#define GPIO_PULL_DOWN             (0x2)
#define GPIO_PULL_UP               (0x1)
#define GPIO_NO_PDPU               (0x0)

/* GPIO alternate function selection */
#define GPIO_AF_1                   (0)                    /*!< alternate function 0 selected */
#define GPIO_AF_2                   (1)                    /*!< alternate function 1 selected */
#define GPIO_AF_3                   (2)                    /*!< alternate function 2 selected */
#define GPIO_AF_4                   (3)                    /*!< alternate function 3 selected */
#define GPIO_AF_5                   (4)                    /*!< alternate function 4 selected */
#define GPIO_AF_6                   (5)                    /*!< alternate function 5 selected */
#define GPIO_AF_7                   (6)                    /*!< alternate function 6 selected */
#define GPIO_PAD_0                  (7)                    /*!< PINMUX IO selection*/

/* GPIO drive strength */
#define  DRV_STRENGTH_0_1P6MA    0
#define  DRV_STRENGTH_1_3P1MA    1
#define  DRV_STRENGTH_2_4P7MA    2
#define  DRV_STRENGTH_3_6P2MA    3
#define  DRV_STRENGTH_4_7P8MA    4
#define  DRV_STRENGTH_5_9P3MA    5
#define  DRV_STRENGTH_6_10P8MA    6
#define  DRV_STRENGTH_7_12P2MA    7
#define  DRV_STRENGTH_8_18P2MA    8
#define  DRV_STRENGTH_9_19P7MA    9
#define  DRV_STRENGTH_A_21P3MA    10
#define  DRV_STRENGTH_B_22P7MA    11
#define  DRV_STRENGTH_C_24P2MA    12
#define  DRV_STRENGTH_D_25P7MA    13
#define  DRV_STRENGTH_E_27P2MA    14
#define  DRV_STRENGTH_F_28P6MA    15

//====================GPIO IO PAD API===================
void gpio_mode_set(uint32_t pin, uint32_t mode, uint32_t pdpu, uint32_t slew_rate);
void gpio_af_set(uint32_t pin, uint32_t alt_func_num);
void gpio_write(uint32_t pin, uint32_t data);
void gpio_read(uint32_t pin, uint32_t *data);
void gpio_drvstr_set(uint32_t pin, uint32_t drv_str);

//====================GPIO CONTROLLER API===================
// GPIO controller pin numbers start from 0
#define GPIO_PIN_MAX                        121

// Byte offset between banks of the same register type
#define GPIO_CTRL_BANK_STRIDE               0x4

// Register offsets, bank N is at offset + N * GPIO_CTRL_BANK_STRIDE
#define GPIO_CTRL_REG_DR                    0x0
#define GPIO_CTRL_REG_DDR_OE                0x40
#define GPIO_CTRL_REG_DDR_IE                0x400
#define GPIO_CTRL_REG_EXT_PORT              0x80
#define GPIO_CTRL_REG_INTR_CTRL             0xA0
#define GPIO_CTRL_REG_DEBOUNCE              0x1A0
#define GPIO_CTRL_REG_INTR_RAW              0x1E0
#define GPIO_CTRL_REG_INTR_CLR              0x200
#define GPIO_CTRL_REG_INTR_MASK_CPU0        0x220
#define GPIO_CTRL_REG_INTR_STATUS_CPU0      0x260
#define GPIO_CTRL_REG_INTR_MASK_CPU1        0x280
#define GPIO_CTRL_REG_INTR_STATUS_CPU1      0x2C0
#define GPIO_CTRL_REG_INTR_MASK_CPU2        0x2E0
#define GPIO_CTRL_REG_INTR_STATUS_CPU2      0x320

/* Pin direction for gpio_ctrl_direction_set() */
#define GPIO_CTRL_DIRECTION_INPUT           0
#define GPIO_CTRL_DIRECTION_OUTPUT          1

/* Interrupt trigger type for gpio_ctrl_intr_enable() */
#define GPIO_CTRL_INTR_HIGH_LEVEL           0
#define GPIO_CTRL_INTR_LOW_LEVEL            1
#define GPIO_CTRL_INTR_RISING_EDGE          2
#define GPIO_CTRL_INTR_FALLING_EDGE         3
#define GPIO_CTRL_INTR_BOTH_EDGE            4
#define GPIO_CTRL_INTR_P_CLK_RISING_EDGE    5
#define GPIO_CTRL_INTR_P_CLK_FALLING_EDGE   6
#define GPIO_CTRL_INTR_P_CLK_BOTH_EDGE      7

typedef void (*gpio_irq_callback_t)(uint32_t gpio_num, void *data);

typedef struct gpio_irq_data {
    uint32_t irq_num;
    uint32_t registered;
    void *private_data;
    gpio_irq_callback_t callback;
} gpio_irq_data_t;

uint32_t gpio_ctrl_read(uint32_t pin);
void gpio_ctrl_write(uint32_t pin, uint32_t level);
void gpio_ctrl_direction_set(uint32_t pin, uint32_t direction);

void gpio_ctrl_intr_enable(uint32_t pin, uint32_t intr_type);
void gpio_ctrl_intr_disable(uint32_t pin);
void gpio_ctrl_intr_clear(uint32_t pin);
uint32_t gpio_ctrl_intr_status_get(uint32_t pin);
void gpio_ctrl_debounce_enable(uint32_t pin);

uint32_t gpio_ctrl_irq_register(uint32_t gpio_num, gpio_irq_callback_t callback, void *private_data);
uint32_t gpio_ctrl_irq_unregister(uint32_t gpio_num);
void gpio_ctrl_irq_handler(void);

#endif // __GPIO_PAD_H__