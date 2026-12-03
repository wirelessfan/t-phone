/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : gpio_pad.c
Description : GPIO pad configuration and pin access.
History:
***************************************************************************/

#include "basic_io.h"
#include "armv7_system.h"
#include "gpio_pad.h"


uint32_t gpio_value_get(uint32_t pin)
{
	return io_in32(U560_GPIO_BASE + 0x4U * pin);
}

/*****************************************************************************
 * @brief GPIO drv strength set
 *
 * @param data .
 *      1，pin   -  pin number
 *      2. drv_str -  drv strength
 *
 * @return reg value.
*******************************************************************************/
uint32_t gpio_drvstr_set(uint32_t pin, uint32_t drv_str)
{
	uint32_t tmp;
	tmp = io_in32((uint32_t)(U560_GPIO_BASE + 0x4 *pin));

	tmp &= 0xffff0fffU;
	tmp |= drv_str<<12; 
	io_out32((uint32_t)(U560_GPIO_BASE + 0x4 * pin), tmp);

	return tmp;
}


/*****************************************************************************
 * @brief GPIO mode set
 *
 * @param data .
 *      1，pin   -  pin number
 *      2. mode -  gpio mode
 *      3. pdpu -  pull up  or down
 *      4. slew_rate -  slew rate config to slow or high 
 *
 * @return None.
*******************************************************************************/
void gpio_mode_set(uint32_t pin, uint32_t mode, uint32_t pdpu, uint32_t slew_rate)
{
	PINREG_TYPE *pinreg;
	uint32_t tmp;
	pinreg = (PINREG_TYPE *)&tmp;
	
	tmp = io_in32((uint32_t)(U560_GPIO_BASE + 0x4 *pin));
	pinreg->pdpu = pdpu;
	pinreg->sl = slew_rate;


#if (CONFIG_CPTOP_VERSION==0x2)

	switch(mode)
	{
		case GPIO_MODE_INPUT:
			pinreg->ie = 1;
			pinreg->oen = 1;
			break;
		case GPIO_MODE_OUTPUT:
			pinreg->oen = 0;
			pinreg->ie = 0;
			break;
		case GPIO_MODE_AF:
			pinreg->ie = 1;
			pinreg->oen = 0;
			break;
		case GPIO_MODE_ANALOG:
			break;
		default:
			break;

	}

#else
	switch(mode)
	{
		case GPIO_MODE_INPUT:
			pinreg->ie = 1;
			pinreg->oen = 0;
			pinreg->ode = 0;
			break;
		case GPIO_MODE_OUTPUT:
			pinreg->ie = 0;
            pinreg->oen = 1;
			break;
		case GPIO_MODE_AF:
			pinreg->ie = pinreg->oen = 1;
			break;
		case GPIO_MODE_ANALOG:
			break;
		default:
			break;

	}
#endif
	io_out32((uint32_t)(U560_GPIO_BASE + 0x4 * pin), tmp);

}

/*****************************************************************************
 * @brief GPIO  output options set
 *
 * @param data .
 *      1，pin   -  pin number
 *      2. otype -  push pull or open drain
 *
 * @return None.
*******************************************************************************/
void gpio_output_options_set(uint32_t pin, uint32_t otype)
{
#if (CONFIG_CPTOP_VERSION==0x1)
	PINREG_TYPE *pinreg;
	uint32_t tmp;
	pinreg = (PINREG_TYPE *)&tmp;

	tmp = io_in32((uint32_t)(U560_GPIO_BASE + 0x4 *pin));
	pinreg->ode = otype;
	io_out32((uint32_t)(U560_GPIO_BASE + 0x4 * pin),tmp);
#endif
}


/*****************************************************************************
 * @brief GPIO  gpio_af_set
 *
 * @param data .
 *      1，pin   -  pin number
 *      2. alt_func_num -  select gpio function , 0 (GPIO) 
 *
 * @return None.
*******************************************************************************/
void gpio_af_set(uint32_t pin, uint32_t alt_func_num)
{
	PINREG_TYPE *pinreg;
	uint32_t tmp;
	pinreg = (PINREG_TYPE *)&tmp;

	tmp = io_in32((uint32_t)(U560_GPIO_BASE + 0x4 *pin));
#if  (CONFIG_CPTOP_VERSION==0x1)
	pinreg->os = alt_func_num;
	pinreg->is = alt_func_num;	
#else
    pinreg->func_sel = alt_func_num;
#endif
	io_out32((uint32_t)(U560_GPIO_BASE + 0x4 * pin), tmp);
}


/*****************************************************************************
 * @brief GPIO write pin value
 *
 * @param data .
 *      1，pin   -  pin number
 *      2. data -  gpio write output value
 *
 * @return None.
*******************************************************************************/
void gpio_write(uint32_t pin, uint32_t data)
{
	PINREG_TYPE *pinreg;
	uint32_t tmp;
	pinreg = (PINREG_TYPE *)&tmp;

	tmp = io_in32((uint32_t)(U560_GPIO_BASE + 0x4 *pin));
	pinreg->pout = data;
	io_out32((uint32_t)(U560_GPIO_BASE + 0x4 * pin), tmp);
}


/*****************************************************************************
 * @brief GPIO read pin value
 *
 * @param data .
 *      1，pin   -  pin number
 *      2. *data -  read gpio value
 *
 * @return None.
*******************************************************************************/
void gpio_read(uint32_t pin, uint32_t *data)
{
	uint32_t tmp;
	
	tmp = io_in32((uint32_t)(U560_GPIO_BASE + 0x4 * pin));
	*data = tmp>>31;
}

/*****************************************************************************
 * @brief GPIO pad intrrupt setting
 *
 * @param data .
 *      1. *pad_setting -  pad info and settings
 *
 * @return None.
*******************************************************************************/
void gpio_pad_interrupt_set(pad_int_setting* pad_setting)
{
    uint32_t tmp;

    /** example: RGMII_PHY_INT signal, GPIO_086, gpio_int72, F6, */
    /** Set pad fucntion to FUNC6, use gpio_int72*/
    gpio_af_set(pad_setting->gpio_index, pad_setting->func_num);

    /** Set pcl_ctrl_reg, r8_int0, bit0~bit6 to 72*/
    tmp = pad_setting->gpio_int_num << pad_setting->pcl_reg_offset;
    io_out32((uint32_t)(pad_setting->pcl_reg), tmp);

    /** r8_int0 and r8_int1, each core has one pcl_ctrl_reg, corresponds to 4 pad interrupt, int num is from (32+102) to (32 + 109)*/
    IRQ_RegisterCallBack(pad_setting->int_num, pad_setting->pad_int_handler);

}

#if (CONFIG_CPTOP_VERSION==0x2)

GPIO_Irq_Pin_Data_t  g_gpio_irq_pin_data[GPIO_MAX_NUM];

//=========================================================GPIO_CONTROLLER FUNC =============================================

extern void HAL_ETH_PHYCallback(void);

void GpioPs_WritePin(uint32_t Pin, uint32_t Data)
{

	uint32_t Bank;
	uint32_t value;
	uint32_t PinNumber;

	Bank = Pin / 16;
	PinNumber = Pin % 16;
	value = ((u32)1 << (PinNumber + 16U)) | (Data << PinNumber);
	
	io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_PORT_DRx + ((u32)(Bank) * GPIOPS_REG_MASK_OFFSET) , value);
}

uint32_t GpioPs_ReadPin(uint32_t Pin)
{
	uint32_t Bank,RegVal;
	uint32_t PinNumber;

	Bank = Pin / 32;
	PinNumber = Pin % 32;

	
	RegVal = io_in32(U560_GPIO_CONTROLLER_BASE + GPIO_EXT_PORTx + ((u32)(Bank) * GPIOPS_REG_MASK_OFFSET));

	return ((RegVal >> PinNumber) & 0x1);
}

void GpioPs_SetDirectionPin(uint32_t Pin, uint32_t Direction)
{
	uint32_t Bank;
	uint32_t PinNumber;
	uint32_t value;

	Bank = Pin / 16;
	PinNumber = Pin % 16;

	/*oen - 1 out 0 in ; ien - 0 out 1 in*/
	if (Direction == GPIOPS_INPUT_PIN)
	{
		value = ((u32)1 << (PinNumber + 16U));	
		io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_PORT_DDR_OEx + ((u32)(Bank) * GPIOPS_REG_MASK_OFFSET) , value);
		value = ((u32)1 << (PinNumber + 16U)) | ((u32)1 << PinNumber);	
		io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_PORT_DDR_IEx + ((u32)(Bank) * GPIOPS_REG_MASK_OFFSET) , value);

	}
	else
	{
		value = ((u32)1 << (PinNumber + 16U));	
		io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_PORT_DDR_IEx + ((u32)(Bank) * GPIOPS_REG_MASK_OFFSET) , value);
		value = ((u32)1 << (PinNumber + 16U)) | ((u32)1 << PinNumber);	
		io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_PORT_DDR_OEx + ((u32)(Bank) * GPIOPS_REG_MASK_OFFSET) , value);

	}


}


void GpioPs_IntrDisablePin(uint32_t Pin)
{

	uint32_t Bank;
	uint32_t PinNumber;
	uint32_t value;

	Bank = Pin / 4;
	PinNumber = Pin % 4;

	value = io_in32(U560_GPIO_CONTROLLER_BASE + GPIO_INTR_CTRLx + ((u32)(Bank) * GPIOPS_REG_MASK_OFFSET));
	value = (value & ~(1U << (PinNumber * 4U))) | (1U << (PinNumber + 16U));
	io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_INTR_CTRLx + ((u32)(Bank) * GPIOPS_REG_MASK_OFFSET) , value);
}

void GpioPs_IntrEnablePin(uint32_t Pin ,uint32_t IntrType)
{

	uint32_t Bank;
	uint32_t PinNumber;
	uint32_t value,tmp;

	Bank = Pin / 4;
	PinNumber = Pin % 4;

	tmp = ((IntrType << 1) | 0x1) << (PinNumber * 4);

	value = ((u32)1 << (PinNumber + 16U)) | tmp;	
	io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_INTR_CTRLx + ((u32)(Bank) * GPIOPS_REG_MASK_OFFSET) , value);
}



void GpioPs_PinIntrClear(uint32_t Pin)
{
	uint32_t Bank;
	uint32_t PinNumber;
	uint32_t value;

	Bank = Pin / 32;
	PinNumber = Pin % 32;

	value = io_in32(U560_GPIO_CONTROLLER_BASE + GPIO_INTR_CLRx + ((u32)(Bank) * GPIOPS_REG_MASK_OFFSET));
	value = value | ( (u32)1 << PinNumber);
	io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_INTR_CLRx + ((u32)(Bank) * GPIOPS_REG_MASK_OFFSET) , value);

}

uint32_t GpioPs_IntrGetStatusPin(uint32_t Pin)
{

	uint32_t Bank;
	uint32_t PinNumber;
	uint32_t value;

	Bank = Pin / 32;
	PinNumber = Pin % 32;

	value = io_in32(U560_GPIO_CONTROLLER_BASE + GPIO_INTR_RAWx + ((u32)(Bank) * GPIOPS_REG_MASK_OFFSET));

	return ((value >> PinNumber) & 0x1);
}

void GpioPs_DebouncePin(uint32_t Pin)
{
	uint32_t Bank;
	uint32_t PinNumber;
	uint32_t value;

	Bank = Pin / 16;
	PinNumber = Pin % 16;

	value = ((u32)1 << (PinNumber + 16U)) | ((u32)0x1 << PinNumber);	
	io_out32(U560_GPIO_CONTROLLER_BASE + GPIO_DEBOUNCEx + ((u32)(Bank) * GPIOPS_REG_MASK_OFFSET) , value);

}

static inline void GpioPs_PinIntrHandler(uint32_t Pin)
{
	/*
	 * for user
	*/

	// io_printf("GPIO %d Intr\n",Pin);
	switch (Pin)
	{
		case 91:
#ifdef ETH_ENABLE
			HAL_ETH_PHYCallback();
#endif
			break;
		
		default:
			break;
	}

}

static inline uint32_t GpioPs_IntrGetStatus(uint32_t Bank)
{
	return io_in32(U560_GPIO_CONTROLLER_BASE +  GPIO_INTR_STATUS_CPU0x + ((u32)(Bank) * GPIOPS_REG_MASK_OFFSET));

}

static inline void GpioPs_IntrClear(uint32_t Bank, uint32_t IntrStatus)
{
	io_out32(U560_GPIO_CONTROLLER_BASE +  GPIO_INTR_CLRx + ((u32)(Bank) * GPIOPS_REG_MASK_OFFSET) ,IntrStatus);
}



uint32_t GpioPs_RegisterIrq(uint32_t gpio_num,gpio_irq_callback_t callback, void *private_data)
{
	if (gpio_num < 0 || gpio_num >= GPIO_MAX_NUM)
	{
		return 1;
	}
	
	for (int i=0;i<GPIO_MAX_NUM;i++)
	{
		if (i == gpio_num)
		{
			g_gpio_irq_pin_data[i].callback = callback;
			g_gpio_irq_pin_data[i].irq_num = gpio_num;
			g_gpio_irq_pin_data[i].private_data = private_data;
			g_gpio_irq_pin_data[i].registered = 1;
			
			return 0;
		}
	}
	
	return 1;
}


uint32_t GpioPs_UnRegisterIrq(uint32_t gpio_num)
{

	if (gpio_num < 0 || gpio_num >= GPIO_MAX_NUM)
	{
		return 1;
	}

	for (int i=0;i<GPIO_MAX_NUM;i++)
	{
		if ((g_gpio_irq_pin_data[i].irq_num == gpio_num) && (g_gpio_irq_pin_data[i].registered))
		{
			g_gpio_irq_pin_data[i].callback=NULL;
			g_gpio_irq_pin_data[i].registered = 0;
			g_gpio_irq_pin_data[i].private_data = NULL;

			return 0;
		}
	}

	return 1;
}


void GpioPs_IntrHandler()
{
	uint32_t Bank,IntrStatus,Pin;
	
	GPIO_Irq_Pin_Data_t * gpio_irq_pin_data_pointer;

	/*total 165 gpios*/
	for (Bank = 0U; Bank < 6; Bank++) 
	{
		IntrStatus = GpioPs_IntrGetStatus(Bank);
		if (IntrStatus  != (u32)0) 
		{
			GpioPs_IntrClear(Bank,IntrStatus);
			for (int i=0; i<32; i++)
			{
				if ((IntrStatus >> i) & 0x1)
				{
					Pin = Bank * 32 + i;
					gpio_irq_pin_data_pointer = &g_gpio_irq_pin_data[Pin];
					if (gpio_irq_pin_data_pointer->registered)
					{
						gpio_irq_pin_data_pointer->callback(gpio_irq_pin_data_pointer->irq_num,gpio_irq_pin_data_pointer->private_data);

					}
				}
			}
		}
	}
}

#endif

