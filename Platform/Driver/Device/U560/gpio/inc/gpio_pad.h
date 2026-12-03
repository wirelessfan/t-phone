/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : gpio_pad.h
Description : GPIO pad configuration and pin access.
History:
***************************************************************************/

#ifndef  __GPIO_PAD_H__
#define __GPIO_PAD_H__

#include "basic_types.h"
#include "basic_io.h"
#include "irq_ctrl.h"

typedef struct PINREG_TypeDef {

#if (CONFIG_CPTOP_VERSION==0x1)
	uint32_t is:3;  //input select
	uint32_t os:3;  //output select
	uint32_t idn:1;  //input disable  0:enable  1-disable
#else
    uint32_t func_sel:3;
    uint32_t reserved:4;

#endif
	uint32_t ie:1;   //pad input enable
    uint32_t oen:1; // pad output enable
	uint32_t ode:1; //open drain  - reserved in 2401
    uint32_t pdpu:2;// pad output enable
	uint32_t drv:4; //open drain
	
    uint32_t pout:1; //pad output ctr by sw
    uint32_t sl:1;   //slew rate control enable
    uint32_t st:1;   //schmitt
    uint32_t spu:1;  // 2401 add
    uint32_t reserve:11;
    uint32_t pad:1;  //pad value

}PINREG_TYPE;


/* GPIO output type */
#define GPIO_OTYPE_PP              (0)        /*!< push pull mode */
#define GPIO_OTYPE_OD              (1)        /*!< open drain mode */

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

#if  (CONFIG_CPTOP_VERSION==0x1)
/*MPW1  GPIO_PAD_0 - Gpio pin  - not exsit gpio controller*/
#define GPIO_PAD_0                  (0)                    /*!< PINMUX IO selection*/
#define GPIO_AF_1                   (1)                    /*!< alternate function 1 selected */
#define GPIO_AF_2                   (2)                    /*!< alternate function 2 selected */
#define GPIO_AF_3                   (3)                    /*!< alternate function 3 selected */
#define GPIO_AF_4                   (4)                    /*!< alternate function 4 selected */
#define GPIO_AF_5                   (5)                    /*!< alternate function 5 selected */
#define GPIO_AF_6                   (6)                    /*!< alternate function 6 selected */
#define GPIO_AF_7                   (7)                    /*!< alternate function 7 selected */
#else
/*V2  GPIO_AF_7 - GPIO controller ,GPIO_PAD_0 -GPIO pin */
#define GPIO_AF_1                   (0)                    /*!< alternate function 0 selected */
#define GPIO_AF_2                   (1)                    /*!< alternate function 1 selected */
#define GPIO_AF_3                   (2)                    /*!< alternate function 2 selected */
#define GPIO_AF_4                   (3)                    /*!< alternate function 3 selected */
#define GPIO_AF_5                   (4)                    /*!< alternate function 4 selected */
#define GPIO_AF_6                   (5)                    /*!< alternate function 5 selected */
#define GPIO_AF_7                   (6)                    /*!< alternate function 6 selected */
#define GPIO_PAD_0                  (7)                    /*!< PINMUX IO selection*/

#endif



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


/* PCL_CTRL_REG */
#define U560_PCL_CTRL_REG_OFFSET   (0x10D000)
#define U560_PCL_CTRL_REG_BASE     (U560_SOC_TOP_BASE_ADDR + U560_PCL_CTRL_REG_OFFSET)

#define PCL_CTRL_A7_INT0_REG    (U560_PCL_CTRL_REG_BASE + 0x00)
#define PCL_CTRL_A7_INT1_REG    (U560_PCL_CTRL_REG_BASE + 0x04)
#define PCL_CTRL_A7_INT2_REG    (U560_PCL_CTRL_REG_BASE + 0x08)
#define PCL_CTRL_R8_INT0_REG    (U560_PCL_CTRL_REG_BASE + 0x0C)
#define PCL_CTRL_R8_INT1_REG    (U560_PCL_CTRL_REG_BASE + 0x10)
#define PCL_CTRL_M3_INT0_REG    (U560_PCL_CTRL_REG_BASE + 0x14)
#define PCL_CTRL_M3_INT1_REG    (U560_PCL_CTRL_REG_BASE + 0x18)


typedef struct PADINT_TypeDef {

    uint32_t gpio_index;            // GPIO index num
    uint32_t gpio_int_num;          // gpio_intxx
    uint32_t func_num;              // GPIO_AF_1 ~ GPIO_AF_7
    uint32_t pcl_reg;               // pcl_ctrl_reg base addr
    uint32_t pcl_reg_offset;        // 0, 8, 16, 24

    uint32_t int_num;               // pad interrupt num
    IRQHandler_t pad_int_handler;   // pad interrupt handler

}pad_int_setting;

//====================GPIO IO PAD API===================

void gpio_mode_set(uint32_t pin, uint32_t mode, uint32_t pdpu, uint32_t slew_rate);
void gpio_output_options_set(uint32_t pin, uint32_t otype);
void gpio_af_set(uint32_t pin, uint32_t alt_func_num);
void gpio_write(uint32_t pin, uint32_t data);
void gpio_read(uint32_t pin, uint32_t *data);
void gpio_pad_interrupt_set(pad_int_setting* pad_setting);

uint32_t gpio_drvstr_set(uint32_t pin, uint32_t drv_str);


#if (CONFIG_CPTOP_VERSION==0x2)

//====================GPIO_PS_CONTROLLER API===================
//Pin start from 0
#define  GPIO_PIN_MAX           165
#define  GPIO_MAX_NUM           70   //TBD

#define  GPIO_PORT_DRx    		0x0
#define  GPIO_PORT_DDR_OEx   	0x40
#define  GPIO_PORT_DDR_IEx   	0x400
#define  GPIO_EXT_PORTx   		0x80
#define  GPIO_INTR_CTRLx  		0xA0
#define  GPIO_DEBOUNCEx   		0x1A0
#define  GPIO_INTR_RAWx   		0x1E0
#define  GPIO_INTR_CLRx   		0x200
#define  GPIO_INTR_MASK_CPU0x 	0x220
#define  GPIO_INTR_STATUS_CPU0x 0x260
#define  GPIO_INTR_MASK_CPU1x 	0x280
#define  GPIO_INTR_STATUS_CPU1x 0x2C0
#define  GPIO_INTR_MASK_CPU2x 	0x2E0
#define  GPIO_INTR_STATUS_CPU2x 0x320


#define  GPIOPS_REG_MASK_OFFSET 			0x4
#define  GPIOPS_INPUT_PIN       			0
#define  GPIOPS_OUTPUT_PIN      			1

#define  GPIOPS_INTR_HIGH_LEVEL             0
#define  GPIOPS_INTR_LOW_LEVEL				1
#define  GPIOPS_INTR_GPIO_CLK_UP_EDGE		2
#define  GPIOPS_INTR_GPIO_CLK_DOWN_EDGE	    3
#define  GPIOPS_INTR_GPIO_CLK_EDGE			4
#define  GPIOPS_INTR_P_CLK_UP_EDGE			5
#define  GPIOPS_INTR_P_CLK_DOWN_EDGE		6
#define  GPIOPS_INTR_P_CLK_EDGE			    7

typedef void (*gpio_irq_callback_t)(uint32_t gpio_num, void * data);

typedef struct gpio_irq_data{
	uint32_t irq_num;
	uint32_t registered;
	void *private_data;
	gpio_irq_callback_t callback;

}GPIO_Irq_Pin_Data_t;


uint32_t GpioPs_UnRegisterIrq(uint32_t gpio_num);
uint32_t GpioPs_RegisterIrq(uint32_t gpio_num,gpio_irq_callback_t callback, void *private_data);
uint32_t GpioPs_IntrGetStatusPin(uint32_t Pin);
uint32_t GpioPs_ReadPin(uint32_t Pin);
void GpioPs_WritePin(uint32_t Pin, uint32_t Data);
void GpioPs_SetDirectionPin(uint32_t Pin, uint32_t Direction);
void GpioPs_PinIntrClear(uint32_t Pin);
void GpioPs_IntrEnablePin(uint32_t Pin ,uint32_t IntrType);
void GpioPs_IntrDisablePin(uint32_t Pin);
void GpioPs_DebouncePin(uint32_t Pin);
void GpioPs_IntrHandler();


#endif



#endif
